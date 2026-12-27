#include "image.h"

#include "core/log.h"
#include "graphics/graphics.h"
#include "graphics/screen.h"

#include <string.h>

#define FOOTPRINT_WIDTH 58
#define FOOTPRINT_HEIGHT 30

typedef enum {
    DRAW_TYPE_SET,
    DRAW_TYPE_AND,
    DRAW_TYPE_NONE,
    DRAW_TYPE_BLEND
} draw_type;

// Unaligned 64-bit access: compiles to ldl/ldr and sdl/sdr on the Emotion Engine
typedef struct {
    uint64_t value;
} __attribute__((packed, may_alias)) unaligned_u64;

static const int FOOTPRINT_X_START_PER_HEIGHT[] = {
    28, 26, 24, 22, 20, 18, 16, 14, 12, 10, 8, 6, 4, 2, 0,
    0, 2, 4, 6, 8, 10, 12, 14, 16, 18, 20, 22, 24, 26, 28
};

static const int FOOTPRINT_OFFSET_PER_HEIGHT[] = {
    0, 2, 8, 18, 32, 50, 72, 98, 128, 162, 200, 242, 288, 338, 392, 450,
    508, 562, 612, 658, 700, 738, 772, 802, 828, 850, 868, 882, 892, 898
};

/**
 * Copies a (usually short) run of pixels, 4 pixels at a time
 */
static inline void copy_pixels(pixel_t *dst, const pixel_t *src, int count)
{
    while (count >= 8) {
        uint64_t p0 = ((const unaligned_u64 *) src)[0].value;
        uint64_t p1 = ((const unaligned_u64 *) src)[1].value;
        ((unaligned_u64 *) dst)[0].value = p0;
        ((unaligned_u64 *) dst)[1].value = p1;
        dst += 8;
        src += 8;
        count -= 8;
    }
    if (count >= 4) {
        ((unaligned_u64 *) dst)->value = ((const unaligned_u64 *) src)->value;
        dst += 4;
        src += 4;
        count -= 4;
    }
    while (count > 0) {
        *dst++ = *src++;
        count--;
    }
}

static void draw_uncompressed(
    const image *img, const pixel_t *data, int x_offset, int y_offset, color_t color, draw_type type)
{
    const clip_info *clip = graphics_get_clip_info(x_offset, y_offset, img->width, img->height);
    if (!clip->is_visible) {
        return;
    }
    pixel_t value = COLOR_TO_PIXEL(color);
    int num_pixels = img->width - clip->clipped_pixels_left - clip->clipped_pixels_right;
    int y_max = img->height - clip->clipped_pixels_bottom;
    for (int y = clip->clipped_pixels_top; y < y_max; y++) {
        const pixel_t *src = &data[y * img->width + clip->clipped_pixels_left];
        pixel_t *dst = graphics_get_pixel(x_offset + clip->clipped_pixels_left, y_offset + y);
        if (type == DRAW_TYPE_NONE) {
            if (img->draw.type == IMAGE_TYPE_WITH_TRANSPARENCY || img->draw.is_external) { // can be transparent
                for (int x = 0; x < num_pixels; x++) {
                    if (src[x] != PIXEL_SG2_TRANSPARENT) {
                        dst[x] = src[x];
                    }
                }
            } else {
                copy_pixels(dst, src, num_pixels);
            }
        } else if (type == DRAW_TYPE_SET) {
            for (int x = 0; x < num_pixels; x++) {
                if (src[x] != PIXEL_SG2_TRANSPARENT) {
                    dst[x] = value;
                }
            }
        } else if (type == DRAW_TYPE_AND) {
            for (int x = 0; x < num_pixels; x++) {
                if (src[x] != PIXEL_SG2_TRANSPARENT) {
                    dst[x] = src[x] & value;
                }
            }
        } else if (type == DRAW_TYPE_BLEND) {
            for (int x = 0; x < num_pixels; x++) {
                if (src[x] != PIXEL_SG2_TRANSPARENT) {
                    dst[x] &= value;
                }
            }
        }
    }
}

/*
 * Compressed images are stored as spans: a 16-bit token, followed by pixels.
 * The high byte of the token is the number of transparent pixels to skip, the low byte is
 * the number of concrete pixels that follow. Spans never continue on the next line.
 *
 * For every visible (part of a) span, OPERATION is executed with:
 * - dst: first pixel to write to, src: first pixel of the image, count: number of pixels
 */
#define DRAW_SPANS(OPERATION) \
    const clip_info *clip = graphics_get_clip_info(x_offset, y_offset, img->width, height); \
    if (!clip->is_visible) { \
        return; \
    } \
    const int width = img->width; \
    const int x_min = clip->clipped_pixels_left; \
    const int x_max = width - clip->clipped_pixels_right; \
    const int y_min = clip->clipped_pixels_top; \
    const int y_max = height - clip->clipped_pixels_bottom; \
    for (int y = 0; y < y_max; y++) { \
        pixel_t *line = y >= y_min ? graphics_get_pixel(x_offset, y_offset + y) : 0; \
        int x = 0; \
        while (x < width) { \
            unsigned int token = *data++; \
            int length = token & 0xff; \
            x += token >> 8; \
            if (line && length) { \
                int start = x < x_min ? x_min : x; \
                int end = x + length > x_max ? x_max : x + length; \
                int count = end - start; \
                if (count > 0) { \
                    pixel_t *dst = line + start; \
                    const pixel_t *src = data + (start - x); \
                    (void) src; \
                    OPERATION \
                } \
            } \
            x += length; \
            data += length; \
        } \
    }

static void draw_compressed(const image *img, const pixel_t *data, int x_offset, int y_offset, int height)
{
    DRAW_SPANS({
        copy_pixels(dst, src, count);
    })
}

static void draw_compressed_set(
    const image *img, const pixel_t *data, int x_offset, int y_offset, int height, color_t color)
{
    pixel_t value = COLOR_TO_PIXEL(color);
    DRAW_SPANS({
        for (int i = 0; i < count; i++) {
            dst[i] = value;
        }
    })
}

static void draw_compressed_and(
    const image *img, const pixel_t *data, int x_offset, int y_offset, int height, color_t color)
{
    pixel_t value = COLOR_TO_PIXEL(color);
    DRAW_SPANS({
        for (int i = 0; i < count; i++) {
            dst[i] = src[i] & value;
        }
    })
}

static void draw_compressed_blend(
    const image *img, const pixel_t *data, int x_offset, int y_offset, int height, color_t color)
{
    pixel_t value = COLOR_TO_PIXEL(color);
    DRAW_SPANS({
        for (int i = 0; i < count; i++) {
            dst[i] &= value;
        }
    })
}

static void draw_compressed_blend_alpha(
    const image *img, const pixel_t *data, int x_offset, int y_offset, int height, color_t color)
{
    // alpha from 0 to 32
    unsigned int alpha = ((color >> 24) + 4) >> 3;
    if (!alpha) {
        return;
    }
    if (alpha >= 32) {
        draw_compressed_set(img, data, x_offset, y_offset, height, color);
        return;
    }
    unsigned int alpha_dst = 32 - alpha;
    unsigned int value = COLOR_TO_PIXEL(color);
    unsigned int src_rb = (value & 0x7c1f) * alpha;
    unsigned int src_g = (value & 0x03e0) * alpha;
    DRAW_SPANS({
        for (int i = 0; i < count; i++) {
            unsigned int d = dst[i];
            dst[i] = (((src_rb + (d & 0x7c1f) * alpha_dst) >> 5) & 0x7c1f) |
                     (((src_g + (d & 0x03e0) * alpha_dst) >> 5) & 0x03e0);
        }
    })
}

static void draw_footprint_simple(const pixel_t *src, int x, int y)
{
    copy_pixels(graphics_get_pixel(x + 28, y + 0), &src[0], 2);
    copy_pixels(graphics_get_pixel(x + 26, y + 1), &src[2], 6);
    copy_pixels(graphics_get_pixel(x + 24, y + 2), &src[8], 10);
    copy_pixels(graphics_get_pixel(x + 22, y + 3), &src[18], 14);
    copy_pixels(graphics_get_pixel(x + 20, y + 4), &src[32], 18);
    copy_pixels(graphics_get_pixel(x + 18, y + 5), &src[50], 22);
    copy_pixels(graphics_get_pixel(x + 16, y + 6), &src[72], 26);
    copy_pixels(graphics_get_pixel(x + 14, y + 7), &src[98], 30);
    copy_pixels(graphics_get_pixel(x + 12, y + 8), &src[128], 34);
    copy_pixels(graphics_get_pixel(x + 10, y + 9), &src[162], 38);
    copy_pixels(graphics_get_pixel(x + 8, y + 10), &src[200], 42);
    copy_pixels(graphics_get_pixel(x + 6, y + 11), &src[242], 46);
    copy_pixels(graphics_get_pixel(x + 4, y + 12), &src[288], 50);
    copy_pixels(graphics_get_pixel(x + 2, y + 13), &src[338], 54);
    copy_pixels(graphics_get_pixel(x + 0, y + 14), &src[392], 58);
    copy_pixels(graphics_get_pixel(x + 0, y + 15), &src[450], 58);
    copy_pixels(graphics_get_pixel(x + 2, y + 16), &src[508], 54);
    copy_pixels(graphics_get_pixel(x + 4, y + 17), &src[562], 50);
    copy_pixels(graphics_get_pixel(x + 6, y + 18), &src[612], 46);
    copy_pixels(graphics_get_pixel(x + 8, y + 19), &src[658], 42);
    copy_pixels(graphics_get_pixel(x + 10, y + 20), &src[700], 38);
    copy_pixels(graphics_get_pixel(x + 12, y + 21), &src[738], 34);
    copy_pixels(graphics_get_pixel(x + 14, y + 22), &src[772], 30);
    copy_pixels(graphics_get_pixel(x + 16, y + 23), &src[802], 26);
    copy_pixels(graphics_get_pixel(x + 18, y + 24), &src[828], 22);
    copy_pixels(graphics_get_pixel(x + 20, y + 25), &src[850], 18);
    copy_pixels(graphics_get_pixel(x + 22, y + 26), &src[868], 14);
    copy_pixels(graphics_get_pixel(x + 24, y + 27), &src[882], 10);
    copy_pixels(graphics_get_pixel(x + 26, y + 28), &src[892], 6);
    copy_pixels(graphics_get_pixel(x + 28, y + 29), &src[898], 2);
}

static void draw_footprint_tile(const pixel_t *data, int x_offset, int y_offset, color_t color_mask)
{
    if (!color_mask) {
        color_mask = COLOR_MASK_NONE;
    }
    const clip_info *clip = graphics_get_clip_info(x_offset, y_offset, FOOTPRINT_WIDTH, FOOTPRINT_HEIGHT);
    if (!clip->is_visible) {
        return;
    }
    // If the current tile neither clipped nor color masked, just draw it normally
    if (clip->clip_y == CLIP_NONE && clip->clip_x == CLIP_NONE && color_mask == COLOR_MASK_NONE) {
        draw_footprint_simple(data, x_offset, y_offset);
        return;
    }
    pixel_t mask = COLOR_TO_PIXEL(color_mask);
    int clip_left = clip->clip_x == CLIP_LEFT || clip->clip_x == CLIP_BOTH;
    int clip_right = clip->clip_x == CLIP_RIGHT || clip->clip_x == CLIP_BOTH;
    const pixel_t *src = &data[FOOTPRINT_OFFSET_PER_HEIGHT[clip->clipped_pixels_top]];
    for (int y = clip->clipped_pixels_top; y < clip->clipped_pixels_top + clip->visible_pixels_y; y++) {
        int x_start = FOOTPRINT_X_START_PER_HEIGHT[y];
        int x_max = 58 - x_start * 2;
        int x_pixel_advance = 0;
        if (clip_left) {
            if (clip->clipped_pixels_left + clip->visible_pixels_x < x_start) {
                src += x_max;
                continue;
            }
            if (clip->clipped_pixels_left > x_start) {
                int pixels_to_reduce = clip->clipped_pixels_left - x_start;
                if (pixels_to_reduce >= x_max) {
                    src += x_max;
                    continue;
                }
                src += pixels_to_reduce;
                x_max -= pixels_to_reduce;
                x_start = clip->clipped_pixels_left;
            }
        }
        if (clip_right) {
            int clip_x = 58 - clip->clipped_pixels_right;
            if (clip_x < x_start) {
                src += x_max;
                continue;
            }
            if (x_start + x_max > clip_x) {
                int temp_x_max = clip_x - x_start;
                x_pixel_advance = x_max - temp_x_max;
                x_max = temp_x_max;
            }
        }
        pixel_t *buffer = graphics_get_pixel(x_offset + x_start, y_offset + y);
        if (color_mask == COLOR_MASK_NONE) {
            copy_pixels(buffer, src, x_max);
            src += x_max + x_pixel_advance;
        } else {
            for (int x = 0; x < x_max; x++, buffer++, src++) {
                *buffer = *src & mask;
            }
            src += x_pixel_advance;
        }
    }
}

static const pixel_t *tile_data(const pixel_t *data, int index)
{
    return &data[900 * index];
}

static void draw_footprint_size1(int image_id, int x, int y, color_t color_mask)
{
    const pixel_t *data = image_data(image_id);

    draw_footprint_tile(tile_data(data, 0), x, y, color_mask);
}

static void draw_footprint_size2(int image_id, int x, int y, color_t color_mask)
{
    const pixel_t *data = image_data(image_id);

    int index = 0;
    draw_footprint_tile(tile_data(data, index++), x, y, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 15, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 15, color_mask);

    draw_footprint_tile(tile_data(data, index++), x, y + 30, color_mask);
}

static void draw_footprint_size3(int image_id, int x, int y, color_t color_mask)
{
    const pixel_t *data = image_data(image_id);

    int index = 0;
    draw_footprint_tile(tile_data(data, index++), x, y, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 15, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 15, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 60, y + 30, color_mask);
    draw_footprint_tile(tile_data(data, index++), x, y + 30, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 60, y + 30, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 45, color_mask);

    draw_footprint_tile(tile_data(data, index++), x, y + 60, color_mask);
}

static void draw_footprint_size4(int image_id, int x, int y, color_t color_mask)
{
    const pixel_t *data = image_data(image_id);

    int index = 0;
    draw_footprint_tile(tile_data(data, index++), x, y, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 15, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 15, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 60, y + 30, color_mask);
    draw_footprint_tile(tile_data(data, index++), x, y + 30, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 60, y + 30, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 90, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x - 30, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 90, y + 45, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 60, y + 60, color_mask);
    draw_footprint_tile(tile_data(data, index++), x, y + 60, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 60, y + 60, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 75, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 75, color_mask);

    draw_footprint_tile(tile_data(data, index++), x, y + 90, color_mask);
}

static void draw_footprint_size5(int image_id, int x, int y, color_t color_mask)
{
    const pixel_t *data = image_data(image_id);

    int index = 0;
    draw_footprint_tile(tile_data(data, index++), x, y, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 15, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 15, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 60, y + 30, color_mask);
    draw_footprint_tile(tile_data(data, index++), x, y + 30, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 60, y + 30, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 90, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x - 30, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 45, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 90, y + 45, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 120, y + 60, color_mask);
    draw_footprint_tile(tile_data(data, index++), x - 60, y + 60, color_mask);
    draw_footprint_tile(tile_data(data, index++), x, y + 60, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 60, y + 60, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 120, y + 60, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 90, y + 75, color_mask);
    draw_footprint_tile(tile_data(data, index++), x - 30, y + 75, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 75, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 90, y + 75, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 60, y + 90, color_mask);
    draw_footprint_tile(tile_data(data, index++), x, y + 90, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 60, y + 90, color_mask);

    draw_footprint_tile(tile_data(data, index++), x - 30, y + 105, color_mask);
    draw_footprint_tile(tile_data(data, index++), x + 30, y + 105, color_mask);

    draw_footprint_tile(tile_data(data, index++), x, y + 120, color_mask);
}

void image_draw(int image_id, int x, int y)
{
    const image *img = image_get(image_id);
    const pixel_t *data = image_data(image_id);
    if (!data) {
        return;
    }

    if (img->draw.is_fully_compressed) {
        draw_compressed(img, data, x, y, img->height);
    } else {
        draw_uncompressed(img, data, x, y, 0, DRAW_TYPE_NONE);
    }
}

void image_draw_enemy(int image_id, int x, int y)
{
    if (image_id <= 0 || image_id >= 801) {
        return;
    }
    const image *img = image_get_enemy(image_id);
    const pixel_t *data = image_data_enemy(image_id);
    if (data) {
        draw_compressed(img, data, x, y, img->height);
    }
}

void image_draw_masked(int image_id, int x, int y, color_t color_mask)
{
    const image *img = image_get(image_id);
    const pixel_t *data = image_data(image_id);
    if (!data) {
        return;
    }

    if (img->draw.type == IMAGE_TYPE_ISOMETRIC) {
        log_error("use image_draw_isometric_footprint for isometric!", 0, image_id);
        return;
    }

    if (img->draw.is_fully_compressed) {
        if (!color_mask) {
            draw_compressed(img, data, x, y, img->height);
        } else {
            draw_compressed_and(img, data, x, y, img->height, color_mask);
        }
    } else {
        draw_uncompressed(img, data, x, y,
                              color_mask, color_mask ? DRAW_TYPE_AND : DRAW_TYPE_NONE);
    }
}

void image_draw_blend(int image_id, int x, int y, color_t color)
{
    const image *img = image_get(image_id);
    const pixel_t *data = image_data(image_id);
    if (!data) {
        return;
    }

    if (img->draw.type == IMAGE_TYPE_ISOMETRIC) {
        return;
    }

    if (img->draw.is_fully_compressed) {
        draw_compressed_blend(img, data, x, y, img->height, color);
    } else {
        draw_uncompressed(img, data, x, y, color, DRAW_TYPE_BLEND);
    }
}

void image_draw_blend_alpha(int image_id, int x, int y, color_t color)
{
    const image *img = image_get(image_id);
    const pixel_t *data = image_data(image_id);
    if (!data) {
        return;
    }

    if (img->draw.type == IMAGE_TYPE_ISOMETRIC) {
        return;
    }

    if (img->draw.is_fully_compressed) {
        draw_compressed_blend_alpha(img, data, x, y, img->height, color);
    }
}

void image_draw_letter(font_t font, int letter_id, int x, int y, color_t color)
{
    const image *img = image_letter(letter_id);
    const pixel_t *data = image_data_letter(letter_id);
    if (!data) {
        return;
    }
    if (img->draw.is_fully_compressed) {
        if (color) {
            draw_compressed_set(img, data, x, y, img->height, color);
        } else {
            draw_compressed(img, data, x, y, img->height);
        }
    } else {
        draw_uncompressed(img, data, x, y,
            color, color ? DRAW_TYPE_SET : DRAW_TYPE_NONE);
    }
}

void image_draw_fullscreen_background(int image_id)
{
    int s_width = screen_width();
    int s_height = screen_height();
    if (s_width > 1024 || s_height > 768) {
        graphics_clear_screen();
    }
    image_draw(image_id, (s_width - 1024) / 2, (s_height - 768) / 2);
}

void image_draw_isometric_footprint(int image_id, int x, int y, color_t color_mask)
{
    const image *img = image_get(image_id);
    if (img->draw.type != IMAGE_TYPE_ISOMETRIC) {
        return;
    }
    switch (img->width) {
        case 58:
            draw_footprint_size1(image_id, x, y, color_mask);
            break;
        case 118:
            draw_footprint_size2(image_id, x, y, color_mask);
            break;
        case 178:
            draw_footprint_size3(image_id, x, y, color_mask);
            break;
        case 238:
            draw_footprint_size4(image_id, x, y, color_mask);
            break;
        case 298:
            draw_footprint_size5(image_id, x, y, color_mask);
            break;
    }
}

void image_draw_isometric_footprint_from_draw_tile(int image_id, int x, int y, color_t color_mask)
{
    const image *img = image_get(image_id);
    if (img->draw.type != IMAGE_TYPE_ISOMETRIC) {
        return;
    }
    switch (img->width) {
        case 58:
            draw_footprint_size1(image_id, x, y, color_mask);
            break;
        case 118:
            draw_footprint_size2(image_id, x + 30, y - 15, color_mask);
            break;
        case 178:
            draw_footprint_size3(image_id, x + 60, y - 30, color_mask);
            break;
        case 238:
            draw_footprint_size4(image_id, x + 90, y - 45, color_mask);
            break;
        case 298:
            draw_footprint_size5(image_id, x + 120, y - 60, color_mask);
            break;
    }
}

void image_draw_isometric_top(int image_id, int x, int y, color_t color_mask)
{
    const image *img = image_get(image_id);
    if (img->draw.type != IMAGE_TYPE_ISOMETRIC) {
        return;
    }
    if (!img->draw.has_compressed_part) {
        return;
    }
    const pixel_t *data = &image_data(image_id)[img->draw.uncompressed_length];

    int height = img->height;
    switch (img->width) {
        case 58:
            y -= img->height - 30;
            height -= 16;
            break;
        case 118:
            x -= 30;
            y -= img->height - 60;
            height -= 31;
            break;
        case 178:
            x -= 60;
            y -= img->height - 90;
            height -= 46;
            break;
        case 238:
            x -= 90;
            y -= img->height - 120;
            height -= 61;
            break;
        case 298:
            x -= 120;
            y -= img->height - 150;
            height -= 76;
            break;
    }
    if (!color_mask) {
        draw_compressed(img, data, x, y, height);
    } else {
        draw_compressed_and(img, data, x, y, height, color_mask);
    }
}

void image_draw_isometric_top_from_draw_tile(int image_id, int x, int y, color_t color_mask)
{
    const image *img = image_get(image_id);
    if (img->draw.type != IMAGE_TYPE_ISOMETRIC) {
        return;
    }
    if (!img->draw.has_compressed_part) {
        return;
    }
    const pixel_t *data = &image_data(image_id)[img->draw.uncompressed_length];

    int height = img->height;
    switch (img->width) {
        case 58:
            y -= img->height - 30;
            height -= 16;
            break;
        case 118:
            y -= img->height - 45;
            height -= 31;
            break;
        case 178:
            y -= img->height - 60;
            height -= 46;
            break;
        case 238:
            y -= img->height - 75;
            height -= 61;
            break;
        case 298:
            y -= img->height - 90;
            height -= 76;
            break;
    }
    if (!color_mask) {
        draw_compressed(img, data, x, y, height);
    } else {
        draw_compressed_and(img, data, x, y, height, color_mask);
    }
}

static pixel_t color_average(const image *img, const pixel_t *data, int x, int y, unsigned int scale_factor)
{
    x *= scale_factor;
    y *= scale_factor;
    int r = 0, g = 0, b = 0;
    int num_colors = 0;
    int num_transparent = 0;
    int max_x = x + scale_factor;
    int max_y = y + scale_factor;
    while (y < max_y) {
        if (y == img->height) {
            break;
        }
        int current_x = x;
        while (current_x < max_x) {
            if (current_x == img->width) {
                break;
            }
            pixel_t color = data[y * img->width + current_x];
            if (color == PIXEL_SG2_TRANSPARENT) {
                num_transparent++;
            } else {
                r += color & 0x1f;
                g += (color >> 5) & 0x1f;
                b += (color >> 10) & 0x1f;
                num_colors++;
            }
            current_x++;
        }
        y++;
    }
    if (num_transparent > num_colors) {
        return PIXEL_SG2_TRANSPARENT;
    }
    if (!num_colors) {
        return PIXEL_SG2_TRANSPARENT;
    }
    return (r / num_colors) | ((g / num_colors) << 5) | ((b / num_colors) << 10);
}

void image_draw_scaled_down(int image_id, int x_offset, int y_offset, unsigned int scale_factor)
{
    const image *img = image_get(image_id);
    const pixel_t *data = image_data(image_id);

    if (!data || img->draw.type == IMAGE_TYPE_ISOMETRIC || img->draw.is_fully_compressed || !scale_factor) {
        return;
    }

    int width = img->width / scale_factor;
    int height = img->height / scale_factor;

    if (!width || !height) {
        return;
    }

    const clip_info *clip = graphics_get_clip_info(x_offset, y_offset, width, height);
    if (!clip->is_visible) {
        return;
    }
    for (int y = clip->clipped_pixels_top; y < height - clip->clipped_pixels_bottom; y++) {
        pixel_t *dst = graphics_get_pixel(x_offset + clip->clipped_pixels_left, y_offset + y);
        int x_max = width - clip->clipped_pixels_right;

        for (int x = clip->clipped_pixels_left; x < x_max; x++, dst++) {
            *dst = color_average(img, data, x, y, scale_factor);
        }
    }
}
