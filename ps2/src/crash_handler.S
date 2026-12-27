# Exception handler: saves the state of the program and continues in ps2_crash_show.
# It only uses k0 and k1, which programs never use, until everything is saved.

.set noat
.set noreorder

.text
.p2align 4
.global ps2_crash_handler
.ent ps2_crash_handler
ps2_crash_handler:
    la      $k0, ps2_crash_registers
    sw      $zero, 0x00($k0)
    sw      $1,  0x04($k0)
    sw      $2,  0x08($k0)
    sw      $3,  0x0c($k0)
    sw      $4,  0x10($k0)
    sw      $5,  0x14($k0)
    sw      $6,  0x18($k0)
    sw      $7,  0x1c($k0)
    sw      $8,  0x20($k0)
    sw      $9,  0x24($k0)
    sw      $10, 0x28($k0)
    sw      $11, 0x2c($k0)
    sw      $12, 0x30($k0)
    sw      $13, 0x34($k0)
    sw      $14, 0x38($k0)
    sw      $15, 0x3c($k0)
    sw      $16, 0x40($k0)
    sw      $17, 0x44($k0)
    sw      $18, 0x48($k0)
    sw      $19, 0x4c($k0)
    sw      $20, 0x50($k0)
    sw      $21, 0x54($k0)
    sw      $22, 0x58($k0)
    sw      $23, 0x5c($k0)
    sw      $24, 0x60($k0)
    sw      $25, 0x64($k0)
    sw      $zero, 0x68($k0)
    sw      $zero, 0x6c($k0)
    sw      $gp, 0x70($k0)
    sw      $sp, 0x74($k0)
    sw      $fp, 0x78($k0)
    sw      $ra, 0x7c($k0)

    mfc0    $a0, $13                    # cause
    mfc0    $a1, $8                     # bad virtual address
    mfc0    $a2, $14                    # exception program counter
    la      $sp, ps2_crash_stack + 0x4000 - 32
    la      $gp, _gp

    # Return from the exception to ps2_crash_show
    la      $k0, ps2_crash_show
    mtc0    $k0, $14
    sync.p
    eret
    nop
.end ps2_crash_handler
