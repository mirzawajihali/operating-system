/* scheduler.c - Preemptive priority scheduler with round-robin and aging
 *
 * The ready queue is a FIFO linked list (through pcb.next). A process is
 * added at the tail. To pick the next process we scan the queue and take
 * the FIRST process with the highest priority, so among equal priorities
 * the one that waited longest goes first -> round-robin.
 *
 * The running process is NOT kept in the ready queue; its pid is in
 * current_pid.
 */
#include "scheduler.h"
#include "process.h"
#include "kprintf.h"
#include "io.h"

int current_pid = NULL_PID;

static int      rq_head = -1;           /* first pid in the ready queue */
static int      rq_tail = -1;           /* last pid in the ready queue  */

static uint32_t quantum    = DEFAULT_QUANTUM;   /* time slice (ms)       */
static uint32_t slice_left = DEFAULT_QUANTUM;   /* ms left for current   */
static bool     aging_on   = TRUE;
static volatile uint32_t ticks = 0;             /* ms since boot         */
static uint32_t switches   = 0;                 /* context switch count  */

void sched_init(void) {
    rq_head = rq_tail = -1;
    quantum = slice_left = DEFAULT_QUANTUM;
    aging_on = TRUE;
    ticks = 0;
    switches = 0;
}

/* ---------------------------------------------------------- ready queue */

/* add at the tail (normal case) */
static void rq_add(int pid) {
    proc_table[pid].next = -1;
    if (rq_tail < 0) {
        rq_head = rq_tail = pid;
    } else {
        proc_table[rq_tail].next = pid;
        rq_tail = pid;
    }
}

/* add at the head (a process that was preempted before its slice ended
   keeps its turn among processes of the same priority) */
static void rq_add_front(int pid) {
    proc_table[pid].next = rq_head;
    rq_head = pid;
    if (rq_tail < 0) rq_tail = pid;
}

void sched_remove(int pid) {
    int prev = -1, cur = rq_head;
    while (cur >= 0 && cur != pid) {
        prev = cur;
        cur = proc_table[cur].next;
    }
    if (cur < 0) return;                    /* not in the queue */

    if (prev < 0) rq_head = proc_table[cur].next;
    else          proc_table[prev].next = proc_table[cur].next;
    if (rq_tail == cur) rq_tail = prev;
    proc_table[cur].next = -1;
}

/* pid of the first process with the highest priority, or -1 if empty */
static int rq_best(void) {
    int best = -1;
    for (int pid = rq_head; pid >= 0; pid = proc_table[pid].next) {
        if (best < 0 || proc_table[pid].prio > proc_table[best].prio) {
            best = pid;                      /* '>' keeps the earliest one */
        }
    }
    return best;
}

void sched_ready(int pid) {
    proc_table[pid].state = P_READY;
    rq_add(pid);
}

/* Make 'pid' ready and switch to it now if it beats the current process */
void sched_wakeup(int pid) {
    sched_ready(pid);
    if (proc_table[pid].prio > proc_table[current_pid].prio) {
        schedule();
    }
}
