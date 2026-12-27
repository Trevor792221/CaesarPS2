#include "image.h"

#include "ps2.h"
#include "core/file.h"
#include "core/log.h"

#include <stdio.h>
#include <malloc.h>
#include <stdlib.h>
#include <string.h>

/*
 * Image handling for the PlayStation 2.
 *
 * The original .sg2/.555 files are converted by tools/build_data.py into .img files, which contain
 * the index in the exact memory layout of 'image' plus pixels in the native format of the PS2.
 * That way they can be read straight into memory: with only 32 MB available, there is no room for a
 * second copy to convert from, nor for the 32-bit pixels the desktop version uses.
 */

#define IMG_MAGIC 0x31474d49 // IMG1

#define MAIN_ENTRIES 10000
#define ENEMY_ENTRIES 801
#define NUM_GROUPS 300

#define NAME_SIZE 32

// Memory for images that are not in the main file, such as backgrounds.
// The largest one is the empire map, at 4 MB
#define EXTERNAL_CACHE_SIZE 4200000
#define EXTERNAL_CACHE_ENTRIES 24

static const char MAIN_GRAPHICS[][NAME_SIZE] = {
    "c3.img",
    "c3_north.img",
    "c3_south.img"
};

static const char ENEMY_GRAPHICS[][NAME_SIZE] = {
    "goths.img",
    "Etruscan.img",
    "Etruscan.img",
    "carthage.img",
    "Greek.img",
    "Greek.img",
    "egyptians.img",
    "Persians.img",
    "Phoenician.img",
    "celts.img",
    "celts.img",
    "celts.img",
    "Gaul.img",
    "Gaul.img",
    "goths.img",
    "goths.img",
    "goths.img",
    "Phoenician.img",
    "North African.img",
    "Phoenician.img",
};
typedef struct {
    uint32_t magic;
    int32_t num_images;
    int32_t data_size; /**< Size in bytes of the pixels in this file */
    int32_t max_data_size; /**< Maximum of data_size over all files of the same type */
    uint16_t group_image_ids[NUM_GROUPS];
} img_header;

_Static_assert(sizeof(image) == 28, "image must match the layout in build_data.py");
_Static_assert(sizeof(img_header) == 616, "img_header must match the layout in build_data.py");

typedef struct {
    int id; /**< Number of the external image, 0 = free entry */
    int size;
    unsigned int last_used;
    pixel_t *pixels;
} external_image;

static const image DUMMY_IMAGE;

static struct {
    int current_climate;
    int current_enemy;

    uint16_t group_image_ids[NUM_GROUPS];
    image main[MAIN_ENTRIES];
    image enemy[ENEMY_ENTRIES];
    pixel_t *main_data;
    pixel_t *enemy_data;

    external_image external[EXTERNAL_CACHE_ENTRIES];
    int external_size;
    unsigned int external_time;
} data = {.current_climate = -1, .current_enemy = -1};

int image_init(void)
{
    // Memory is allocated when the first file is loaded
    return 1;
}

static void free_external_image(external_image *ext)
{
    free(ext->pixels);
    data.external_size -= ext->size;
    memset(ext, 0, sizeof(external_image));
}

static external_image *get_oldest_external_image(void)
{
    external_image *oldest = 0;
    for (int i = 0; i < EXTERNAL_CACHE_ENTRIES; i++) {
        external_image *ext = &data.external[i];
        if (ext->id && (!oldest || ext->last_used < oldest->last_used)) {
            oldest = ext;
        }
    }
    return oldest;
}

static int load_file(const char *filename, image *images, int num_images, pixel_t **pixels, uint16_t *group_image_ids)
{
    FILE *fp = file_open(filename, "rb");
    if (!fp) {
        log_error("Unable to open image file", filename, 0);
        return 0;
    }
    img_header header;
    int result = 0;
    if (fread(&header, 1, sizeof(header), fp) == sizeof(header) &&
        header.magic == IMG_MAGIC && header.num_images == num_images) {
        if (!*pixels) {
            *pixels = (pixel_t *) memalign(64, header.max_data_size);
        }
        if (!*pixels) {
            log_error("Not enough memory for images", filename, header.max_data_size);
        } else if (fread(images, sizeof(image), num_images, fp) == (size_t) num_images) {
            fseek(fp, (sizeof(header) + num_images * sizeof(image) + 2047) & ~2047, SEEK_SET);
            result = fread(*pixels, 1, header.data_size, fp) == (size_t) header.data_size;
        }
    }
    file_close(fp);
    if (!result) {
        log_error("Unable to load images", filename, 0);
    } else if (group_image_ids) {
        memcpy(group_image_ids, header.group_image_ids, sizeof(header.group_image_ids));
    }
    return result;
}

static void fix_animation_offsets(void)
{
    data.main[image_group(GROUP_BUILDING_FOUNTAIN_4)].sprite_offset_x -= 1;
    data.main[image_group(GROUP_BUILDING_FOUNTAIN_3)].sprite_offset_x -= 1;
    data.main[image_group(GROUP_BUILDING_LION_HOUSE)].sprite_offset_y -= 1;
    data.main[image_group(GROUP_BUILDING_ENGINEERS_POST)].sprite_offset_y += 1;
}

int image_load_climate(int climate_id, int is_editor, int force_reload)
{
    if (is_editor) {
        return 0;
    }
    if (climate_id == data.current_climate && !force_reload) {
        return 1;
    }
    data.current_climate = -1;
    if (!load_file(MAIN_GRAPHICS[climate_id], data.main, MAIN_ENTRIES, &data.main_data, data.group_image_ids)) {
        return 0;
    }
    data.current_climate = climate_id;
    fix_animation_offsets();
    return 1;
}

int image_load_fonts(encoding_type encoding)
{
    // Fonts outside of the main image file are not supported
    return encoding == ENCODING_WESTERN_EUROPE || encoding == ENCODING_EASTERN_EUROPE ||
        encoding == ENCODING_CZECH;
}

int image_load_enemy(int enemy_id)
{
    if (enemy_id == data.current_enemy) {
        return 1;
    }
    data.current_enemy = -1;
    if (!load_file(ENEMY_GRAPHICS[enemy_id], data.enemy, ENEMY_ENTRIES, &data.enemy_data, 0)) {
        return 0;
    }
    data.current_enemy = enemy_id;
    return 1;
}

void image_free_external_images(void)
{
    while (data.external_size) {
        free_external_image(get_oldest_external_image());
    }
}

static const pixel_t *load_external_data(int image_id)
{
    const image *img = &data.main[image_id];
    int id = img->draw.offset;
    external_image *free_entry = 0;
    for (int i = 0; i < EXTERNAL_CACHE_ENTRIES; i++) {
        external_image *ext = &data.external[i];
        if (ext->id == id) {
            ext->last_used = ++data.external_time;
            return ext->pixels;
        } else if (!ext->id) {
            free_entry = ext;
        }
    }

    int size = img->draw.data_length * sizeof(pixel_t);
    while (data.external_size && (!free_entry || data.external_size + size > EXTERNAL_CACHE_SIZE)) {
        free_entry = get_oldest_external_image();
        free_external_image(free_entry);
    }
    pixel_t *pixels = (pixel_t *) memalign(64, size);
    while (!pixels && data.external_size) {
        free_external_image(get_oldest_external_image());
        pixels = (pixel_t *) memalign(64, size);
    }
    if (!pixels) {
        ps2_sound_free_memory();
        pixels = (pixel_t *) memalign(64, size);
    }
    if (!pixels) {
        log_error("Not enough memory for external image", 0, image_id);
        return NULL;
    }

    char filename[NAME_SIZE];
    snprintf(filename, NAME_SIZE, "ext/%d", id);
    FILE *fp = file_open(filename, "rb");
    int bytes_read = 0;
    if (fp) {
        bytes_read = (int) fread(pixels, 1, size, fp);
        file_close(fp);
    }
    if (bytes_read != size) {
        log_error("Unable to load external image", filename, image_id);
        free(pixels);
        return NULL;
    }
    free_entry->id = id;
    free_entry->size = size;
    free_entry->last_used = ++data.external_time;
    free_entry->pixels = pixels;
    data.external_size += size;
    return pixels;
}

int image_group(int group)
{
    return data.group_image_ids[group];
}

const image *image_get(int id)
{
    if (id >= 0 && id < MAIN_ENTRIES) {
        return &data.main[id];
    } else {
        return NULL;
    }
}

const image *image_letter(int letter_id)
{
    if (letter_id < IMAGE_FONT_MULTIBYTE_OFFSET) {
        return &data.main[data.group_image_ids[GROUP_FONT] + letter_id];
    } else {
        return &DUMMY_IMAGE;
    }
}

const image *image_get_enemy(int id)
{
    if (id >= 0 && id < ENEMY_ENTRIES) {
        return &data.enemy[id];
    } else {
        return NULL;
    }
}

const pixel_t *image_data(int id)
{
    if (id < 0 || id >= MAIN_ENTRIES) {
        return NULL;
    }
    if (data.main[id].draw.is_external) {
        return load_external_data(id);
    } else {
        return &data.main_data[data.main[id].draw.offset];
    }
}

const pixel_t *image_data_letter(int letter_id)
{
    if (letter_id < IMAGE_FONT_MULTIBYTE_OFFSET) {
        return image_data(data.group_image_ids[GROUP_FONT] + letter_id);
    } else {
        return NULL;
    }
}

const pixel_t *image_data_enemy(int id)
{
    if (data.enemy[id].draw.offset > 0) {
        return &data.enemy_data[data.enemy[id].draw.offset];
    }
    return NULL;
}
