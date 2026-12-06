/* isr.S - Low level interrupt entry points */

.text

/* IRQ0: timer. Save all registers, run the C handler, restore, return.
   The C handler may call schedule(), which can switch to another
   process; this process then finishes the 'popal; iret' later, when it
   is chosen again. */
.global timer_isr
timer_isr:
    pushal
    cld
    call    timer_handler
    popal
    iret
    
/* Any other (masked or spurious) hardware interrupt: ignore it */
.global ignore_isr
ignore_isr:
    iret

/* CPU exceptions 0..31: push the vector number and call the C handler.
   The handler never returns. */
.macro EXCEPTION num
exc_\num:
    cli
    pushl   $\num
    jmp     exc_common
.endm

EXCEPTION 0
EXCEPTION 1
EXCEPTION 2
EXCEPTION 3
EXCEPTION 4
EXCEPTION 5
EXCEPTION 6
EXCEPTION 7
EXCEPTION 8
EXCEPTION 9
EXCEPTION 10
EXCEPTION 11
EXCEPTION 12
EXCEPTION 13
EXCEPTION 14
EXCEPTION 15
EXCEPTION 16
EXCEPTION 17
EXCEPTION 18
EXCEPTION 19
EXCEPTION 20
EXCEPTION 21
EXCEPTION 22
EXCEPTION 23
EXCEPTION 24
EXCEPTION 25
EXCEPTION 26
EXCEPTION 27
EXCEPTION 28
EXCEPTION 29
EXCEPTION 30
EXCEPTION 31

exc_common:
    call    exception_handler   /* argument = vector number on the stack */
1:  cli
    hlt
    jmp     1b

/* Table of the 32 exception entry points, used by idt_init() */
.section .rodata
.global exception_stubs
exception_stubs:
    .long exc_0,  exc_1,  exc_2,  exc_3,  exc_4,  exc_5,  exc_6,  exc_7
    .long exc_8,  exc_9,  exc_10, exc_11, exc_12, exc_13, exc_14, exc_15
    .long exc_16, exc_17, exc_18, exc_19, exc_20, exc_21, exc_22, exc_23
    .long exc_24, exc_25, exc_26, exc_27, exc_28, exc_29, exc_30, exc_31
