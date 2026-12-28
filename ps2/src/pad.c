/*
 * Controller input. The game already knows how to translate a joystick to mouse movement:
 * the DualShock is presented as a joystick with 4 axes and a number of buttons.
 */
#include "ps2.h"

#include "input/hotkey.h"
#include "input/joystick.h"
#include "input/keyboard.h"
#include "input/mouse.h"
#include "game/system.h"

#include <delaythread.h>
#include <kernel.h>
#include <libpad.h>
#include <stdio.h>
#include <string.h>

#define PORT 0
#define SLOT 0
#define JOYSTICK_ID 1
#define PAD_SERVER 0x80000100
#define PAD_SERVER_ROM 0x8000010f
#define JOYSTICK_GUID "ps2-dualshock"

// The same buttons as in Open PS2 Loader
#define SHOULDER_BUTTONS (PAD_L1 | PAD_L2 | PAD_R1 | PAD_R2)
#define EXIT_BUTTONS (SHOULDER_BUTTONS | PAD_START | PAD_SELECT)

// Positions in the buffer that rom0:PADMAN fills
#define BUFFER_STATE 4
#define BUFFER_BUTTONS 10
#define LOADER_RESET_MILLIS 1000

enum {
    AXIS_CURSOR_X,
    AXIS_CURSOR_Y,
    AXIS_SCROLL_X,
    AXIS_SCROLL_Y
};

enum {
    BUTTON_CLICK,
    BUTTON_RIGHT_CLICK,
    BUTTON_FASTER,
    BUTTON_PAUSE,
    BUTTON_LEGION,
    BUTTON_ROTATE_LEFT,
    BUTTON_ROTATE_RIGHT,
    BUTTON_SPEED_UP,
    BUTTON_SPEED_DOWN,
    BUTTON_WHEEL_UP,
    BUTTON_WHEEL_DOWN
};

static struct {
    int is_configured;
    int buttons;
    int is_key_pressed; /**< The click button was pressed on the on-screen keyboard */
    int select_used;
    int is_combination; /**< Buttons are used to leave the game */
} data;

static uint8_t pad_buffer[256] __attribute__((aligned(64)));

// pad_open.S
int ps2_pad_open(int port, int slot, void *buffer);
uint32_t ps2_pad_open_caller;

extern uint32_t _ftext[];
extern uint32_t _etext[];

/** @return True if the program that started the game watches the controller for its own button combination */
static int is_watched_by_loader(void)
{
    return ps2_pad_open_caller &&
        (ps2_pad_open_caller < (uint32_t) _ftext || ps2_pad_open_caller >= (uint32_t) _etext);
}

static void add_mapping(joystick_model *model, mapping_action action, joystick_element type, int id, int position)
{
    mapping_element *mapping = &model->mapping[model->num_mappings++];
    mapping->action = action;
    mapping->element[0].type = type;
    mapping->element[0].id = id;
    mapping->element[0].position = position;
}

static void add_axis(joystick_model *model, mapping_action negative, mapping_action positive, int id)
{
    add_mapping(model, negative, JOYSTICK_ELEMENT_AXIS, id, JOYSTICK_AXIS_NEGATIVE);
    add_mapping(model, positive, JOYSTICK_ELEMENT_AXIS, id, JOYSTICK_AXIS_POSITIVE);
}

static void add_button(joystick_model *model, mapping_action action, int id)
{
    add_mapping(model, action, JOYSTICK_ELEMENT_BUTTON, id, 0);
}

void ps2_pad_init(void)
{
    if (!ps2_wait_for_driver(PAD_SERVER, PAD_SERVER_ROM)) {
        ps2_boot_fail("The controller driver does not respond.");
    }
    padInit(0);
    if (!ps2_pad_open(PORT, SLOT, pad_buffer)) {
        printf("Unable to open controller port\n");
    }

    static joystick_model model;
    model.connected_joysticks = 0;
    strcpy(model.name, "DualShock");
    strcpy(model.guid, JOYSTICK_GUID);
    add_axis(&model, MAPPING_ACTION_MOUSE_CURSOR_LEFT, MAPPING_ACTION_MOUSE_CURSOR_RIGHT, AXIS_CURSOR_X);
    add_axis(&model, MAPPING_ACTION_MOUSE_CURSOR_UP, MAPPING_ACTION_MOUSE_CURSOR_DOWN, AXIS_CURSOR_Y);
    add_axis(&model, MAPPING_ACTION_SCROLL_MAP_LEFT, MAPPING_ACTION_SCROLL_MAP_RIGHT, AXIS_SCROLL_X);
    add_axis(&model, MAPPING_ACTION_SCROLL_MAP_UP, MAPPING_ACTION_SCROLL_MAP_DOWN, AXIS_SCROLL_Y);
    add_mapping(&model, MAPPING_ACTION_SCROLL_WINDOW_UP, JOYSTICK_ELEMENT_AXIS, AXIS_SCROLL_Y, JOYSTICK_AXIS_NEGATIVE);
    add_mapping(&model, MAPPING_ACTION_SCROLL_WINDOW_DOWN, JOYSTICK_ELEMENT_AXIS, AXIS_SCROLL_Y, JOYSTICK_AXIS_POSITIVE);
    add_button(&model, MAPPING_ACTION_LEFT_MOUSE_BUTTON, BUTTON_CLICK);
    add_button(&model, MAPPING_ACTION_RIGHT_MOUSE_BUTTON, BUTTON_RIGHT_CLICK);
    add_button(&model, MAPPING_ACTION_FASTER_MOUSE_CURSOR_SPEED, BUTTON_FASTER);
    add_button(&model, MAPPING_ACTION_TOGGLE_PAUSE, BUTTON_PAUSE);
    add_button(&model, MAPPING_ACTION_CYCLE_LEGION, BUTTON_LEGION);
    add_button(&model, MAPPING_ACTION_ROTATE_MAP_LEFT, BUTTON_ROTATE_LEFT);
    add_button(&model, MAPPING_ACTION_ROTATE_MAP_RIGHT, BUTTON_ROTATE_RIGHT);
    add_button(&model, MAPPING_ACTION_INCREASE_GAME_SPEED, BUTTON_SPEED_UP);
    add_button(&model, MAPPING_ACTION_DECREASE_GAME_SPEED, BUTTON_SPEED_DOWN);
    add_button(&model, MAPPING_ACTION_SCROLL_WINDOW_UP, BUTTON_WHEEL_UP);
    add_button(&model, MAPPING_ACTION_SCROLL_WINDOW_DOWN, BUTTON_WHEEL_DOWN);
    joystick_add_model(&model);
    joystick_add(JOYSTICK_ID, JOYSTICK_GUID);
}

static int read_pad(struct padButtonStatus *status)
{
    int state = padGetState(PORT, SLOT);
    if (state == PAD_STATE_DISCONN) {
        data.is_configured = 0;
        return 0;
    }
    if (state != PAD_STATE_STABLE && state != PAD_STATE_FINDCTP1) {
        return 0;
    }
    if (!data.is_configured) {
        // Switch to analog mode
        data.is_configured = 1;
        int num_modes = padInfoMode(PORT, SLOT, PAD_MODETABLE, -1);
        for (int i = 0; i < num_modes; i++) {
            if (padInfoMode(PORT, SLOT, PAD_MODETABLE, i) == PAD_TYPE_DUALSHOCK) {
                padSetMainMode(PORT, SLOT, PAD_MMODE_DUALSHOCK, PAD_MMODE_LOCK);
                return 0;
            }
        }
    }
    return padRead(PORT, SLOT, status) != 0;
}

int ps2_pad_buttons(void)
{
    struct padButtonStatus status;
    if (!read_pad(&status)) {
        return 0;
    }
    return 0xffff ^ status.btns;
}

static void set_axis(int axis, int value)
{
    if (value > 32767) {
        value = 32767;
    } else if (value < -32767) {
        value = -32767;
    }
    joystick_update_element(JOYSTICK_ID, JOYSTICK_ELEMENT_AXIS, axis, value, 0);
}

static void set_button(int button, int is_down)
{
    joystick_update_element(JOYSTICK_ID, JOYSTICK_ELEMENT_BUTTON, button, is_down ? 1 : 0, 0);
}

/** @return -1, 0 or 1 */
static int digital_axis(int buttons, int negative, int positive)
{
    return ((buttons & positive) ? 1 : 0) - ((buttons & negative) ? 1 : 0);
}

void ps2_pad_press_exit_buttons(void)
{
    if (!is_watched_by_loader()) {
        return;
    }
    padPortClose(PORT, SLOT); // the driver no longer writes to the buffer
    volatile uint8_t *buffer = (volatile uint8_t *) UNCACHED_SEG(pad_buffer);
    unsigned int start = ps2_get_millis();
    while (ps2_get_millis() - start < LOADER_RESET_MILLIS) {
        // Pressed buttons are 0, in the order of the hardware
        buffer[BUFFER_BUTTONS] = 0xff & ~EXIT_BUTTONS;
        buffer[BUFFER_BUTTONS + 1] = 0xff & ~(EXIT_BUTTONS >> 8);
        buffer[BUFFER_STATE] = PAD_STATE_STABLE;
        DelayThread(1000);
    }
}

void ps2_pad_update(void)
{
    struct padButtonStatus status;
    if (!read_pad(&status)) {
        // Temporarily busy or disconnected: no input
        for (int i = AXIS_CURSOR_X; i <= AXIS_SCROLL_Y; i++) {
            set_axis(i, 0);
        }
        return;
    }
    int buttons = 0xffff ^ status.btns;
    if ((buttons & SHOULDER_BUTTONS) == SHOULDER_BUTTONS) {
        // The start of a button combination of the loader. Without a loader, we have to do it
        if ((buttons & EXIT_BUTTONS) == EXIT_BUTTONS && !is_watched_by_loader()) {
            system_exit();
        }
        data.is_combination = 1;
        data.select_used = data.buttons & PAD_SELECT; // do not show the keyboard
    }
    if (data.is_combination) {
        // Ignored until all are released, also when returning from the menu of the loader
        data.is_combination = buttons != 0;
        buttons = 0;
    }
    int pressed = buttons & ~data.buttons;
    int released = data.buttons & ~buttons;
    data.buttons = buttons;

    int is_analog = (status.mode >> 4) == PAD_TYPE_DUALSHOCK || (status.mode >> 4) == PAD_TYPE_ANALOG;
    int left_x = is_analog ? (status.ljoy_h - 128) * 256 : 0;
    int left_y = is_analog ? (status.ljoy_v - 128) * 256 : 0;
    int right_x = is_analog ? (status.rjoy_h - 128) * 256 : 0;
    int right_y = is_analog ? (status.rjoy_v - 128) * 256 : 0;
    int dpad_x = digital_axis(buttons, PAD_LEFT, PAD_RIGHT);
    int dpad_y = digital_axis(buttons, PAD_UP, PAD_DOWN);
    int is_select = buttons & PAD_SELECT;

    if (is_select) {
        // Select + up/down: game speed
        dpad_x = dpad_y = 0;
        if (buttons & ~PAD_SELECT) {
            data.select_used = 1;
        }
    }
    set_button(BUTTON_SPEED_UP, is_select && (buttons & PAD_UP));
    set_button(BUTTON_SPEED_DOWN, is_select && (buttons & PAD_DOWN));

    // The directional buttons move the cursor slowly, for precision
    set_axis(AXIS_CURSOR_X, left_x + dpad_x * 14000);
    set_axis(AXIS_CURSOR_Y, left_y + dpad_y * 14000);
    set_axis(AXIS_SCROLL_X, right_x);
    set_axis(AXIS_SCROLL_Y, right_y);

    // The on-screen keyboard gets the clicks first
    const mouse *m = mouse_get();
    if ((pressed & PAD_CROSS) && ps2_keyboard_contains(m->x, m->y)) {
        data.is_key_pressed = 1;
        ps2_keyboard_press(m->x, m->y);
    } else if (!(buttons & PAD_CROSS)) {
        data.is_key_pressed = 0;
    }
    set_button(BUTTON_CLICK, (buttons & PAD_CROSS) && !data.is_key_pressed);
    if ((pressed & PAD_SQUARE) && ps2_keyboard_is_visible()) {
        keyboard_backspace();
    }
    if (released & PAD_SELECT) {
        if (!data.select_used) {
            ps2_keyboard_toggle();
        }
        data.select_used = 0;
    }

    set_button(BUTTON_RIGHT_CLICK, buttons & PAD_CIRCLE);
    set_button(BUTTON_FASTER, (buttons & PAD_SQUARE) && !ps2_keyboard_is_visible());
    set_button(BUTTON_LEGION, buttons & PAD_TRIANGLE);
    set_button(BUTTON_PAUSE, buttons & PAD_START);
    set_button(BUTTON_WHEEL_UP, buttons & PAD_L1);
    set_button(BUTTON_WHEEL_DOWN, buttons & PAD_R1);
    set_button(BUTTON_ROTATE_LEFT, buttons & PAD_L2);
    set_button(BUTTON_ROTATE_RIGHT, buttons & PAD_R2);
}
