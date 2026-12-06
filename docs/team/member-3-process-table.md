# Member 3: Process Manager (Process Table and Life Cycle)

kacchiOS · CSE 3202 Operating Systems Sessional · RUET · [Team plan](README.md)

| | |
|---|---|
| **Name / Roll** | ______________________ / __________ |
| **Part** | Process manager core: the process table (PCB), the null process, process creation, process termination, utility functions |
| **My branch** | `feature/process-table` (created from `develop`, merged back into `develop`) |
| **Also commits to** | `chore/interfaces` (`process.h`) |
| **Files** | `src/process.h`, `src/process.c` (table, create, kill, exit, utilities), `src/tests.c` (`bg` background process) |
| **I use from others** | `stack_alloc`, `stack_free`, `mem_free_owner`, `proc_reap` (Member 2), `sched_wakeup`, `sched_remove`, `schedule`, `sched_ticks`, `current_pid` (Member 5), `msg_post` (Member 4), `irq_disable`, `kprintf`, `memset`, `strncpy` (Member 6) |
| **Others use from me** | Everyone uses `proc_table`. The scheduler, IPC, memory manager, shell and demos call my functions |
| **Demo** | `bg`, `ps`, `prio <pid> <p>`, `kill <pid>`, every `test` |

---

## 1. The job

An OS must know every program that is running: its state, its priority, where its stack is, where it stopped. That information is the **process table**; one entry is a **PCB** (Process Control Block). My part is:

- the PCB design and the process table,
- turning the starting code into the **null process** (pid 0),
- **creating** a process (`proc_create`),
- **terminating** a process (`proc_kill`, `proc_exit`),
- **utility functions** (`getpid`, `getprio`, `setprio`, `getstate`, `getname`, the `ps` table).

Member 4 adds the extra states (suspend, sleep, wait) and IPC on top of my table.

## 2. Starting point

In the starter repo (tag `v0.0-starter`) there were **no processes**. `kmain` printed a banner and then looped forever, reading characters and echoing them back. The starter called this loop "the null process", but there was no table, no PCB and no second process. Everything in this guide is new.

## 3. Design

### 3.1 The process table

`struct pcb proc_table[16]`. The **pid is the index** in the table, so finding a process is one array access.

| Field | Meaning | Used by |
|---|---|---|
| `pid`, `name`, `parent` | Identity, for `ps` and for the exit notice | all |
| `state` | One of the 7 states (FREE, CURRENT, READY, SUSPENDED, SLEEPING, WAITING, TERMINATED) | all |
| `base_prio`, `prio` | Priority set by the user, and effective priority (base + aging) | Member 5 |
| `saved_sp` | Stack pointer saved by `ctxsw` when the process is switched out | Member 5, 6 |
| `stack_base`, `stack_size` | The process's stack block | Member 2 |
| `entry`, `arg` | The function the process runs and its argument | me |
| `slice_left` | Unused part of the time slice if it was preempted early | Member 5 |
| `wake_tick` | When to wake up from SLEEPING | Member 4 |
| `cpu_ticks`, `start_tick` | Statistics: CPU time used, creation time | `ps`, demos |
| `next` | Link to the next pid in the ready queue | Member 5 |
| `mbox[8]`, `mbox_head`, `mbox_count` | IPC mailbox | Member 4 |

I designed the PCB together with Members 4 and 5 in Phase 2, so every field they needed was in the header from the start.

### 3.2 The null process

pid 0 is special. It is the code that booted the machine (`kmain`), it runs at priority 0, it never sleeps or blocks, and it can never be killed. Because of that, the ready queue is never empty: if nothing else can run, the null process runs and halts the CPU until the next interrupt.

### 3.3 The life of a process

```
proc_create ---> READY <---> CURRENT ---> TERMINATED ---> (stack freed) ---> slot reused
                 (Member 5 switches)    (proc_kill/exit)   (Member 2)
```

`FREE` marks an unused slot. A `TERMINATED` process stays visible in `ps` until its slot is needed again.

---

## 4. From start to final: how the work was done

### Step 0: The interface

**Branch:** `chore/interfaces` · **Commit:** `feat(process): process table and PCB in process.h`

**File:** [`src/process.h`](../../src/process.h)

```c
/* process.h - Process manager interface */
#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

#define NPROC        16             /* size of the process table          */
#define NAME_LEN     16             /* max process name length            */
#define NULL_PID     0              /* the null (idle) process            */
#define MIN_PRIO     1              /* lowest priority for user processes */
#define MAX_PRIO     100            /* highest priority                   */
#define MBOX_SIZE    8              /* messages a mailbox can hold        */
#define STACK_MAGIC  0xC0FFEE11     /* written at the bottom of a stack   */

/* Process states */
enum proc_state {
    P_FREE = 0,      /* table slot is unused                         */
    P_CURRENT,       /* running on the CPU right now                 */
    P_READY,         /* waiting in the ready queue for the CPU       */
    P_SUSPENDED,     /* stopped by proc_suspend(), needs proc_resume */
    P_SLEEPING,      /* waiting for a timer (proc_sleep)             */
    P_WAITING,       /* blocked in msg_recv() until a message comes  */
    P_TERMINATED     /* finished; slot can be reused                 */
};

struct message {
    int from;                       /* pid of the sender */
    int value;                      /* the data          */
};

/* Process Control Block - one entry of the process table */
struct pcb {
    int        pid;
    int        state;               /* one of enum proc_state             */
    char       name[NAME_LEN];
    int        parent;              /* pid of the creator                 */

    int        base_prio;           /* priority chosen by the user        */
    int        prio;                /* effective priority (base + aging)  */

    uint32_t*  saved_sp;            /* stack pointer saved by ctxsw       */
    void*      stack_base;          /* lowest address of the stack        */
    uint32_t   stack_size;

    void     (*entry)(int);         /* function the process runs          */
    int        arg;                 /* argument given to that function    */

    uint32_t   slice_left;          /* unused time slice if preempted early */
    uint32_t   wake_tick;           /* SLEEPING: tick at which to wake up */
    uint32_t   cpu_ticks;           /* how long it has used the CPU (ms)  */
    uint32_t   start_tick;          /* when it was created                */
    int        next;                /* next pid in the ready queue        */

    struct message mbox[MBOX_SIZE]; /* IPC mailbox (circular buffer)      */
    int        mbox_head;
    int        mbox_count;
};

extern struct pcb proc_table[NPROC];

/* Life cycle */
void proc_init(void);
int  proc_create(void (*entry)(int), int arg, const char* name,
                 int prio, uint32_t stack_size);
int  proc_kill(int pid);
void proc_exit(void);
void proc_reap(void);

/* State transitions */
int  proc_suspend(int pid);
int  proc_resume(int pid);
int  proc_sleep(uint32_t ms);
void proc_yield(void);
bool proc_wakeup_sleepers(uint32_t now);

/* Utility functions */
int         proc_getpid(void);
int         proc_getprio(int pid);
int         proc_setprio(int pid, int prio);
int         proc_getstate(int pid);
const char* proc_getname(int pid);
const char* proc_state_name(int state);
bool        proc_exists(int pid);
int         proc_count(void);
void        proc_print_table(void);

#endif
```

- `NPROC` = 16 slots, priority range 1 to 100 (0 is only for the null process).
- `STACK_MAGIC` is written at the bottom of every stack (overflow detection).
- The states `SUSPENDED`, `SLEEPING`, `WAITING`, the `struct message` and the mailbox fields were agreed with Member 4, and lines 69–74 (state transitions) are their functions. `slice_left` and `next` were agreed with Member 5.

### Step 1: The process table and the null process

**Branch:** `feature/process-table` · **Commit:** `feat(process): process table and null process (proc_init)`

**File:** [`src/process.c`, lines 1–48](../../src/process.c#L1-L48)

```c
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
```

- The comment at the top states the rule used everywhere: **to move the running process into another state, set the new state first, then call `schedule()`**. The scheduler only puts the old process back in the ready queue if its state is still `CURRENT`.
- `proc_exists(pid)` is true only for live processes (not FREE, not TERMINATED). Every function that takes a pid checks it first.
- `proc_init()` clears the table, then turns the running code into pid 0: state `CURRENT`, priority 0, name `null`. It keeps using the 16 KB boot stack from `boot.S`, so its `stack_base` is `NULL` and nobody ever tries to free it.

### Step 2: Creating a process

**Commit:** `feat(process): proc_create with initial stack frame`

**File:** [`src/process.c`, lines 50–138](../../src/process.c#L50-L138)

```c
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
```

**`find_free_slot()`** starts at pid 1 (pid 0 is reserved). A slot can be reused if it is `FREE`, or `TERMINATED` with its stack already freed (`stack_base == NULL`).

**`proc_start()`** is where every new process begins. It calls the process function with its argument. If that function returns, `proc_start` calls `proc_exit()`. So a process ends cleanly when its function finishes; it never "returns into nothing".

**`proc_create()`** step by step:

1. Check the arguments: a function must be given, priority must be 1 to 100. Round the stack size to 8 bytes, at least 1 KB.
2. Turn interrupts off for the rest of the function: the table and the ready queue are shared.
3. `proc_reap()` (Member 2) frees stacks of finished processes so their slots can be reused.
4. Find a free slot, and get a stack with `stack_alloc()` (Member 2). Fail cleanly if either is missing.
5. Fill in the PCB (`memset` first, so the counters and mailbox start at 0).
6. Write `STACK_MAGIC` at the lowest word of the stack.
7. **Build the first stack frame.** This is the key idea. A new process has never run, so there is nothing for `ctxsw` (Member 6) to restore. I make its stack look **exactly as if it had been switched out by `ctxsw`**:

```
stack_base + stack_size
  | 0             |  fake return address for proc_start (never used)
  | proc_start    |  ctxsw ends with 'ret', which jumps here
  | 0x202         |  EFLAGS: bit 9 = interrupts ON, bit 1 is always 1
  | 0  (ebp)      |
  | 0  (ebx)      |  ctxsw pops these four registers
  | 0  (esi)      |
  | 0  (edi)      |  <- saved_sp
```

   When the scheduler first picks this process, `ctxsw` loads `saved_sp`, pops `edi, esi, ebx, ebp`, pops `0x202` into EFLAGS (so interrupts are on), and `ret` jumps to `proc_start`.

8. `sched_wakeup(pid)` (Member 5) puts it in the ready queue. If it has a higher priority than the process that created it, it starts running immediately.

### Step 3: Terminating a process

**Commit:** `feat(process): proc_kill and proc_exit`

**File:** [`src/process.c`, lines 140–194](../../src/process.c#L140-L194)

```c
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
```

`proc_kill(pid)` step by step:

1. Refuse pid 0 (the null process must always exist) and processes that do not exist.
2. Free the heap blocks the process still owns: `mem_free_owner` (Member 2).
3. If it is waiting in the ready queue, take it out (`sched_remove`, Member 5). Other states are not in any queue.
4. Throw away unread messages, print what was released, set the state to `TERMINATED`.
5. Tell the parent its child finished (`msg_post`, Member 4 added this). Not needed when the parent is the one doing the kill, because it already knows.
6. **The stack:**
   - Killing **another** process: free its stack now and mark the slot clean (`stack_base = NULL`). Then, if the parent woke up because of the exit message and is more important than us, let it run.
   - Killing **itself**: it is still running on that stack, so it cannot free it. It calls `schedule()`. Since its state is `TERMINATED`, the scheduler does not put it back in the queue, so `schedule()` never returns here. Member 2's `proc_reap` frees the stack after the switch.

`proc_exit()` is just `proc_kill(proc_getpid())`. It is called automatically by `proc_start` when a process function returns, and by Member 6's exception handler when a process crashes.

### Step 4: Utility functions and the `ps` table

**Commit:** `feat(process): utility functions and ps table`

**File:** [`src/process.c`, lines 292–363](../../src/process.c#L292-L363)

```c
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
```

| Function | Returns / does |
|---|---|
| `proc_getpid()` | pid of the running process (`current_pid`, kept by the scheduler) |
| `proc_getprio(pid)` | the base priority (what the user set) |
| `proc_setprio(pid, prio)` | sets base and effective priority, returns the old one, then calls `schedule()` so the most important process runs right away |
| `proc_getstate(pid)` | the state number |
| `proc_getname(pid)` | the name, or `?` for a free slot |
| `proc_state_name(state)` | the state as text, for `ps` |
| `proc_count()` | number of live processes |
| `proc_print_table()` | the `ps` command: pid, name, state, effective and base priority, stack size, CPU time, unread messages, parent |

`proc_setprio` calls `schedule()` because changing a priority can change who should run. Example: if the shell lowers its own priority below a ready process, it must give up the CPU now.

### Step 5: The `bg` command for demos

**Commit:** `test(process): bg starts a CPU-bound background process`

After `feature/shell` (Member 6) was merged, I added a background process for the shell's `bg` command. It is used to show creation, `ps`, `prio`, `kill`, and Member 4's `suspend`/`resume`.

**File:** [`src/tests.c`, line 176](../../src/tests.c#L176)

```c
static void spinner_proc(int arg)  { (void)arg; for (;;) cpu_work(10); }
```

**File:** [`src/tests.c`, lines 188–190](../../src/tests.c#L188-L190)

```c
int start_background(int prio) {
    return proc_create(spinner_proc, 0, "busy", prio, DEFAULT_STACK);
}
```

`spinner_proc` never ends and never sleeps, it only uses CPU. `cpu_work` (Member 6) burns CPU time. Member 4 later reused `spinner_proc` in `test states`.

---

## 5. My branch from start to merge

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c feature/process-table
```

After each step: `git add src/process.c` (step 5: `src/tests.c`), `git commit -m "<message>"`, `git push`.

Compile my file on its own:

```bash
cd src && make process.o
```

Before the PR:

```bash
git fetch origin
```
```bash
git rebase origin/develop
```
```bash
git push --force-with-lease
```

Open the PR `feature/process-table` → `develop`. Reviewer: Member 5 (the scheduler depends on the PCB and on `proc_create`).

Members 2 and 4 start their branches **after** mine is merged, because they also edit `process.c`.

Final history of my branch:

```
chore/interfaces       feat(process): process table and PCB in process.h
feature/process-table  feat(process): process table and null process (proc_init)
                       feat(process): proc_create with initial stack frame
                       feat(process): proc_kill and proc_exit
                       feat(process): utility functions and ps table
                       test(process): bg starts a CPU-bound background process
```

## 6. Testing my part

In `src/`: `make && make run`, then:

```
kacchiOS> bg
started 'busy' as pid 2 with priority 5
kacchiOS> ps
PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT
  0  null          READY          0     0       0      ...     0       0
  1  shell         CURRENT       50    50   16384      ...     0       0
  2  busy          READY          5     5    8192      ...     0       1
kacchiOS> prio 2 30
pid 2 priority 5 -> 30
kacchiOS> kill 2
[kernel] pid 2 (busy) terminated: stack 8192 B + 0 heap block(s) 0 B released
kill 2: ok
kacchiOS> ps
```

After `kill`, pid 2 shows `TERMINATED`. The next `bg` reuses slot 2.

## 7. Viva questions

**Q: What is a PCB? What does yours contain?**\
The Process Control Block is one entry of the process table and holds everything the OS knows about a process: pid, name, parent, state, priorities, saved stack pointer, stack location and size, entry function, time statistics, ready-queue link and mailbox.

**Q: Why is the pid the index in the table?**\
Finding a process is one array access, no search. A pid is only reused after the old process has fully ended and its stack was freed.

**Q: What is the null process and why can't it be killed?**\
It is pid 0, the code that booted the system, with priority 0. It only halts the CPU until the next interrupt. Because it is always ready, the scheduler always has something to run. Killing it would leave the scheduler with nothing to pick.

**Q: How does a brand-new process start running? It was never switched out.**\
`proc_create` builds a fake stack frame that looks exactly like one left by `ctxsw`: four zero registers, EFLAGS `0x202` (interrupts on), and the address of `proc_start` as return address. When the scheduler switches to it, `ctxsw` pops these values and its `ret` jumps into `proc_start`.

**Q: Why does the new process start in `proc_start` and not in its own function?**\
So that returning from the function is safe. `proc_start` calls the function, and if it returns, calls `proc_exit()`. Otherwise the process would return to address 0 and crash.

**Q: Why is EFLAGS set to `0x202`?**\
Bit 9 (IF) = 1 turns interrupts on, so the timer can preempt the new process. Bit 1 is reserved and must always be 1. `schedule()` runs with interrupts off, so without this the new process would start with interrupts off.

**Q: What happens to a process's memory when it is killed?**\
Heap blocks: freed at once by `mem_free_owner`. Stack: freed at once if another process does the kill, or by `proc_reap` after the switch if the process killed itself (it cannot free the stack it is running on).

**Q: When can a table slot be reused?**\
When it is `FREE`, or `TERMINATED` with `stack_base == NULL` (its stack has been freed).
