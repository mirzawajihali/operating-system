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

/* CURRENT -> SLEEPING for 'ms' milliseconds */
int proc_sleep(uint32_t ms) {
    if (current_pid == NULL_PID) {
        return ERR;             /* the null process must never block */
    }
    if (ms == 0) {
        proc_yield();
        return OK;
    }

    uint32_t mask = irq_disable();
    struct pcb* p = &proc_table[current_pid];
    p->wake_tick = sched_ticks() + ms * TIMER_HZ / 1000;
    p->state = P_SLEEPING;
    schedule();
    irq_restore(mask);
    return OK;
}

/* Give the CPU to another process of the same (or higher) priority */
void proc_yield(void) {
    uint32_t mask = irq_disable();
    schedule();
    irq_restore(mask);
}

/* Called by the timer every tick. Wakes processes whose time is up.
   Returns TRUE if a woken process is more important than the current one. */
bool proc_wakeup_sleepers(uint32_t now) {
    bool preempt = FALSE;
    for (int pid = 1; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_SLEEPING && (int32_t)(now - p->wake_tick) >= 0) {
            sched_ready(pid);
            if (p->prio > proc_table[current_pid].prio) {
                preempt = TRUE;
            }
        }
    }
    return preempt;
}
