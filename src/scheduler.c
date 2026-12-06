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

/* -------------------------------------------------------------- schedule */

/*
 * Pick the process that should run and switch to it.
 * Interrupts must be disabled by the caller.
 *
 * If the current process is still P_CURRENT it wants to keep running:
 *   - it keeps the CPU if no ready process has a higher priority, unless
 *     a process with the SAME priority is waiting and the current one
 *     has used its slice or yields (round-robin, goes to the tail).
 *   - if a HIGHER priority process takes the CPU before the slice is
 *     over, the current one goes to the HEAD of the queue and keeps the
 *     rest of its slice for later.
 * Otherwise (it set itself to SLEEPING/WAITING/SUSPENDED/TERMINATED)
 * it is simply not put back in the ready queue.
 */
void schedule(void) {
    struct pcb* old = &proc_table[current_pid];

    proc_reap();                            /* free stacks of dead processes */

    if (old->state == P_CURRENT) {
        int best = rq_best();
        if (best < 0 || proc_table[best].prio < old->prio) {
            if (slice_left == 0) slice_left = quantum;   /* keep running */
            return;
        }
        old->state = P_READY;
        if (slice_left > 0 && proc_table[best].prio > old->prio) {
            old->slice_left = slice_left;   /* preempted early */
            rq_add_front(current_pid);
        } else {
            old->slice_left = 0;            /* slice used up / yielded */
            rq_add(current_pid);
        }
    }

    int next = rq_best();                   /* never -1: null process is always ready */
    sched_remove(next);

    struct pcb* new = &proc_table[next];
    new->state = P_CURRENT;
    new->prio  = new->base_prio;            /* aging bonus is used up */
    slice_left = new->slice_left ? new->slice_left : quantum;
    new->slice_left = 0;

    if (next == current_pid) {
        return;                             /* same process chosen again */
    }

    /* simple stack overflow check before leaving the old process */
    if (old->stack_base && old->state != P_TERMINATED &&
        *(uint32_t*)old->stack_base != STACK_MAGIC) {
        kprintf("[sched] WARNING: stack overflow in pid %d (%s)\n", old->pid, old->name);
    }

    switches++;
    current_pid = next;
    ctxsw(&old->saved_sp, new->saved_sp);   /* old process continues here later */
}

/* Aging: every waiting process gets a little more important */
static void age_ready_queue(void) {
    for (int pid = rq_head; pid >= 0; pid = proc_table[pid].next) {
        struct pcb* p = &proc_table[pid];
        if (pid != NULL_PID && p->prio < MAX_PRIO) {
            p->prio += AGING_STEP;
        }
    }
}

/* Called from the timer interrupt every 1 ms (interrupts are off) */
void sched_tick(void) {
    ticks++;
    proc_table[current_pid].cpu_ticks++;

    bool preempt = proc_wakeup_sleepers(ticks);

    if (aging_on && ticks % AGING_INTERVAL == 0) {
        age_ready_queue();
    }

    if (slice_left > 0) slice_left--;
    if (slice_left == 0 || preempt) {
        schedule();                         /* time slice over */
    }
}

/* -------------------------------------------------------------- settings */

void sched_set_quantum(uint32_t ms) {
    if (ms < 1) ms = 1;
    if (ms > MAX_QUANTUM) ms = MAX_QUANTUM;
    uint32_t mask = irq_disable();
    quantum = ms;
    slice_left = ms;
    irq_restore(mask);
}

uint32_t sched_get_quantum(void) { return quantum; }
void     sched_set_aging(bool on) { aging_on = on; }
bool     sched_get_aging(void)    { return aging_on; }
uint32_t sched_ticks(void)        { return ticks; }
uint32_t sched_switches(void)     { return switches; }

void sched_print_queue(void) {
    uint32_t mask = irq_disable();
    kprintf("Running : pid %d (%s)\n", current_pid, proc_table[current_pid].name);
    kprintf("Ready   :");
    if (rq_head < 0) kprintf(" (empty)");
    for (int pid = rq_head; pid >= 0; pid = proc_table[pid].next) {
        kprintf(" %d(p%d)", pid, proc_table[pid].prio);
    }
    kprintf("\nPolicy  : priority + round-robin, quantum %u ms, aging %s\n",
            quantum, aging_on ? "ON" : "OFF");
    kprintf("Uptime  : %u ms, context switches: %u\n", ticks, switches);
    irq_restore(mask);
}
