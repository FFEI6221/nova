@ g80_stage1.S -- port13 G80 stage 1 (a:\GX80LDR.BIN).
@
@ The flashed loader v6 copies a:\GX80LDR.BIN to 0x800000 and calls 0x800009 (r0 = its status block 0x3f100). On GX80
@ 0x800000.. is free; on G80 the firmware's program data runs to 0x8215f6, so NOVA cannot live there. This stub is the
@ only thing at 0x800000: it reads a:\NOVAG80.BIN (NOVA linked at 0x822000, the first free address) to 0x822000 with
@ the loader's own file calls, checks the GXLD magic, makes it executable with the loader's own cache calls, and
@ tail-jumps into NOVA's entry (0x822009) with the loader's r0 and return address. NOVA's entry first puts back the
@ firmware bytes this stub overwrote (g80_s1orig.c, generated from the G80 image by tools/port13/mk_s1orig.py).
@ If NOVAG80.BIN is missing or bad, the stub returns -2/-3 to the loader and those bytes stay overwritten until the next
@ power-on (a firmware data table; no crash seen): keep the two files together.
    .syntax unified
    .thumb
    .section .text.s1, "ax"
    .global s1_hdr
s1_hdr:
    .word 0x444c5847                @ 'GXLD' (the loader checks it)
    .word s1_end - s1_hdr           @ size, informative
    .thumb_func
s1_entry:                           @ 0x800008 (called at 0x800009)
    push {r4, r5, r6, lr}
    sub sp, #0x20                   @ fs_file (0x20 bytes)
    mov r4, r0                      @ the loader's status block, passed on to NOVA
    mov r0, sp
    adr r1, s1_path
    movs r2, #2                     @ read
    movs r3, #0
    ldr r6, =0x19f971               @ fs_open (G80)
    blx r6
    cbnz r0, s1_noopen
    mov r0, sp
    ldr r1, =0x822000
    ldr r2, =0xfd000                @ at most up to 0x91f000
    ldr r6, =0x19fa7d               @ fs_read
    blx r6
    mov r5, r0
    mov r0, sp
    ldr r6, =0x19fa6f               @ fs_close
    blx r6
    cmp r5, #12
    blt s1_bad
    ldr r6, =0x822000
    ldr r0, [r6]
    ldr r1, =0x444c5847
    cmp r0, r1
    bne s1_bad
    mov r0, r6
    mov r1, r5
    ldr r3, =0x45300c               @ ARM: D-cache clean over (r0, r1)   (as the loader)
    blx r3
    ldr r3, =0x453120               @ ARM: I-cache invalidate             (as the loader)
    blx r3
    add sp, #0x20
    mov r0, r4
    ldr r3, =0x822009               @ NOVA's entry (Thumb)
    pop {r4, r5, r6, lr}            @ lr = the loader's return address: NOVA returns straight to it
    bx r3
s1_noopen:
    movs r0, #2
    b s1_fail
s1_bad:
    movs r0, #3
s1_fail:
    rsbs r0, r0, #0
    add sp, #0x20
    pop {r4, r5, r6, pc}
    .align 2
s1_path:
    .asciz "a:\\NOVAG80.BIN"
    .align 2
    .ltorg
s1_end:
