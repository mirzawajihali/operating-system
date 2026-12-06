/* kernel.c - Kernel entry point and the null process */
#include "types.h"
#include "serial.h"
#include "kprintf.h"
#include "interrupt.h"
#include "memory.h"
#include "process.h"
#include "scheduler.h"
#include "shell.h"
#include "io.h"

void kmain(void) {
    /* Initialize hardware */
    serial_init();

    kprintf("\n");
    kprintf("========================================\n");
    kprintf("    kacchiOS - Minimal Baremetal OS\n");
    kprintf("========================================\n");

    gdt_init();                 /* segments                         */
    idt_init();                 /* exceptions + timer interrupt      */
    mem_init();                 /* memory manager                    */
    proc_init();                /* process table, we become pid 0    */
    sched_init();               /* ready queue, quantum, aging       */
    timer_init(TIMER_HZ);       /* 1 tick = 1 ms                     */

    kprintf("[sched] priority + round-robin, quantum %u ms, aging %s\n",
            sched_get_quantum(), sched_get_aging() ? "ON" : "OFF");

    /* The shell is a normal process. It has a higher priority than the
       null process, so it starts running right away. */
    if (proc_create(shell_main, 0, "shell", SHELL_PRIO, 16384) == ERR) {
        kprintf("could not start the shell\n");
    }

    /* Null process: runs only when no other process is ready.
       It must never sleep or block, so it just halts until the
       next interrupt. */
    irq_enable();
    for (;;) {
        cpu_halt();
    }
}
