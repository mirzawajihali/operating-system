#include "process.h"
#include "scheduler.h"
#include "io.h"

/* ------------------------------------------------- state transitions */

/* READY or CURRENT -> SUSPENDED */
int proc_suspend(int pid) {
    uint32_t mask = irq_disable();

    if (pid == NULL_PID || !proc_exists(pid)) {
        irq_restore(mask);
        return ERR;
    }
    struct pcb* p = &proc_table[pid];

    if (p->state == P_READY) {
        sched_remove(pid);
        p->state = P_SUSPENDED;
    } else if (p->state == P_CURRENT) {
        p->state = P_SUSPENDED;
        schedule();             /* we continue here after proc_resume */
    } else {
        irq_restore(mask);
        return ERR;             /* sleeping/waiting processes can't be suspended */
    }

    irq_restore(mask);
    return OK;
}

/* SUSPENDED -> READY */
int proc_resume(int pid) {
    uint32_t mask = irq_disable();

    if (!proc_exists(pid) || proc_table[pid].state != P_SUSPENDED) {
        irq_restore(mask);
        return ERR;
    }
    sched_wakeup(pid);

    irq_restore(mask);
    return OK;
}
