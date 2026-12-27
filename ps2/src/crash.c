/*
 * Shows what went wrong when the program crashes. The addresses can be translated to a line in the
 * source with addr2line, using the same build of the program.
 */
#include "ps2.h"

#include <debug.h>
#include <kernel.h>
#include <stdint.h>

#define MAX_CALLERS 24
#define STACK_WORDS_TO_SEARCH 4096
#define MEMORY_END 0x2000000

extern void ps2_crash_handler(void);
extern uint32_t _ftext[];
extern uint32_t _etext[];

uint32_t ps2_crash_registers[32] __attribute__((aligned(16)));
uint8_t ps2_crash_stack[0x4000] __attribute__((aligned(16)));

static const char *const CAUSES[] = {
    "interrupt", "TLB modification", "invalid address (read)", "invalid address (write)",
    "misaligned address (read)", "misaligned address (write)", "bus error (instruction)", "bus error (data)",
    "syscall", "breakpoint", "invalid instruction", "coprocessor", "overflow", "trap", "?", "?"
};

/** Return addresses follow a call instruction with its delay slot */
static int is_return_address(uint32_t address)
{
    if ((address & 3) || address < (uint32_t) _ftext + 8 || address >= (uint32_t) _etext) {
        return 0;
    }
    uint32_t instruction = ((uint32_t *) address)[-2];
    return instruction >> 26 == 3 || (instruction & 0xfc00003f) == 9; // jal, jalr
}

/** Continues here after an exception, on its own stack */
void ps2_crash_show(uint32_t cause, uint32_t bad_address, uint32_t program_counter)
{
    DIntr(); // no other threads
    init_scr();
    scr_printf("\n\n    Caesar III has crashed. Please report a photo of this screen.\n\n");
    scr_printf("    Build %s: %s\n", PS2_BUILD, CAUSES[(cause >> 2) & 15]);
    scr_printf("    At %08x, address %08x, cause %08x\n\n", (unsigned int) program_counter,
        (unsigned int) bad_address, (unsigned int) cause);
    for (int i = 0; i < 32; i++) {
        scr_printf("%s%2d:%08x%s", i % 4 ? "  " : "    ", i, (unsigned int) ps2_crash_registers[i],
            i % 4 == 3 ? "\n" : "");
    }
    scr_printf("\n    Called from:");
    uint32_t sp = ps2_crash_registers[29];
    int callers = 0;
    if (!(sp & 3) && sp >= (uint32_t) _etext && sp < MEMORY_END) {
        for (int i = 0; i < STACK_WORDS_TO_SEARCH && sp + 4 * i < MEMORY_END && callers < MAX_CALLERS; i++) {
            uint32_t value = ((uint32_t *) sp)[i];
            if (is_return_address(value)) {
                scr_printf("%s%08x", callers % 6 ? " " : "\n    ", (unsigned int) value);
                callers++;
            }
        }
    }
    while (1) {}
}

void ps2_crash_init(void)
{
    for (int i = 1; i <= 3; i++) {
        SetVTLBRefillHandler(i, ps2_crash_handler);
    }
    for (int i = 4; i <= 7; i++) {
        SetVCommonHandler(i, ps2_crash_handler);
    }
    for (int i = 10; i <= 13; i++) {
        SetVCommonHandler(i, ps2_crash_handler);
    }
    FlushCache(0);
    FlushCache(2);
}
