/* Test trampoline only. Check the AAPCS64 nonvolatile bank on every
   differential entry, including guards, and preserve the caller's state. */
#ifdef __aarch64__
.text
.p2align 2
.global checked_entry
.type checked_entry, %function
checked_entry:
    sub sp, sp, #176
    stp x29, x30, [sp, #80]
    mov x29, sp
    mov x9, sp
    tst x9, #15
    b.ne .Lbad
    stp x9, x9, [sp, #160]
    .irp n,19,20,21,22,23,24,25,26,27,28
        str x\n, [sp, #((\n-19)*8)]
        mov x\n, #\n
    .endr
    .irp n,8,9,10,11,12,13,14,15
        str d\n, [sp, #(96+(\n-8)*8)]
        mov x9, #\n
        fmov d\n, x9
    .endr
    blr x1
    cmp sp, x29
    b.ne .Lbad
    ldp x9, x10, [sp, #160]
    cmp x9, x29
    b.ne .Lbad
    cmp x10, x29
    b.ne .Lbad
    .irp n,8,9,10,11,12,13,14,15
        fmov x9, d\n
        cmp x9, #\n
        b.ne .Lbad
        ldr d\n, [sp, #(96+(\n-8)*8)]
    .endr
    .irp n,19,20,21,22,23,24,25,26,27,28
        cmp x\n, #\n
        b.ne .Lbad
        ldr x\n, [sp, #((\n-19)*8)]
    .endr
    ldp x29, x30, [sp, #80]
    add sp, sp, #176
    ret
.Lbad:
    brk #1
.size checked_entry,.-checked_entry
#elif defined(__arm__)
.text
.arm
.p2align 2
.global checked_entry
.type checked_entry, %function
checked_entry:
    push {r4-r11,r12,lr}
    mov r11, sp
    tst r11, #7
    bne .Lbad
    .irp n,4,5,6,7,8,9,10
        mov r\n, #\n
    .endr
    blx r1
    cmp sp, r11
    bne .Lbad
    .irp n,4,5,6,7,8,9,10
        cmp r\n, #\n
        bne .Lbad
    .endr
    pop {r4-r11,r12,pc}
.Lbad:
    udf #1
.size checked_entry,.-checked_entry
#endif
.section .note.GNU-stack,"",%progbits
