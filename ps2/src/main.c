/*
 * Entry point of Julius, the open source version of Caesar III, for the PlayStation 2.
 */
#include "ps2.h"

#include "core/calc.h"
#include "core/config.h"
#include "core/log.h"
#include "core/time.h"
#include "game/game.h"
#include "game/settings.h"
#include "game/system.h"
#include "input/mouse.h"
#include "pack.h"

#include <audsrv.h>
#include <delaythread.h>
#include <iopcontrol.h>
#include <iopheap.h>
#include <kernel.h>
#include <libpad.h>
#include <loadfile.h>
#include <sbv_patches.h>
#include <sifrpc.h>
#include <stdio.h>
#include <stdlib.h>
#include <timer.h>

extern unsigned char libsd_irx[];
extern unsigned int size_libsd_irx;
extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

unsigned int ps2_get_millis(void)
{
    return (unsigned int) (GetTimerSystemTime() / (kBUSCLK / 1000));
}

static void load_rom_module(const char *name)
{
    int id = SifLoadModule(name, 0, NULL);
    if (id < 0) {
        printf("Unable to load %s: %d\n", name, id);
    }
}

static void load_module(const char *name, void *module, unsigned int size)
{
    int result = 0;
    int id = SifExecModuleBuffer(module, size, 0, NULL, &result);
    if (id < 0) {
        printf("Unable to load %s: %d\n", name, id);
    }
}

static void init_iop(void)
{
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    SifInitRpc(0);
    SifInitIopHeap();
    SifLoadFileInit();
    sbv_patch_enable_lmb();
    sbv_patch_disable_prefix_check();

    load_rom_module("rom0:SIO2MAN");
    load_rom_module("rom0:MCMAN");
    load_rom_module("rom0:MCSERV");
    load_rom_module("rom0:PADMAN");
    load_module("libsd", libsd_irx, size_libsd_irx);
    load_module("audsrv", audsrv_irx, size_audsrv_irx);
}

/** Hold triangle during startup for progressive scan, for component cables */
static int is_progressive_requested(void)
{
    for (int i = 0; i < 50; i++) {
        if (ps2_pad_buttons() & PAD_TRIANGLE) {
            return 1;
        }
        DelayThread(10000);
    }
    return 0;
}

static void run_frame(void)
{
    time_set_millis(ps2_get_millis());
    ps2_pad_update();
    game_run();
    game_draw();
    ps2_keyboard_update();
    ps2_screen_present();
}

int main(int argc, char **argv)
{
    ChangeThreadPriority(GetThreadId(), THREAD_PRIORITY_MAIN);
    init_iop();

    ps2_pad_init();
    ps2_memcard_init();
    if (!pack_init()) {
        ps2_screen_fatal_error("Unable to read the game data from the disc.");
    }
    ps2_screen_init(is_progressive_requested());

    if (!game_pre_init()) {
        ps2_screen_fatal_error("Unable to load the game texts.");
    }
    time_set_millis(ps2_get_millis());
    if (!game_init()) {
        ps2_screen_fatal_error("Unable to load the game graphics.");
    }

    int x = SCREEN_WIDTH / 2;
    int y = SCREEN_HEIGHT / 2;
    system_set_mouse_position(&x, &y);
    mouse_set_position(x, y);
    mouse_set_inside_window(1);
    mouse_set_window_focus(1);

    while (!ps2_screen_is_exit_requested()) {
        run_frame();
    }

    game_exit(); // saves the settings
    LoadExecPS2("rom0:OSDSYS", 0, NULL);
    return 0;
}

// Small functions required by the game

const char *system_version(void)
{
    return "1.8.0 PS2";
}

void system_mouse_get_relative_state(int *x, int *y)
{
    if (x) {
        *x = 0;
    }
    if (y) {
        *y = 0;
    }
}

void system_mouse_set_relative_mode(int enabled) {}

void system_set_mouse_position(int *x, int *y)
{
    *x = calc_bound(*x, 0, SCREEN_WIDTH - 1);
    *y = calc_bound(*y, 0, SCREEN_HEIGHT - 1);
}

void system_move_mouse_cursor(int delta_x, int delta_y)
{
    int x = mouse_get()->x + delta_x;
    int y = mouse_get()->y + delta_y;
    system_set_mouse_position(&x, &y);
    mouse_set_position(x, y);
}

void log_info(const char *msg, const char *param_str, int param_int)
{
    printf("INFO: %s %s %d\n", msg, param_str ? param_str : "", param_int);
}

void log_error(const char *msg, const char *param_str, int param_int)
{
    printf("ERROR: %s %s %d\n", msg, param_str ? param_str : "", param_int);
}
