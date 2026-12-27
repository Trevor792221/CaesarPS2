/*
 * On-screen keyboard, shown whenever the game asks for text. Keys are clicked with the cursor.
 */
#include "ps2.h"

#include "game/system.h"
#include "graphics/graphics.h"
#include "graphics/text.h"
#include "input/keyboard.h"
#include "input/mouse.h"

#include <string.h>

#define KEY_WIDTH 30
#define KEY_HEIGHT 24
#define COLUMNS 11
#define ROWS 4
#define BORDER 4
#define WIDTH (COLUMNS * KEY_WIDTH + 2 * BORDER)
#define HEIGHT (ROWS * KEY_HEIGHT + 2 * BORDER)

// Special keys, two columns wide
#define KEY_SHIFT '\1'
#define KEY_BACKSPACE '\2'
#define KEY_ENTER '\3'
#define KEY_SPACE '\4'

static const char KEYS[ROWS][COLUMNS + 1] = {
    "1234567890-",
    "QWERTYUIOP'",
    "ASDFGHJKL\2\2",
    "\1ZXCVBNM\4\3\3"
};

static struct {
    int was_capturing;
    int is_visible;
    int is_lower;
    int input_y;
    int is_drawn;
    int x;
    int y;
    pixel_t background[WIDTH * HEIGHT];
} data;

static void update_position(void)
{
    // Stay away from the text input, and the buttons right below it
    data.x = (SCREEN_WIDTH - WIDTH) / 2;
    data.y = data.input_y > 200 ? 10 : SCREEN_HEIGHT - HEIGHT - 10;
}

void ps2_keyboard_update(void)
{
    int is_capturing = keyboard_is_capturing();
    if (is_capturing != data.was_capturing) {
        data.was_capturing = is_capturing;
        data.is_visible = is_capturing;
        data.is_lower = 0;
    }
    update_position();
}

void ps2_keyboard_toggle(void)
{
    if (keyboard_is_capturing()) {
        data.is_visible = !data.is_visible;
    }
}

int ps2_keyboard_is_visible(void)
{
    return data.is_visible;
}

int ps2_keyboard_contains(int x, int y)
{
    return data.is_visible && x >= data.x && x < data.x + WIDTH && y >= data.y && y < data.y + HEIGHT;
}

static char get_key(int x, int y)
{
    if (x < data.x + BORDER || y < data.y + BORDER) {
        return 0;
    }
    int column = (x - data.x - BORDER) / KEY_WIDTH;
    int row = (y - data.y - BORDER) / KEY_HEIGHT;
    if (column >= COLUMNS || row >= ROWS) {
        return 0;
    }
    return KEYS[row][column];
}

void ps2_keyboard_press(int x, int y)
{
    char key = get_key(x, y);
    switch (key) {
        case 0:
            break;
        case KEY_SHIFT:
            data.is_lower = !data.is_lower;
            break;
        case KEY_BACKSPACE:
            keyboard_backspace();
            break;
        case KEY_ENTER:
            keyboard_return();
            break;
        case KEY_SPACE:
            keyboard_text(" ");
            break;
        default: {
            char text[2] = {key, 0};
            if (key >= 'A' && key <= 'Z') {
                if (data.is_lower) {
                    text[0] += 'a' - 'A';
                } else {
                    // Just like on a phone: only the first letter is a capital
                    data.is_lower = 1;
                }
            }
            keyboard_text(text);
            break;
        }
    }
}

static void draw_key(char key, int x, int y, int width, int is_focused)
{
    char label[8] = {key, 0};
    if (key >= 'A' && key <= 'Z' && data.is_lower) {
        label[0] += 'a' - 'A';
    } else if (key == KEY_SHIFT) {
        strcpy(label, data.is_lower ? "ABC" : "abc");
    } else if (key == KEY_BACKSPACE) {
        strcpy(label, "Delete");
    } else if (key == KEY_ENTER) {
        strcpy(label, "OK");
    } else if (key == KEY_SPACE) {
        strcpy(label, "_");
    }
    graphics_fill_rect(x + 1, y + 1, width - 2, KEY_HEIGHT - 2, is_focused ? COLOR_FONT_YELLOW : COLOR_SIDEBAR);
    text_draw_centered((const uint8_t *) label, x, y + 7, width, FONT_NORMAL_PLAIN, COLOR_BLACK);
}

void ps2_keyboard_draw(void)
{
    if (!data.is_visible) {
        return;
    }
    data.is_drawn = 1;
    graphics_reset_dialog();
    graphics_reset_clip_rectangle();
    graphics_save_to_buffer(data.x, data.y, WIDTH, HEIGHT, data.background);
    graphics_fill_rect(data.x, data.y, WIDTH, HEIGHT, COLOR_BLACK);

    const mouse *m = mouse_get();
    char focus = get_key(m->x, m->y);
    for (int row = 0; row < ROWS; row++) {
        for (int column = 0; column < COLUMNS; column++) {
            char key = KEYS[row][column];
            int width = 1;
            while (column + width < COLUMNS && KEYS[row][column + width] == key) {
                width++;
            }
            draw_key(key, data.x + BORDER + column * KEY_WIDTH, data.y + BORDER + row * KEY_HEIGHT,
                width * KEY_WIDTH, key == focus);
            column += width - 1;
        }
    }
}

void ps2_keyboard_restore(void)
{
    if (data.is_drawn) {
        data.is_drawn = 0;
        graphics_draw_from_buffer(data.x, data.y, WIDTH, HEIGHT, data.background);
    }
}

// Functions required by the game

void system_keyboard_set_input_rect(int x, int y, int width, int height)
{
    if (height) {
        data.input_y = y;
    }
}

void system_keyboard_show(void)
{
    data.is_visible = 1;
}

void system_keyboard_hide(void)
{
    data.is_visible = 0;
}

void system_start_text_input(void) {}

void system_stop_text_input(void) {}

key_type system_keyboard_key_for_symbol(const char *name)
{
    return KEY_TYPE_NONE;
}

const char *system_keyboard_key_name(key_type key)
{
    return "";
}

const char *system_keyboard_key_modifier_name(key_modifier_type modifier)
{
    return "";
}
