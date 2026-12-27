/*
 * Startup screen: shows every step of the startup and the progress of loading. When a console stops,
 * a photo of this screen tells where.
 */
#include "ps2.h"

#include <kernel.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define MARGIN_X 56
#define MARGIN_Y 40
#define LINE_HEIGHT 20
#define FIRST_STEP_LINE 4
#define MAX_STEPS 13
#define LINE_LENGTH 64
#define REFRESH_MILLIS 250

extern const unsigned char msx[]; // 8x8 font from libdebug

static struct {
    int active;
    int thread_id;
    pixel_t *canvas;
    char steps[MAX_STEPS][LINE_LENGTH];
    int num_steps;
    unsigned int step_start;
    unsigned int step_bytes;
    unsigned int last_refresh;
} data;

static void draw_text(int line, const char *text, color_t color)
{
    pixel_t pixel = COLOR_TO_PIXEL(color);
    int y_start = MARGIN_Y + line * LINE_HEIGHT;
    for (int x = MARGIN_X; *text && x + 8 <= SCREEN_WIDTH; text++, x += 8) {
        const unsigned char *glyph = &msx[(unsigned char) *text * 8];
        for (int y = 0; y < 16; y++) { // double height
            pixel_t *dst = &data.canvas[(y_start + y) * SCREEN_WIDTH + x];
            for (int bit = 0; bit < 8; bit++) {
                if (glyph[y / 2] & (0x80 >> bit)) {
                    dst[bit] = pixel;
                }
            }
        }
    }
}

static void clear(void)
{
    memset(data.canvas, 0, SCREEN_WIDTH * SCREEN_HEIGHT * sizeof(pixel_t));
}

static void draw(const char *error)
{
    clear();
    draw_text(0, "Caesar III for PlayStation 2 - build " PS2_BUILD, COLOR_WHITE);
    draw_text(1, "If it stops here, a photo of this screen shows why.", COLOR_MOUSE_LIGHT_GRAY);
    for (int i = 0; i < data.num_steps; i++) {
        int is_current = i == data.num_steps - 1;
        draw_text(FIRST_STEP_LINE + i, data.steps[i], is_current ? COLOR_WHITE : COLOR_MOUSE_MEDIUM_GRAY);
    }
    int line = FIRST_STEP_LINE + data.num_steps;
    unsigned int millis = ps2_get_millis() - data.step_start;
    if (data.step_bytes) {
        char text[LINE_LENGTH];
        unsigned int kb = data.step_bytes / 1024;
        snprintf(text, LINE_LENGTH, "  %u KB, %u KB per second", kb, millis ? kb * 1000 / millis : 0);
        draw_text(line, text, COLOR_WHITE);
    }
    if (error) {
        draw_text(line + 1, error, COLOR_FONT_RED);
    }
    ps2_screen_show_canvas();
    data.last_refresh = ps2_get_millis();
}

void ps2_boot_begin(pixel_t *canvas)
{
    data.canvas = canvas;
    data.thread_id = GetThreadId();
    data.active = 1;
}

void ps2_boot_step(const char *format, ...)
{
    if (!data.active || GetThreadId() != data.thread_id) {
        return;
    }
    if (data.num_steps == MAX_STEPS) {
        memmove(data.steps[0], data.steps[1], sizeof(data.steps) - sizeof(data.steps[0]));
        data.num_steps--;
    }
    va_list args;
    va_start(args, format);
    vsnprintf(data.steps[data.num_steps++], LINE_LENGTH, format, args);
    va_end(args);
    data.step_start = ps2_get_millis();
    data.step_bytes = 0;
    draw(0);
}

void ps2_boot_progress(int bytes)
{
    if (!data.active || GetThreadId() != data.thread_id) {
        return;
    }
    data.step_bytes += bytes;
    if (ps2_get_millis() - data.last_refresh >= REFRESH_MILLIS) {
        draw(0);
    }
}

void ps2_boot_end(void)
{
    data.active = 0;
    clear();
}

void ps2_boot_fail(const char *message)
{
    printf("%s\n", message);
    draw(message);
    while (1) {
        SleepThread();
    }
}
