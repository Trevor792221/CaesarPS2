# int ps2_pad_open(int port, int slot, void *buffer): calls padPortOpen.
#
# Loaders like Open PS2 Loader have a button combination to leave the game. For that, they search the program
# for the start of the function that opens the controller in the official library, to replace the calls to it.
# Until the first printf call, this function has exactly the same instructions as version 1.5 of that library.
# That version uses the same buffer layout as rom0:PADMAN, and it is the buffer that the loader looks at.
# Do not change the order of the instructions, and always call this function directly.

.set noat
.set noreorder

.text
.p2align 4
.global ps2_pad_open
.ent ps2_pad_open
ps2_pad_open:
    addiu   $sp, $sp, -0x90
    sd      $s2, 0x30($sp)
    sd      $s5, 0x60($sp)
    daddu   $s2, $a2, $zero
    sd      $s4, 0x50($sp)
    daddu   $s5, $a0, $zero
    sd      $ra, 0x80($sp)
    daddu   $s4, $a1, $zero
    sd      $s6, 0x70($sp)
    andi    $v0, $s2, 0x000f
    sd      $s3, 0x40($sp)
    sd      $s1, 0x20($sp)
    beq     $v0, $zero, 1f
    sd      $s0, 0x10($sp)
    lui     $a0, %hi(message)
    jal     printf
    addiu   $a0, $a0, %lo(message)
    b       2f
    daddu   $v0, $zero, $zero
1:
    # When a loader replaced the call, it was not our code that called this function
    lui     $v0, %hi(ps2_pad_open_caller)
    sw      $ra, %lo(ps2_pad_open_caller)($v0)
    daddu   $a0, $s5, $zero
    daddu   $a1, $s4, $zero
    jal     padPortOpen
    daddu   $a2, $s2, $zero
2:
    ld      $s0, 0x10($sp)
    ld      $s1, 0x20($sp)
    ld      $s2, 0x30($sp)
    ld      $s3, 0x40($sp)
    ld      $s4, 0x50($sp)
    ld      $s5, 0x60($sp)
    ld      $s6, 0x70($sp)
    ld      $ra, 0x80($sp)
    jr      $ra
    addiu   $sp, $sp, 0x90
.end ps2_pad_open

.section .rodata
message:
    .asciiz "The controller buffer is not aligned\n"
