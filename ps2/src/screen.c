/*
 * Video output. The game draws to a 640x480 canvas in main memory, which is sent to the
 * Graphics Synthesizer every frame and scaled to the resolution of the TV.
 */
#include "ps2.h"

#include "game/settings.h"
#include "game/system.h"
#include "graphics/graphics.h"
#include "graphics/screen.h"
#include "input/cursor.h"
#include "input/mouse.h"

#include <dmaKit.h>
#include <gsKit.h>
#include <kernel.h>
#include <malloc.h>
#include <stdio.h>
#include <string.h>

#define CURSOR_MAX_SIZE 40
#define MAX_DRAW_MILLIS 50

static struct {
    GSGLOBAL *gs;
    GSTEXTURE texture;
    pixel_t *canvas;
    cursor_shape current_cursor;
    pixel_t under_cursor[CURSOR_MAX_SIZE * CURSOR_MAX_SIZE];
    int exit_requested;
    int num_timeouts;
} data;

static const color_t CURSOR_COLORS[] = {
    COLOR_BLACK,
    COLOR_MOUSE_DARK_GRAY,
    COLOR_MOUSE_MEDIUM_GRAY,
    COLOR_MOUSE_LIGHT_GRAY,
    COLOR_WHITE
};

void ps2_screen_init(int progressive)
{
    if (data.gs) {
        gsKit_deinit_global(data.gs);
        data.gs = 0;
    }
    GSGLOBAL *gs = gsKit_init_global();
    if (progressive) {
        gs->Mode = GS_MODE_DTV_480P;
        gs->Interlace = GS_NONINTERLACED;
        gs->Field = GS_FRAME;
        gs->Width = 640;
        gs->Height = 480;
    }
    // For interlaced modes, gsKit selects NTSC (640x448) or PAL (640x512) based on the console
    gs->PSM = GS_PSM_CT24;
    gs->PSMZ = GS_PSMZ_16S;
    gs->ZBuffering = GS_SETTING_OFF;
    gs->DoubleBuffering = GS_SETTING_ON;
    gs->PrimAlphaEnable = GS_SETTING_OFF;
    gs->Dithering = GS_SETTING_OFF;

    dmaKit_init(D_CTRL_RELE_OFF, D_CTRL_MFD_OFF, D_CTRL_STS_UNSPEC, D_CTRL_STD_OFF, D_CTRL_RCYC_8, 1 << DMA_CHANNEL_GIF);
    dmaKit_chan_init(DMA_CHANNEL_GIF);
    gsKit_init_screen(gs);
    gsKit_mode_switch(gs, GS_ONESHOT);
    printf("Screen: %d x %d\n", gs->Width, gs->Height);

    data.texture.Width = SCREEN_WIDTH;
    data.texture.Height = SCREEN_HEIGHT;
    data.texture.PSM = GS_PSM_CT16;
    data.texture.Filter = gs->Height == SCREEN_HEIGHT || gs->Height == 512 ? GS_FILTER_NEAREST : GS_FILTER_LINEAR;
    data.texture.VramClut = 0;
    data.texture.Clut = 0;
    data.texture.TBW = SCREEN_WIDTH / 64;
    data.texture.Vram = gsKit_vram_alloc(gs, gsKit_texture_size(SCREEN_WIDTH, SCREEN_HEIGHT, GS_PSM_CT16), GSKIT_ALLOC_USERBUFFER);
    if (data.texture.Vram == GSKIT_ALLOC_ERROR) {
        printf("Not enough video memory\n");
    }
    data.gs = gs;

    screen_set_resolution(SCREEN_WIDTH, SCREEN_HEIGHT);
}

pixel_t *system_create_framebuffer(int width, int height)
{
    if (!data.canvas) {
        data.canvas = memalign(64, SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(pixel_t));
    }
    return data.canvas;
}

/** Draws the cursor on the canvas, or removes it again */
static void draw_cursor(int restore)
{
    const mouse *m = mouse_get();
    const cursor *c = input_cursor_data(data.current_cursor, CURSOR_SCALE_1);
    int x_offset = m->x - c->hotspot_x;
    int y_offset = m->y - c->hotspot_y;
    for (int y = 0; y < c->height && y < CURSOR_MAX_SIZE; y++) {
        if (y_offset + y < 0 || y_offset + y >= SCREEN_HEIGHT) {
            continue;
        }
        pixel_t *line = &data.canvas[(y_offset + y) * SCREEN_WIDTH];
        for (int x = 0; x < c->width && x < CURSOR_MAX_SIZE; x++) {
            // see platform/cursor.c in Julius: characters from '#' are colors
            int color = c->data[y * c->width + x] - '#';
            if (color < 0 || x_offset + x < 0 || x_offset + x >= SCREEN_WIDTH) {
                continue;
            }
            pixel_t *pixel = &line[x_offset + x];
            pixel_t *saved = &data.under_cursor[y * CURSOR_MAX_SIZE + x];
            if (restore) {
                *pixel = *saved;
            } else {
                *saved = *pixel;
                *pixel = COLOR_TO_PIXEL(CURSOR_COLORS[color]);
            }
        }
    }
}

/** Waits until everything is drawn, but not forever: a lost signal must not freeze the game */
static void wait_for_drawing(void)
{
    unsigned int start = ps2_get_millis();
    while (!(*GS_CSR & 2)) {
        if (ps2_get_millis() - start > MAX_DRAW_MILLIS) {
            data.num_timeouts++;
            return;
        }
    }
}

static void send_canvas(void)
{
    SyncDCache(data.canvas, data.canvas + SCREEN_WIDTH * SCREEN_HEIGHT);
    gsKit_texture_send((u32 *) data.canvas, SCREEN_WIDTH, SCREEN_HEIGHT,
        data.texture.Vram, data.texture.PSM, data.texture.TBW, GS_CLUT_NONE);
    dmaKit_wait(DMA_CHANNEL_GIF, 0);
}

static void draw_canvas(void)
{
    GSGLOBAL *gs = data.gs;
    int height = gs->Height == 512 ? SCREEN_HEIGHT : gs->Height;
    float y = (gs->Height - height) / 2;
    gsKit_clear(gs, GS_SETREG_RGBAQ(0, 0, 0, 0x80, 0));
    gsKit_prim_sprite_texture(gs, &data.texture,
        0.0f, y, 0.0f, 0.0f,
        SCREEN_WIDTH, y + height, SCREEN_WIDTH, SCREEN_HEIGHT,
        0, GS_SETREG_RGBAQ(0x80, 0x80, 0x80, 0x80, 0));
    // The previous frame has already been waited for: pretend this is the first one,
    // otherwise gsKit waits again, without a time limit
    gs->FirstFrame = GS_SETTING_ON;
    gsKit_queue_exec(gs);
    wait_for_drawing();
    gsKit_sync_flip(gs);
}

void ps2_screen_show_canvas(void)
{
    send_canvas();
    draw_canvas();
}

void ps2_screen_present(void)
{
    ps2_keyboard_draw();
    draw_cursor(0);
    send_canvas();
    draw_cursor(1);
    ps2_keyboard_restore();
    draw_canvas();
}

void ps2_screen_off(void)
{
    // No picture and no frame buffer: loaders with an in-game menu then leave the game without showing it
    *GS_PMODE = 0;
    *GS_DISPFB1 = 0;
    *GS_DISPFB2 = 0;
    asm volatile("sync.l\n nop"); // keeps the last write out of the delay slot of the return, see gskit/gsInit.c
}

int ps2_screen_is_exit_requested(void)
{
    return data.exit_requested;
}

// Functions required by the game

void system_init_cursors(int scale_percentage) {}

void system_set_cursor(int cursor_id)
{
    data.current_cursor = cursor_id;
}

void system_resize(int width, int height) {}

void system_center(void) {}

void system_set_fullscreen(int fullscreen) {}

int system_is_fullscreen_only(void)
{
    return 1;
}

int system_scale_display(int scale_percentage)
{
    return 100;
}

int system_can_scale_display(int *min_scale, int *max_scale)
{
    return 0;
}

void system_exit(void)
{
    data.exit_requested = 1;
}

void graphics_save_screenshot(int full_city) {}
