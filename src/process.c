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

/* Find a usable slot (pid 0 is reserved for the null process) */
static int find_free_slot(void) {
    for (int pid = 1; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_FREE ||
            (p->state == P_TERMINATED && p->stack_base == NULL)) {
            return pid;
        }
    }
    return ERR;
}

/* Every new process starts here (see the stack built in proc_create) */
static void proc_start(void) {
    struct pcb* p = &proc_table[current_pid];
    p->entry(p->arg);
    proc_exit();                /* returned from its function -> finished */
}

int proc_create(void (*entry)(int), int arg, const char* name,
                int prio, uint32_t stack_size) {
    if (entry == NULL || prio < MIN_PRIO || prio > MAX_PRIO) {
        return ERR;
    }
    if (stack_size < MIN_STACK) {
        stack_size = MIN_STACK;
    }
    stack_size = (stack_size + MEM_ALIGN - 1) & ~(MEM_ALIGN - 1);

    uint32_t mask = irq_disable();

    proc_reap();                /* free slots of finished processes */
    int pid = find_free_slot();
    if (pid == ERR) {
        irq_restore(mask);
        return ERR;             /* process table full */
    }
    void* stack = stack_alloc(stack_size);
    if (stack == NULL) {
        irq_restore(mask);
        return ERR;             /* out of memory */
    }

    struct pcb* p = &proc_table[pid];
    memset(p, 0, sizeof(*p));
    p->pid        = pid;
    p->state      = P_READY;
    p->parent     = current_pid;
    p->base_prio  = prio;
    p->prio       = prio;
    p->stack_base = stack;
    p->stack_size = stack_size;
    p->entry      = entry;
    p->arg        = arg;
    p->start_tick = sched_ticks();
    p->next       = -1;
    strncpy(p->name, name ? name : "proc", NAME_LEN);

    /* Marker at the bottom of the stack to detect stack overflow */
    *(uint32_t*)stack = STACK_MAGIC;

    /*
     * Build the first stack frame so it looks exactly like a process
     * that was switched out by ctxsw. When ctxsw switches to it, it
     * pops these values and "returns" into proc_start().
     *
     *   high  | 0          | fake return address of proc_start
     *         | proc_start | return address used by ctxsw's 'ret'
     *         | 0x202      | EFLAGS (interrupts enabled)
     *         | ebp, ebx, esi, edi = 0
     *   low   <- saved_sp
     */
    uint32_t* sp = (uint32_t*)((uint32_t)stack + stack_size);
    *--sp = 0;
    *--sp = (uint32_t)proc_start;
    *--sp = 0x00000202;
    *--sp = 0;                  /* ebp */
    *--sp = 0;                  /* ebx */
    *--sp = 0;                  /* esi */
    *--sp = 0;                  /* edi */
    p->saved_sp = sp;

    /* Put it in the ready queue. If it is more important than the
       creator, it starts running immediately. */
    sched_wakeup(pid);

    irq_restore(mask);
    return pid;
}

/* Terminate a process and release all its memory */
int proc_kill(int pid) {
    uint32_t mask = irq_disable();

    if (pid == NULL_PID || !proc_exists(pid)) {
        irq_restore(mask);
        return ERR;
    }

    struct pcb* p = &proc_table[pid];

    /* 1. heap memory the process forgot to free */
    uint32_t heap_bytes = 0;
    int blocks = mem_free_owner(pid, &heap_bytes);

    /* 2. take it out of the ready queue (other states use no queue) */
    if (p->state == P_READY) {
        sched_remove(pid);
    }
    p->mbox_count = 0;

    kprintf("[kernel] pid %d (%s) terminated: stack %u B + %d heap block(s) %u B released\n",
            pid, p->name, p->stack_size, blocks, heap_bytes);

    p->state = P_TERMINATED;

    /* 3. tell the parent that its child has finished (the parent can
          wait for this message). Not needed if the parent is the killer. */
    int parent = p->parent;
    if (parent != current_pid) {
        msg_post(parent, pid, pid);
    }

    /* 4. stack. A process cannot free the stack it is running on, so if
          it killed itself the stack is freed by proc_reap() right after
          the switch to the next process. */
    if (pid == current_pid) {
        schedule();             /* never comes back */
    } else {
        stack_free(p->stack_base, p->stack_size);
        p->stack_base = NULL;
        /* the parent may have woken up; let it run if it is more important */
        if (proc_table[parent].state == P_READY &&
            proc_table[parent].prio > proc_table[current_pid].prio) {
            schedule();
        }
    }

    irq_restore(mask);
    return OK;
}

void proc_exit(void) {
    proc_kill(proc_getpid());
}

/* Free stacks of terminated processes (never the running one) */
void proc_reap(void) {
    uint32_t mask = irq_disable();
    for (int pid = 1; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_TERMINATED && p->stack_base && pid != current_pid) {
            stack_free(p->stack_base, p->stack_size);
            p->stack_base = NULL;
        }
    }
    irq_restore(mask);
}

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

/* ------------------------------------------------- utility functions */

int proc_getpid(void) {
    return current_pid;
}

int proc_getprio(int pid) {
    if (!proc_exists(pid)) return ERR;
    return proc_table[pid].base_prio;
}

/* Change priority. Returns the old priority. */
int proc_setprio(int pid, int prio) {
    uint32_t mask = irq_disable();
    if (pid == NULL_PID || !proc_exists(pid) || prio < MIN_PRIO || prio > MAX_PRIO) {
        irq_restore(mask);
        return ERR;
    }
    struct pcb* p = &proc_table[pid];
    int old = p->base_prio;
    p->base_prio = prio;
    p->prio = prio;

    /* priorities changed, make sure the most important process runs */
    schedule();

    irq_restore(mask);
    return old;
}

int proc_getstate(int pid) {
    if (!pid_in_range(pid)) return ERR;
    return proc_table[pid].state;
}

const char* proc_getname(int pid) {
    if (!pid_in_range(pid) || proc_table[pid].state == P_FREE) return "?";
    return proc_table[pid].name;
}

const char* proc_state_name(int state) {
    switch (state) {
    case P_FREE:       return "FREE";
    case P_CURRENT:    return "CURRENT";
    case P_READY:      return "READY";
    case P_SUSPENDED:  return "SUSPENDED";
    case P_SLEEPING:   return "SLEEPING";
    case P_WAITING:    return "WAITING";
    case P_TERMINATED: return "TERMINATED";
    default:           return "UNKNOWN";
    }
}

/* Number of live processes (including the null process) */
int proc_count(void) {
    int n = 0;
    for (int pid = 0; pid < NPROC; pid++) {
        if (proc_exists(pid)) n++;
    }
    return n;
}

void proc_print_table(void) {
    kprintf("PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT\n");
    for (int pid = 0; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_FREE) continue;
        kprintf("%3d  %-13s %-11s %4d  %4d  %6u  %7u  %4d  %6d\n",
                pid, p->name, proc_state_name(p->state), p->prio, p->base_prio,
                p->stack_size, p->cpu_ticks, p->mbox_count, p->parent);
    }
}

/* ------------------------------------------------- utility functions */

int proc_getpid(void) {
    return current_pid;
}

int proc_getprio(int pid) {
    if (!proc_exists(pid)) return ERR;
    return proc_table[pid].base_prio;
}

/* Change priority. Returns the old priority. */
int proc_setprio(int pid, int prio) {
    uint32_t mask = irq_disable();
    if (pid == NULL_PID || !proc_exists(pid) || prio < MIN_PRIO || prio > MAX_PRIO) {
        irq_restore(mask);
        return ERR;
    }
    struct pcb* p = &proc_table[pid];
    int old = p->base_prio;
    p->base_prio = prio;
    p->prio = prio;

    /* priorities changed, make sure the most important process runs */
    schedule();

    irq_restore(mask);
    return old;
}

int proc_getstate(int pid) {
    if (!pid_in_range(pid)) return ERR;
    return proc_table[pid].state;
}

const char* proc_getname(int pid) {
    if (!pid_in_range(pid) || proc_table[pid].state == P_FREE) return "?";
    return proc_table[pid].name;
}

const char* proc_state_name(int state) {
    switch (state) {
    case P_FREE:       return "FREE";
    case P_CURRENT:    return "CURRENT";
    case P_READY:      return "READY";
    case P_SUSPENDED:  return "SUSPENDED";
    case P_SLEEPING:   return "SLEEPING";
    case P_WAITING:    return "WAITING";
    case P_TERMINATED: return "TERMINATED";
    default:           return "UNKNOWN";
    }
}

/* Number of live processes (including the null process) */
int proc_count(void) {
    int n = 0;
    for (int pid = 0; pid < NPROC; pid++) {
        if (proc_exists(pid)) n++;
    }
    return n;
}

void proc_print_table(void) {
    kprintf("PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT\n");
    for (int pid = 0; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_FREE) continue;
        kprintf("%3d  %-13s %-11s %4d  %4d  %6u  %7u  %4d  %6d\n",
                pid, p->name, proc_state_name(p->state), p->prio, p->base_prio,
                p->stack_size, p->cpu_ticks, p->mbox_count, p->parent);
    }
}