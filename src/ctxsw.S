/* ctxsw.S - Context switch
 *
 *   void ctxsw(uint32_t **save_sp, uint32_t *load_sp);
 *
 * 1. Push the registers that a C function must preserve (EFLAGS, EBP,
 *    EBX, ESI, EDI) on the stack of the OLD process.
 * 2. Store the old stack pointer in *save_sp (old process's PCB).
 * 3. Load the stack pointer of the NEW process.
 * 4. Pop the same registers from the new stack and 'ret'.
 *
 * EAX, ECX and EDX are not saved: the C calling convention says the
 * caller of ctxsw does not expect them to survive a function call.
 * The return address left on the stack by 'call ctxsw' is the place
 * where the old process will continue when it is chosen again.
 *
 * Stack of a switched-out process (low address at the bottom):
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
