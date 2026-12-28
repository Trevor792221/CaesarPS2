#ifndef PS2_H
#define PS2_H

#include "graphics/color.h"

// Lower number = higher priority
enum {
    THREAD_PRIORITY_AUDIO = 0x20,
    THREAD_PRIORITY_DISC = 0x30,
    THREAD_PRIORITY_MAIN = 0x40
};

/** Shown when starting and after a crash. Increase it with every release of the program */
#define PS2_BUILD "5"

#define SCREEN_WIDTH 640
#define SCREEN_HEIGHT 480

unsigned int ps2_get_millis(void);

/**
 * Waits until a driver answers, for a limited time. The libraries wait forever when a driver is missing.
 * @param server Number of the driver
 * @param other_server Number in other versions of the driver, or 0
 * @return True if the driver answers
 */
int ps2_wait_for_driver(int server, int other_server);

// boot.c: startup screen. All functions do nothing when the game has started
void ps2_boot_begin(pixel_t *canvas);
void ps2_boot_step(const char *format, ...) __attribute__((format(printf, 1, 2)));
void ps2_boot_progress(int bytes);
void ps2_boot_end(void);
void ps2_boot_fail(const char *message) __attribute__((noreturn));

// crash.c
void ps2_crash_init(void);

// screen.c
void ps2_screen_init(int progressive);
void ps2_screen_show_canvas(void);
/** Puts the canvas on the screen */
void ps2_screen_present(void);
int ps2_screen_is_exit_requested(void);
void ps2_screen_off(void);

// sound.c
void ps2_sound_set_available(int available);
/** Removes effects that are not playing from memory */
void ps2_sound_free_memory(void);
/** Stops all sound. It cannot be started again */
void ps2_sound_shutdown(void);

// pad.c
void ps2_pad_init(void);
/** Buttons currently pressed, as defined in libpad.h */
int ps2_pad_buttons(void);
/** Reads the controller and translates it to input for the game */
void ps2_pad_update(void);
/**
 * Leaves the game the way the loader that started it does with its own button combination.
 * Returns when there is no such loader. Turn the screen off first.
 */
void ps2_pad_press_exit_buttons(void);

// memcard.c
typedef struct {
    char name[32];
} memcard_file;

void ps2_memcard_init(void);
/** Refreshes the list of files on the memory card */
int ps2_memcard_list(const memcard_file **files);
int ps2_memcard_has_file(const char *filename);
/** @return Allocated buffer with the contents of the file, or null */
void *ps2_memcard_read(const char *filename, int *size);
int ps2_memcard_write(const char *filename, const void *buffer, int size);
int ps2_memcard_delete(const char *filename);

// keyboard.c: on-screen keyboard
void ps2_keyboard_update(void);
/** @return True if the position is on the keyboard */
int ps2_keyboard_contains(int x, int y);
void ps2_keyboard_press(int x, int y);
void ps2_keyboard_toggle(void);
int ps2_keyboard_is_visible(void);
void ps2_keyboard_draw(void);
void ps2_keyboard_restore(void);

#endif // PS2_H
