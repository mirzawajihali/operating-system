/* process.c - Process manager
 *
 * Owns the process table and every function that creates, stops or
 * removes a process. The rule used everywhere (same idea as in class):
 * to move the CURRENT process into another state, set its new state
 * first and then call schedule(). schedule() only puts the old process
 * back in the ready queue if its state is still P_CURRENT.
 */
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "ipc.h"
#include "kprintf.h"
#include "string.h"
#include "io.h"

struct pcb proc_table[NPROC];

static bool pid_in_range(int pid) {
    return pid >= 0 && pid < NPROC;
}

/* A process "exists" if it has a slot that is neither free nor finished */
bool proc_exists(int pid) {
    return pid_in_range(pid) &&
           proc_table[pid].state != P_FREE &&
           proc_table[pid].state != P_TERMINATED;
}

void proc_init(void) {
    memset(proc_table, 0, sizeof(proc_table));
    for (int i = 0; i < NPROC; i++) {
        proc_table[i].pid   = i;
        proc_table[i].state = P_FREE;
        proc_table[i].next  = -1;
    }

    /* The code that is running right now (kmain) becomes the null
       process. It uses the boot stack from boot.S, priority 0, and it
       must always be able to run, so it never sleeps or blocks. */
    struct pcb* p = &proc_table[NULL_PID];
    p->state      = P_CURRENT;
    p->base_prio  = 0;
    p->prio       = 0;
    p->parent     = NULL_PID;
    strncpy(p->name, "null", NAME_LEN);
    current_pid = NULL_PID;
}