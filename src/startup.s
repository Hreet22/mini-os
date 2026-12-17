/* ===================================================================
 *  startup.s - vector table, bootloader (Reset), context switch (PendSV),
 *              SVC / HardFault trampolines.  ARM Thumb-2 assembly.
 * =================================================================== */
    .syntax unified
    .cpu    cortex-m3
    .thumb

/* ---------------- Vector table ---------------- */
    .section .vectors, "a"
    .word   _estack                 @  0 initial MSP
    .word   Reset_Handler           @  1
    .word   Default_Handler         @  2 NMI
    .word   HardFault_Handler       @  3
    .word   Default_Handler         @  4 MemManage
    .word   Default_Handler         @  5 BusFault
    .word   Default_Handler         @  6 UsageFault
    .word   0, 0, 0, 0              @  7-10 reserved
    .word   SVC_Handler             @ 11
    .word   Default_Handler         @ 12 DebugMon
    .word   0                       @ 13 reserved
    .word   PendSV_Handler          @ 14
    .word   SysTick_Handler         @ 15

    .text

/* ---------------- Bootloader ----------------
 * 1. copy .data flash->RAM   2. zero .bss   3. jump to kmain()  */
    .global Reset_Handler
    .thumb_func
Reset_Handler:
    cpsid   i
    ldr     r0, =_sdata
    ldr     r1, =_edata
    ldr     r2, =_sidata
1:  cmp     r0, r1
    bhs     2f
    ldr     r3, [r2], #4
    str     r3, [r0], #4
    b       1b
2:  ldr     r0, =_sbss
    ldr     r1, =_ebss
    movs    r3, #0
3:  cmp     r0, r1
    bhs     4f
    str     r3, [r0], #4
    b       3b
4:  bl      kmain
5:  b       5b

    .thumb_func
Default_Handler:
    b       Default_Handler

/* ---------------- kernel_start ----------------
 * Switches thread mode onto PSP (pointing at a scratch stack), then pends
 * PendSV.  PendSV saves the "boot context" into boot_tcb and restores the
 * first real task - so the very first switch uses the same code path as
 * every other switch.                                                    */
    .global kernel_start
    .thumb_func
kernel_start:
    ldr     r0, =boot_stack_end
    msr     psp, r0
    movs    r0, #2                  @ CONTROL.SPSEL = 1 (thread uses PSP)
    msr     control, r0
    isb
    ldr     r0, =0xE000ED04         @ SCB->ICSR
    ldr     r1, =0x10000000         @ PENDSVSET
    str     r1, [r0]
    cpsie   i
1:  wfi
    b       1b

/* ---------------- PendSV: the context switch ----------------
 * Hardware has already pushed r0-r3,r12,lr,pc,xpsr onto the task's PSP.
 * We push r4-r11, save PSP in tcb->sp (first TCB field), call the C
 * scheduler to choose the next task, pop its r4-r11 and resume it.
 * Every task runs unprivileged (CONTROL.nPRIV=1).                       */
    .global PendSV_Handler
    .thumb_func
PendSV_Handler:
    mrs     r0, psp
    stmdb   r0!, {r4-r11}           @ save software-saved context
    ldr     r1, =current_tcb
    ldr     r2, [r1]
    str     r0, [r2]                @ old_tcb->sp = psp
    push    {r1, lr}                @ keep EXC_RETURN (and 8-byte alignment)
    bl      schedule                @ r0 = next tcb (also updates current_tcb)
    pop     {r1, lr}
    ldr     r0, [r0]                @ r0 = next_tcb->sp
    ldmia   r0!, {r4-r11}           @ restore software-saved context
    msr     psp, r0
    mrs     r3, control             @ drop privilege for thread mode
    orr     r3, r3, #1
    msr     control, r3
    bx      lr                      @ EXC_RETURN -> hardware pops the rest

/* ---------------- SVC: system-call entry ----------------
 * Find the stacked frame (MSP or PSP) and hand it to svc_dispatch(frame). */
    .global SVC_Handler
    .thumb_func
SVC_Handler:
    tst     lr, #4
    ite     eq
    mrseq   r0, msp
    mrsne   r0, psp
    b       svc_dispatch            @ tail call; C returns straight to EXC_RETURN

/* ---------------- HardFault ---------------- */
    .global HardFault_Handler
    .thumb_func
HardFault_Handler:
    tst     lr, #4
    ite     eq
    mrseq   r0, msp
    mrsne   r0, psp
    mov     r1, lr
    b       fault_dispatch

    .section .bss
    .balign 8
boot_stack:     .space 128
    .global boot_stack_end
boot_stack_end:
