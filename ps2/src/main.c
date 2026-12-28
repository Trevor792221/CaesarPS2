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
#include "graphics/graphics.h"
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

#define DRIVER_TIMEOUT_MILLIS 5000
#define EXIT_TIMEOUT_MILLIS 5000
#define MAX_MODULE_ID 0x7fff

extern unsigned char libsd_irx[];
extern unsigned int size_libsd_irx;
extern unsigned char audsrv_irx[];
extern unsigned int size_audsrv_irx;

unsigned int ps2_get_millis(void)
{
    return (unsigned int) (GetTimerSystemTime() / (kBUSCLK / 1000));
}

int ps2_wait_for_driver(int server, int other_server)
{
    static SifRpcClientData_t client __attribute__((aligned(64)));
    unsigned int start = ps2_get_millis();
    do {
        client.server = 0;
        if (SifBindRpc(&client, server, 0) >= 0 && client.server) {
            return 1;
        }
        client.server = 0;
        if (other_server && SifBindRpc(&client, other_server, 0) >= 0 && client.server) {
            return 1;
        }
        DelayThread(1000);
    } while (ps2_get_millis() - start < DRIVER_TIMEOUT_MILLIS);
    return 0;
}

static void load_rom_module(const char *name)
{
    ps2_boot_step("Loading driver %s", name);
    int id = SifLoadModule(name, 0, NULL);
    if (id < 0) {
        ps2_boot_step("  Failed: %d", id);
    }
}

static int load_module(const char *name, void *module, unsigned int size)
{
    ps2_boot_step("Loading driver %s", name);
    int result = 0;
    int id = SifExecModuleBuffer(module, size, 0, NULL, &result);
    // Result 1 = the module did not stay in memory.
    // When the I/O processor does not support this way of loading, the result is the address of the module.
    if (id <= 0 || id > MAX_MODULE_ID || result == 1) {
        ps2_boot_step("  Failed: %d, %d", id, result);
        return 0;
    }
    return 1;
}

static void init_iop(void)
{
    ps2_boot_step("Resetting the I/O processor");
    SifInitRpc(0);
    while (!SifIopReset("", 0)) {}
    while (!SifIopSync()) {}
    ps2_boot_step("Connecting to the I/O processor");
    SifInitRpc(0);
    SifInitIopHeap();
    SifLoadFileInit();
    int patch = sbv_patch_enable_lmb();
    if (patch != 0) { // not a problem when the program that started the game did this already
        ps2_boot_step("  Loading from memory: %d", patch);
    }
    sbv_patch_disable_prefix_check();

    load_rom_module("rom0:SIO2MAN");
    load_rom_module("rom0:MCMAN");
    load_rom_module("rom0:MCSERV");
    load_rom_module("rom0:PADMAN");
    ps2_sound_set_available(load_module("libsd", libsd_irx, size_libsd_irx) &&
        load_module("audsrv", audsrv_irx, size_audsrv_irx));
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

/** Returns to the program that started the game, or to the browser of the console */
static void leave_game(void)
{
    game_exit(); // saves the settings
    ps2_sound_shutdown();
    ps2_screen_off();
    ps2_pad_press_exit_buttons();

    // Stop all drivers, also when one of them does not respond
    unsigned int start = ps2_get_millis();
    while (!SifIopReset("", 0) && ps2_get_millis() - start < EXIT_TIMEOUT_MILLIS) {}
    while (!SifIopSync() && ps2_get_millis() - start < EXIT_TIMEOUT_MILLIS) {}
    SifInitRpc(0);
    SifExitRpc();
    // Loaders replace this function, unlike LoadExecPS2
    Exit(0);
}

int main(int argc, char **argv)
{
    ChangeThreadPriority(GetThreadId(), THREAD_PRIORITY_MAIN);
    ps2_crash_init();
    ps2_screen_init(0);
    ps2_boot_begin(system_create_framebuffer(SCREEN_WIDTH, SCREEN_HEIGHT));
    init_iop();

    ps2_boot_step("Starting the controller");
    ps2_pad_init();
    ps2_boot_step("Starting the memory card");
    ps2_memcard_init();
    const char *error = pack_init();
    if (error) {
        ps2_boot_fail(error);
    }
    if (is_progressive_requested()) {
        ps2_screen_init(1);
    }

    if (!game_pre_init()) {
        ps2_boot_fail("Unable to load the game texts.");
    }
    time_set_millis(ps2_get_millis());
    if (!game_init()) {
        ps2_boot_fail("Unable to load the game graphics.");
    }
    ps2_boot_step("Starting the game");

    int x = SCREEN_WIDTH / 2;
    int y = SCREEN_HEIGHT / 2;
    system_set_mouse_position(&x, &y);
    mouse_set_position(x, y);
    mouse_set_inside_window(1);
    mouse_set_window_focus(1);

    ps2_boot_end();
    while (!ps2_screen_is_exit_requested()) {
        run_frame();
    }

    leave_game();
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
