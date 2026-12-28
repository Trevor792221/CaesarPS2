/*
 * Sound for the PlayStation 2: a software mixer on top of audsrv.
 *
 * - Music and speech are streamed from disc
 * - Effects are loaded from disc the first time they are played and stay in memory as long as they fit
 *
 * Two threads are used: one that mixes the sound, and one that reads from disc.
 */
#include "sound/device.h"

#include "pack.h"
#include "ps2.h"

#include <audsrv.h>
#include <delaythread.h>
#include <kernel.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define OUTPUT_RATE 22050
#define BLOCK_FRAMES 512
#define MAX_CHANNELS 150

#define STREAM_BLOCK_SIZE 32768
#define STREAM_BLOCKS 4

#define EFFECTS_CACHE_SIZE 1500000

#define CUSTOM_BUFFER_FRAMES 65536 // power of 2

#define THREAD_STACK_SIZE 16384
#define SHUTDOWN_MILLIS 2000

typedef struct {
    const pack_entry *entry;
    int loop;
    int volume;
    int generation; /**< Changes when another file is started */
    int position; /**< Position in the file for the next block to read, on a block boundary */
    int end_of_file;
    volatile int filled[STREAM_BLOCKS]; /**< Number of bytes available in the block */
    int read_block;
    int read_offset;
    int write_block;
    unsigned int step; /**< Playback speed in 16.16 fixed point */
    unsigned int fraction;
    uint8_t *buffer;
} stream;

typedef struct {
    const pack_entry *entry;
    uint8_t *samples; /**< Null when not in memory */
    unsigned int last_used;
    int is_pending; /**< To be loaded and played */
    int is_playing;
    int volume;
    int left;
    int right;
    unsigned int position; /**< In frames */
    unsigned int fraction;
} channel;

static struct {
    int available;
    int initialized;
    volatile int stopping;
    volatile int audio_stopped;
    volatile int disc_stopped;
    int lock;
    int disc_sema;
    stream music;
    stream speech;
    channel channels[MAX_CHANNELS];
    int num_channels;
    int cache_size;
    unsigned int cache_time;
    struct {
        int active;
        int bitdepth;
        int channels;
        unsigned int step;
        unsigned int fraction;
        volatile unsigned int read;
        volatile unsigned int written;
        int16_t *buffer; /**< Stereo */
    } custom;
} data;

static uint8_t audio_stack[THREAD_STACK_SIZE] __attribute__((aligned(16)));
static uint8_t disc_stack[THREAD_STACK_SIZE] __attribute__((aligned(16)));

static void lock(void)
{
    WaitSema(data.lock);
}

static void unlock(void)
{
    SignalSema(data.lock);
}

static inline void read_frame(const uint8_t *samples, const pack_entry *format, int *left, int *right)
{
    if (format->bits == 8) {
        *left = (samples[0] - 128) << 8;
        *right = format->channels == 2 ? (samples[1] - 128) << 8 : *left;
    } else {
        const int16_t *samples16 = (const int16_t *) samples;
        *left = samples16[0];
        *right = format->channels == 2 ? samples16[1] : *left;
    }
}

static inline int frame_size(const pack_entry *format)
{
    return format->channels * format->bits / 8;
}

// Mixer, called from the audio thread with the lock held

static void mix_stream(stream *s, int *mix)
{
    if (!s->entry) {
        return;
    }
    int size = frame_size(s->entry);
    for (int i = 0; i < BLOCK_FRAMES; i++) {
        int filled = s->filled[s->read_block];
        if (!filled) {
            if (s->end_of_file) {
                s->entry = 0;
            }
            return;
        }
        int left, right;
        read_frame(&s->buffer[s->read_block * STREAM_BLOCK_SIZE + s->read_offset], s->entry, &left, &right);
        mix[2 * i] += left * s->volume >> 7;
        mix[2 * i + 1] += right * s->volume >> 7;
        s->fraction += s->step;
        s->read_offset += (s->fraction >> 16) * size;
        s->fraction &= 0xffff;
        if (s->read_offset >= filled) {
            s->read_offset = 0;
            s->filled[s->read_block] = 0;
            s->read_block = (s->read_block + 1) % STREAM_BLOCKS;
        }
    }
}

static void mix_channel(channel *ch, int *mix)
{
    int size = frame_size(ch->entry);
    unsigned int num_frames = ch->entry->size / size;
    unsigned int step = ((unsigned int) ch->entry->rate << 16) / OUTPUT_RATE;
    int volume_left = ch->volume * ch->left / 100;
    int volume_right = ch->volume * ch->right / 100;
    for (int i = 0; i < BLOCK_FRAMES; i++) {
        if (ch->position >= num_frames) {
            ch->is_playing = 0;
            return;
        }
        int left, right;
        read_frame(&ch->samples[ch->position * size], ch->entry, &left, &right);
        mix[2 * i] += left * volume_left >> 7;
        mix[2 * i + 1] += right * volume_right >> 7;
        ch->fraction += step;
        ch->position += ch->fraction >> 16;
        ch->fraction &= 0xffff;
    }
}

static void mix_custom(int *mix)
{
    if (!data.custom.active) {
        return;
    }
    for (int i = 0; i < BLOCK_FRAMES && data.custom.read != data.custom.written; i++) {
        const int16_t *frame = &data.custom.buffer[2 * (data.custom.read % CUSTOM_BUFFER_FRAMES)];
        mix[2 * i] += frame[0] * data.music.volume >> 7;
        mix[2 * i + 1] += frame[1] * data.music.volume >> 7;
        data.custom.fraction += data.custom.step;
        unsigned int advance = data.custom.fraction >> 16;
        unsigned int available = data.custom.written - data.custom.read;
        data.custom.read += advance < available ? advance : available;
        data.custom.fraction &= 0xffff;
    }
}

static int needs_disc(const stream *s)
{
    return s->entry && !s->end_of_file && !s->filled[s->write_block];
}

static void audio_thread(void *arg)
{
    static int mix[2 * BLOCK_FRAMES];
    static int16_t output[2 * BLOCK_FRAMES] __attribute__((aligned(64)));
    while (!data.stopping) {
        memset(mix, 0, sizeof(mix));
        lock();
        mix_stream(&data.music, mix);
        mix_stream(&data.speech, mix);
        mix_custom(mix);
        for (int i = 0; i < data.num_channels; i++) {
            if (data.channels[i].is_playing) {
                mix_channel(&data.channels[i], mix);
            }
        }
        int wake_disc = needs_disc(&data.music) || needs_disc(&data.speech);
        unlock();
        if (wake_disc) {
            SignalSema(data.disc_sema);
        }
        for (int i = 0; i < 2 * BLOCK_FRAMES; i++) {
            int sample = mix[i];
            output[i] = sample > 32767 ? 32767 : sample < -32768 ? -32768 : sample;
        }
        audsrv_wait_audio(sizeof(output));
        audsrv_play_audio((const char *) output, sizeof(output));
    }
    data.audio_stopped = 1;
    ExitThread();
}

// Disc thread

static int fill_stream(stream *s)
{
    lock();
    if (!needs_disc(s)) {
        unlock();
        return 0;
    }
    const pack_entry *entry = s->entry;
    int generation = s->generation;
    int position = s->position;
    int block = s->write_block;
    unlock();

    int bytes = pack_read(entry, position, &s->buffer[block * STREAM_BLOCK_SIZE], STREAM_BLOCK_SIZE);

    lock();
    if (generation == s->generation && s->entry) {
        if (bytes > 0) {
            s->write_block = (block + 1) % STREAM_BLOCKS;
            s->position += bytes;
            s->filled[block] = bytes;
        }
        if (bytes <= 0 || s->position >= (int) entry->size) {
            if (s->loop && bytes > 0) {
                s->position = 0;
            } else {
                s->end_of_file = 1;
            }
        }
    }
    unlock();
    return 1;
}

/** Must be called with the lock held */
static void free_effects(int max_size)
{
    while (data.cache_size && data.cache_size > max_size) {
        channel *oldest = 0;
        for (int i = 0; i < data.num_channels; i++) {
            channel *ch = &data.channels[i];
            if (ch->samples && !ch->is_playing && !ch->is_pending &&
                (!oldest || ch->last_used < oldest->last_used)) {
                oldest = ch;
            }
        }
        if (!oldest) {
            return;
        }
        free(oldest->samples);
        oldest->samples = 0;
        data.cache_size -= oldest->entry->size;
    }
}

static int load_pending_effect(void)
{
    lock();
    channel *ch = 0;
    for (int i = 0; i < data.num_channels; i++) {
        if (data.channels[i].is_pending) {
            ch = &data.channels[i];
            break;
        }
    }
    if (!ch) {
        unlock();
        return 0;
    }
    const pack_entry *entry = ch->entry;
    int size = entry->size;
    free_effects(EFFECTS_CACHE_SIZE - size);
    int fits = data.cache_size + size <= EFFECTS_CACHE_SIZE;
    unlock();

    uint8_t *samples = fits ? memalign(64, (size + 63) & ~63) : 0;
    // In parts, to be able to keep the music going
    int loaded = 0;
    while (samples && loaded < size && !data.stopping) {
        int bytes = pack_read(entry, loaded, &samples[loaded], size - loaded > 65536 ? 65536 : size - loaded);
        if (bytes <= 0) {
            free(samples);
            samples = 0;
        }
        loaded += bytes;
        fill_stream(&data.music);
        fill_stream(&data.speech);
    }

    lock();
    if (samples) {
        ch->samples = samples;
        ch->position = 0;
        ch->fraction = 0;
        ch->is_playing = ch->is_pending;
        data.cache_size += size;
    }
    ch->is_pending = 0;
    unlock();
    return 1;
}

static void disc_thread(void *arg)
{
    while (!data.stopping) {
        WaitSema(data.disc_sema);
        int busy;
        do {
            busy = fill_stream(&data.speech);
            busy |= fill_stream(&data.music);
            busy |= load_pending_effect();
        } while (busy && !data.stopping);
    }
    data.disc_stopped = 1;
    ExitThread();
}

static int create_sema(int count)
{
    ee_sema_t sema = {0};
    sema.init_count = count;
    sema.max_count = 1;
    return CreateSema(&sema);
}

static void start_thread(void (*function)(void *), uint8_t *stack, int priority)
{
    ee_thread_t thread = {0};
    thread.func = function;
    thread.stack = stack;
    thread.stack_size = THREAD_STACK_SIZE;
    thread.gp_reg = &_gp;
    thread.initial_priority = priority;
    StartThread(CreateThread(&thread), 0);
}

static int to_mix_volume(int percentage)
{
    return percentage * 128 / 100;
}

void ps2_sound_free_memory(void)
{
    if (data.initialized) {
        lock();
        free_effects(0);
        unlock();
    }
}

void ps2_sound_set_available(int available)
{
    data.available = available;
}

void sound_device_open(void)
{
    // audsrv_init waits forever when its driver is not there
    if (data.initialized || !data.available) {
        return;
    }
    ps2_boot_step("Starting the sound");
    if (!ps2_wait_for_driver(AUDSRV_IRX, 0)) {
        ps2_boot_step("  The sound driver does not respond");
        return;
    }
    if (audsrv_init() != 0) {
        printf("Unable to initialize sound: %s\n", audsrv_get_error_string());
        return;
    }
    audsrv_fmt_t format = {OUTPUT_RATE, 16, 2};
    audsrv_set_format(&format);
    audsrv_set_volume(MAX_VOLUME);

    data.music.buffer = memalign(64, STREAM_BLOCKS * STREAM_BLOCK_SIZE);
    data.speech.buffer = memalign(64, STREAM_BLOCKS * STREAM_BLOCK_SIZE);
    if (!data.music.buffer || !data.speech.buffer) {
        return;
    }
    data.lock = create_sema(1);
    data.disc_sema = create_sema(0);
    data.initialized = 1;
    start_thread(audio_thread, audio_stack, THREAD_PRIORITY_AUDIO);
    start_thread(disc_thread, disc_stack, THREAD_PRIORITY_DISC);
}

void sound_device_close(void)
{
    if (data.initialized) {
        sound_device_stop_music();
        for (int i = 0; i < data.num_channels; i++) {
            sound_device_stop_channel(i);
        }
    }
}

void ps2_sound_shutdown(void)
{
    if (!data.initialized) {
        return;
    }
    data.stopping = 1;
    SignalSema(data.disc_sema);
    unsigned int start = ps2_get_millis();
    while (!(data.audio_stopped && data.disc_stopped) && ps2_get_millis() - start < SHUTDOWN_MILLIS) {
        DelayThread(1000);
    }
    data.initialized = 0;
    if (data.audio_stopped) {
        // Without this, the sound chip keeps repeating the last fragment
        audsrv_quit();
    }
}

void sound_device_init_channels(int num_channels, char filenames[][CHANNEL_FILENAME_MAX])
{
    if (!data.initialized) {
        return;
    }
    if (num_channels > MAX_CHANNELS) {
        num_channels = MAX_CHANNELS;
    }
    lock();
    for (int i = 0; i < num_channels; i++) {
        data.channels[i].entry = filenames[i][0] ? pack_find(filenames[i]) : 0;
        if (data.channels[i].entry && !data.channels[i].entry->rate) {
            data.channels[i].entry = 0;
        }
    }
    data.num_channels = num_channels;
    unlock();
}

int sound_device_is_channel_playing(int channel)
{
    return data.channels[channel].is_playing || data.channels[channel].is_pending;
}

void sound_device_set_music_volume(int volume_pct)
{
    data.music.volume = to_mix_volume(volume_pct);
}

void sound_device_set_channel_volume(int channel, int volume_pct)
{
    data.channels[channel].volume = to_mix_volume(volume_pct);
    if (channel == 0) {
        data.speech.volume = to_mix_volume(volume_pct);
    }
}

static int start_stream(stream *s, const char *filename, int volume_pct, int loop)
{
    const pack_entry *entry = filename ? pack_find(filename) : 0;
    lock();
    s->generation++;
    s->entry = 0;
    if (entry && entry->rate) {
        for (int i = 0; i < STREAM_BLOCKS; i++) {
            s->filled[i] = 0;
        }
        s->read_block = 0;
        s->read_offset = 0;
        s->write_block = 0;
        s->position = 0;
        s->end_of_file = 0;
        s->fraction = 0;
        s->step = ((unsigned int) entry->rate << 16) / OUTPUT_RATE;
        s->loop = loop;
        s->volume = to_mix_volume(volume_pct);
        s->entry = entry;
    }
    unlock();
    SignalSema(data.disc_sema);
    return s->entry != 0;
}

int sound_device_play_music(const char *filename, int volume_pct)
{
    return data.initialized && start_stream(&data.music, filename, volume_pct, 1);
}

void sound_device_play_file_on_channel(const char *filename, int channel, int volume_pct)
{
    // Only used for speech
    if (data.initialized) {
        start_stream(&data.speech, filename, volume_pct, 0);
    }
}

void sound_device_play_channel(int channel, int volume_pct)
{
    sound_device_play_channel_panned(channel, volume_pct, 100, 100);
}

void sound_device_play_channel_panned(int channel_id, int volume_pct, int left_pct, int right_pct)
{
    channel *ch = &data.channels[channel_id];
    if (!data.initialized || !ch->entry) {
        return;
    }
    lock();
    ch->volume = to_mix_volume(volume_pct);
    ch->left = left_pct;
    ch->right = right_pct;
    ch->last_used = ++data.cache_time;
    if (ch->samples) {
        ch->position = 0;
        ch->fraction = 0;
        ch->is_playing = 1;
    } else {
        ch->is_pending = 1;
    }
    unlock();
    if (ch->is_pending) {
        SignalSema(data.disc_sema);
    }
}

static void stop_stream(stream *s)
{
    lock();
    s->generation++;
    s->entry = 0;
    unlock();
}

void sound_device_stop_music(void)
{
    if (data.initialized) {
        stop_stream(&data.music);
    }
}

void sound_device_stop_channel(int channel)
{
    if (!data.initialized) {
        return;
    }
    if (channel == 0) {
        stop_stream(&data.speech);
    } else {
        lock();
        data.channels[channel].is_playing = 0;
        data.channels[channel].is_pending = 0;
        unlock();
    }
}

// Custom music: used for the sound of videos

void sound_device_use_custom_music_player(int bitdepth, int num_channels, int rate,
                                          const unsigned char *audio_data, int len)
{
    if (!data.initialized) {
        return;
    }
    lock();
    data.custom.active = 0;
    if (!data.custom.buffer) {
        data.custom.buffer = malloc(CUSTOM_BUFFER_FRAMES * 2 * sizeof(int16_t));
    }
    data.custom.bitdepth = bitdepth;
    data.custom.channels = num_channels;
    data.custom.step = ((unsigned int) rate << 16) / OUTPUT_RATE;
    data.custom.fraction = 0;
    data.custom.read = 0;
    data.custom.written = 0;
    data.custom.active = data.custom.buffer != 0;
    if (!data.music.volume) {
        data.music.volume = to_mix_volume(100);
    }
    unlock();
    sound_device_write_custom_music_data(audio_data, len);
}

void sound_device_write_custom_music_data(const unsigned char *audio_data, int len)
{
    if (!data.custom.active || !audio_data) {
        return;
    }
    pack_entry format = {.channels = data.custom.channels, .bits = data.custom.bitdepth};
    int size = frame_size(&format);
    for (; len >= size; len -= size, audio_data += size) {
        if (data.custom.written - data.custom.read >= CUSTOM_BUFFER_FRAMES) {
            return; // Full: drop the rest
        }
        int left, right;
        read_frame(audio_data, &format, &left, &right);
        int16_t *frame = &data.custom.buffer[2 * (data.custom.written % CUSTOM_BUFFER_FRAMES)];
        frame[0] = left;
        frame[1] = right;
        data.custom.written++;
    }
}

void sound_device_use_default_music_player(void)
{
    if (!data.initialized) {
        return;
    }
    lock();
    data.custom.active = 0;
    free(data.custom.buffer);
    data.custom.buffer = 0;
    unlock();
}
