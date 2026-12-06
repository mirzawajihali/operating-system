/* ctxsw.S - Context switch: void ctxsw(uint32_t **save_sp, uint32_t *load_sp)
 *
 * Saves EFLAGS, EBP, EBX, ESI, EDI on the old stack, swaps stack pointers,
 * restores the same registers from the new stack and returns into it.
 *
 * Stack of a switched-out process:
 *
 *      | load_sp       |  +28
 *      | save_sp       |  +24
 *      | return addr   |  +20
 *      | EFLAGS        |  +16
 *      | EBP           |  +12
 *      | EBX           |  +8
 *      | ESI           |  +4
 *      | EDI           |  <- saved stack pointer
 */
.text
.global ctxsw

ctxsw:
    pushfl                      /* save flags (includes interrupt flag) */
    pushl   %ebp
    pushl   %ebx
    pushl   %esi
    pushl   %edi

    movl    24(%esp), %eax      /* eax = save_sp                        */
    movl    %esp, (%eax)        /* *save_sp = esp   (old process saved) */
    movl    28(%esp), %esp      /* esp = load_sp    (switch stacks!)    */

    popl    %edi                /* restore the new process's registers  */
    popl    %esi
    popl    %ebx
    popl    %ebp
    popfl
    ret                         /* continue where the new process stopped */
