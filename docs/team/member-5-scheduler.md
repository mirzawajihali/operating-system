# Member 5: Scheduler

kacchiOS · CSE 3202 Operating Systems Sessional · RUET · [Team plan](README.md)

| | |
|---|---|
| **Name / Roll** | ______________________ / __________ |
| **Part** | The scheduler: ready queue, scheduling policy (preemptive priority + round-robin), configurable time quantum, aging, timer tick handling |
| **My branch** | `feature/scheduler` (created from `develop`, merged back into `develop`) |
| **Also commits to** | `chore/interfaces` (`scheduler.h`) |
| **Files** | `src/scheduler.h`, `src/scheduler.c`, `src/tests.c` (`test rr`, `test prio`, `test aging`) |
| **I use from others** | Process table and `proc_reap` (Members 3 and 2), `proc_wakeup_sleepers` (Member 4), `ctxsw` (Member 6), `irq_disable`, `kprintf` (Member 6) |
| **Others use from me** | Members 3 and 4 call `schedule`, `sched_ready`, `sched_wakeup`, `sched_remove`, `sched_ticks`. The timer interrupt (Member 6) calls `sched_tick`. The shell uses the quantum and aging settings |
| **Demo** | `test rr`, `quantum <ms>`, `test prio`, `test aging`, `aging on/off`, `sched` |

---

## 1. The job

Many processes want the CPU, but there is only one. The scheduler decides **which process runs next and for how long**, and switches to it. The course asks for a clear policy and a context switch; good marks for a configurable time quantum; bonus for aging. My part covers all of these except the assembly context switch itself (`ctxsw`, Member 6), which I call.

## 2. Starting point

The starter repo (tag `v0.0-starter`) had one loop in `kmain` and nothing to switch between: no ready queue, no timer, no policy. Everything in this guide is new.

## 3. Design

### 3.1 The policy, in one paragraph

> At any time the READY process with the **highest effective priority** runs. Processes with the **same** priority share the CPU **round-robin**, each for at most one **time quantum** (default 20 ms). A process that waits in the ready queue slowly gains priority (**aging**), so a low-priority process cannot starve forever.

It is **preemptive**: the timer interrupt can take the CPU away from a running process, and a more important process that becomes ready takes the CPU at once.

### 3.2 Ready queue

```
rq_head                                         rq_tail
   |                                               |
   v                                               v
 [pid 3, p20] --next--> [pid 0, p0] --next--> [pid 5, p20] --> -1
```

- A FIFO linked list of `READY` processes, linked through `pcb.next` (no extra memory).
- New ready processes go to the **tail**.
- To pick: scan the queue and take the **first** process with the highest priority. Among equal priorities the one that waited longest is first, which gives round-robin for free.
- The running process is **not** in the queue. Its pid is in `current_pid`.
- The null process (pid 0, priority 0) is always either running or in the queue, so the queue is never empty when the scheduler needs a process.

### 3.3 Two kinds of "going back to the queue"

| Situation | Where the old process goes | Its remaining slice |
|---|---|---|
| Its slice ran out, or it yielded, and another process of the **same** priority is waiting | **Tail** (round-robin) | forgotten, gets a full quantum next time |
| A **higher** priority process took the CPU before its slice ended | **Head** | remembered in `slice_left`, it gets only the rest next time |

The second rule is fair: a process that was interrupted early keeps its place among its equals and is not punished for the interruption.

### 3.4 Time

The timer (Member 6) interrupts 1000 times per second, so **1 tick = 1 ms**. On every tick `sched_tick()` counts down the slice of the running process.

---

## 4. From start to final: how the work was done

### Step 0: The interface

**Branch:** `chore/interfaces` · **Commit:** `feat(sched): scheduler interface in scheduler.h`

**File:** [`src/scheduler.h`](../../src/scheduler.h)

```c
/* scheduler.h - Scheduler interface
 *
 * Policy: preemptive priority scheduling.
 *   - The READY process with the highest effective priority gets the CPU.
 *   - Processes with the same priority share the CPU round-robin; each
 *     one runs for at most one time quantum before the next one gets a turn.
 *   - Aging: every AGING_INTERVAL ms, every process waiting in the ready
 *     queue gets +AGING_STEP priority, so low-priority processes cannot
 *     starve. When a process gets the CPU its priority goes back to its
 *     base priority.
 */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "types.h"

#define TIMER_HZ          1000      /* timer interrupts per second (1 tick = 1 ms) */
#define DEFAULT_QUANTUM   20        /* time slice in ms                             */
#define MAX_QUANTUM       5000
#define AGING_INTERVAL    100       /* ms between two aging steps                   */
#define AGING_STEP        1         /* priority added at each aging step            */

extern int current_pid;             /* pid of the running process */

void     sched_init(void);
void     schedule(void);            /* pick the next process (interrupts must be off) */
void     sched_tick(void);          /* called from the timer interrupt */

void     sched_ready(int pid);      /* put a process in the ready queue          */
void     sched_wakeup(int pid);     /* make ready, preempt if it is more important */
void     sched_remove(int pid);     /* take a process out of the ready queue     */

void     sched_set_quantum(uint32_t ms);
uint32_t sched_get_quantum(void);
void     sched_set_aging(bool on);
bool     sched_get_aging(void);
uint32_t sched_ticks(void);         /* ms since boot */
uint32_t sched_switches(void);      /* number of context switches */
void     sched_print_queue(void);

/* ctxsw.S */
void ctxsw(uint32_t** save_sp, uint32_t* load_sp);

#endif
```

- The policy is written at the top so everybody on the team works with the same rules.
- `TIMER_HZ` is shared with Member 6 (timer setup) and Member 4 (sleep times).
- `ctxsw` is declared here because only the scheduler calls it. Member 6 writes it in assembly.

### Step 1: The ready queue

**Branch:** `feature/scheduler` · **Commit:** `feat(sched): ready queue`

**File:** [`src/scheduler.c`, lines 1–68](../../src/scheduler.c#L1-L68)

```c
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
```

- `current_pid` is the running process. Starting at `NULL_PID` means the boot code is pid 0.
- `quantum` is the time slice, `slice_left` how much of it the running process still has. `ticks` is `volatile` because the timer interrupt changes it.
- `rq_add()` appends at the tail. `rq_add_front()` puts a process at the head (used for early preemption, section 3.3).
- `sched_remove()` unlinks a process from anywhere in the queue. It fixes `rq_tail` if the last element was removed. Member 3 uses it in `proc_kill`, Member 4 in `proc_suspend`.

### Step 2: Picking the best process

**Commit:** `feat(sched): pick the highest priority, sched_ready and sched_wakeup`

**File:** [`src/scheduler.c`, lines 70–92](../../src/scheduler.c#L70-L92)

```c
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
```

- `rq_best()` walks the queue from the head and keeps the first process with the highest priority. Using `>` (not `>=`) is what makes it keep the **earliest** one among equals, which is round-robin.
- `sched_ready(pid)` marks a process `READY` and adds it at the tail. Used when the caller will decide about switching itself (for example `proc_wakeup_sleepers` from the timer).
- `sched_wakeup(pid)` does the same, and then switches immediately if the new process is more important than the running one. Used by `proc_create` and `proc_resume`.

### Step 3: `schedule()`, the heart of the scheduler

**Commit:** `feat(sched): schedule with round-robin and early-preemption rule`

**File:** [`src/scheduler.c`, lines 94–153](../../src/scheduler.c#L94-L153)

```c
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
```

Step by step:

1. `proc_reap()` (Member 2) frees stacks of processes that ended. Every scheduling point is a safe time for this.
2. **If the old process still wants to run** (state `CURRENT`):
   - If no ready process has the same or higher priority, it keeps the CPU. If its slice is used up, it gets a fresh one.
   - Otherwise it becomes `READY`. If it is being **preempted early** by a **higher** priority process, it goes to the **head** and keeps its remaining slice. If not (slice over or yield, same priority waiting), it goes to the **tail**.
3. **If the old process blocked itself** (set itself `SLEEPING`, `WAITING`, `SUSPENDED` or `TERMINATED`), it is simply not put back. This is the rule Members 3 and 4 rely on.
4. Take the best ready process out of the queue, make it `CURRENT`, reset its priority to its base value (the aging bonus is used up once it gets the CPU), give it its remembered slice or a full quantum.
5. If it is the same process, return without switching.
6. Before leaving the old process, check the `STACK_MAGIC` at the bottom of its stack (written by Member 3). If it is gone, the process overflowed its stack: print a warning.
7. Count the switch, update `current_pid`, and call `ctxsw` (Member 6). The old process stops inside `ctxsw`. When the scheduler picks it again some time later, `ctxsw` returns and the old process continues right after this line.

`schedule()` must be called with interrupts **off**. Every caller (Members 3 and 4's functions, and the timer interrupt) already has them off.

### Step 4: The timer tick and the time quantum

**Commit:** `feat(sched): timer tick and configurable time quantum`

**File:** [`src/scheduler.c`, lines 165–197](../../src/scheduler.c#L165-L197)

```c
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
```

**`sched_tick()`**, called by Member 6's timer interrupt every 1 ms with interrupts off:

1. Count the uptime and charge 1 ms of CPU time to the running process (shown in `ps`).
2. Wake sleeping processes whose time is over (`proc_wakeup_sleepers`, Member 4). It tells us if one of them should preempt the running process.
3. Every 100 ms, age the ready queue (step 5).
4. Count down the slice. When it reaches 0, or a more important process just woke up, call `schedule()`.

**`sched_set_quantum(ms)`** changes the time slice at run time (shell: `quantum <ms>`). The value is kept between 1 and 5000 ms, and the running process gets the new slice at once.

### Step 5: Aging

**Commit:** `feat(sched): aging against starvation`

**File:** [`src/scheduler.c`, lines 155–163](../../src/scheduler.c#L155-L163)

```c
/* Aging: every waiting process gets a little more important */
static void age_ready_queue(void) {
    for (int pid = rq_head; pid >= 0; pid = proc_table[pid].next) {
        struct pcb* p = &proc_table[pid];
        if (pid != NULL_PID && p->prio < MAX_PRIO) {
            p->prio += AGING_STEP;
        }
    }
}
```

- Every `AGING_INTERVAL` (100 ms), every process that is waiting in the ready queue gets `+1` effective priority, up to `MAX_PRIO`.
- The null process never ages: it must stay the lowest.
- The running process is not in the queue, so it does not age.
- When a process gets the CPU, `schedule()` resets its `prio` to `base_prio`. So the bonus only helps a process that waits; it does not change its priority for good.

Example from `test aging`: the hog has priority 25, the low process 15. Waiting, the low process gains +1 every 100 ms, so after about 1 second it reaches 25. Now it has the same priority as the hog; at the end of the hog's slice, round-robin gives the CPU to the low process. Then its priority goes back to 15 and it starts climbing again.

### Step 6: The `sched` command

**Commit:** `feat(sched): print ready queue and settings`

**File:** [`src/scheduler.c`, lines 199–211](../../src/scheduler.c#L199-L211)

```c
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
```

Shows the running process, the ready queue with each priority, the policy settings, the uptime and the number of context switches.

### Step 7: Demos for the scheduler

**Commit:** `test(sched): round-robin, priority and aging demos`

After `feature/shell` (Member 6) was merged, I added my demos to `tests.c`. They use `cpu_work(ms)` from Member 6, which keeps the CPU busy for `ms` milliseconds of **the process's own** CPU time, so only the timer can take the CPU away.

**File:** [`src/tests.c`, lines 110–145](../../src/tests.c#L110-L145)

```c
/* =================================================== round-robin test */

static void rr_worker(int letter) {
    for (int step = 1; step <= 4; step++) {
        cpu_work(30);
        kprintf("   [%c] step %d/4   t=%u ms\n", letter, step, sched_ticks());
    }
}

/* =================================================== priority test */

static void prio_worker(int letter) {
    kprintf("   [%c] started (priority %d)\n", letter, proc_getprio(proc_getpid()));
    for (int step = 1; step <= 3; step++) {
        cpu_work(20);
        kprintf("   [%c] step %d/3\n", letter, step);
    }
}

/* ====================================================== aging test */

static void hog_proc(int arg) {
    (void)arg;
    for (int i = 1; i <= 6; i++) {
        cpu_work(500);
        kprintf("   [HOG] worked %d ms\n", i * 500);
    }
}

static void low_proc(int arg) {
    (void)arg;
    for (int i = 1; i <= 4; i++) {
        cpu_work(10);
        kprintf("   [low] got the CPU! step %d/4  t=%u ms\n", i, sched_ticks());
    }
}
```

**File:** [`src/tests.c`, lines 201–228](../../src/tests.c#L201-L228)

```c
static void test_rr(void) {
    kprintf("\n== Round-robin test: A, B, C have the SAME priority (20) ==\n");
    kprintf("   Each needs 4 x 30 ms of CPU; quantum is %u ms.\n", sched_get_quantum());
    int pids[3];
    pids[0] = proc_create(rr_worker, 'A', "worker-A", 20, DEFAULT_STACK);
    pids[1] = proc_create(rr_worker, 'B', "worker-B", 20, DEFAULT_STACK);
    pids[2] = proc_create(rr_worker, 'C', "worker-C", 20, DEFAULT_STACK);
    wait_for(pids, 3);
}

static void test_prio(void) {
    kprintf("\n== Priority test: L=10, M=20, H=30 (created in that order) ==\n");
    int pids[3];
    pids[0] = proc_create(prio_worker, 'L', "low", 10, DEFAULT_STACK);
    pids[1] = proc_create(prio_worker, 'M', "medium", 20, DEFAULT_STACK);
    pids[2] = proc_create(prio_worker, 'H', "high", 30, DEFAULT_STACK);
    wait_for(pids, 3);
}

static void test_aging(void) {
    kprintf("\n== Aging test: HOG (prio 25) needs 3000 ms, low (prio 15) waits ==\n");
    kprintf("   Aging is %s (+%d priority every %d ms of waiting)\n",
            sched_get_aging() ? "ON" : "OFF", AGING_STEP, AGING_INTERVAL);
    int pids[2];
    pids[0] = proc_create(hog_proc, 0, "hog", 25, DEFAULT_STACK);
    pids[1] = proc_create(low_proc, 0, "low", 15, DEFAULT_STACK);
    wait_for(pids, 2);
}
```

- **`test rr`:** three workers with the **same** priority 20 each need 4 × 30 ms of CPU. With a 20 ms quantum they take turns A, B, C, A, B, C. With `quantum 100` each one does about 3 steps before the next.
- **`test prio`:** workers L (10), M (20), H (30) are created in that order, but H runs first, then M, then L.
- **`test aging`:** HOG (25) needs 3 seconds of CPU; low (15) needs only a little. With aging on, low gets the CPU about once a second. With `aging off`, low waits until the hog has finished.

All demo processes are created while the shell (priority 50) is running, so they only start when the shell blocks in `wait_for`. That is why all three are in the queue before the first one runs.

---

## 5. My branch from start to merge

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c feature/scheduler
```

After each step: `git add src/scheduler.c` (step 7: `src/tests.c`), `git commit -m "<message>"`, `git push`.

Compile my file on its own:

```bash
cd src && make scheduler.o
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

Open the PR `feature/scheduler` → `develop`. Reviewers: Member 6 (`ctxsw` and the timer call into my code) and Member 3.

Member 4 starts their branch after mine is merged, because their state functions call `schedule()`.

Final history of my branch:

```
chore/interfaces   feat(sched): scheduler interface in scheduler.h
feature/scheduler  feat(sched): ready queue
                   feat(sched): pick the highest priority, sched_ready and sched_wakeup
                   feat(sched): schedule with round-robin and early-preemption rule
                   feat(sched): timer tick and configurable time quantum
                   feat(sched): aging against starvation
                   feat(sched): print ready queue and settings
                   test(sched): round-robin, priority and aging demos
```

## 6. Testing my part

In `src/`: `make && make run`.

**Round-robin, quantum 20 ms and 100 ms:**

```
kacchiOS> test rr          ->  A1 B1 C1 A2 B2 C2 A3 B3 C3 A4 B4 C4
kacchiOS> quantum 100
kacchiOS> test rr          ->  A1 A2 A3 B1 B2 B3 C1 C2 C3 A4 B4 C4
kacchiOS> quantum 20
```

**Priority:** `test prio` → H finishes first, then M, then L.

**Aging:**

```
aging ON : [HOG] 500  [low] 1  [HOG] 1000 1500  [low] 2 3  [HOG] 2000 2500  [low] 4  [HOG] 3000
aging OFF: [HOG] 500 1000 1500 2000 2500 3000  [low] 1 2 3 4
```

**Settings:** `sched` shows the queue, the quantum, aging ON/OFF, uptime and the number of context switches.

## 7. Viva questions

**Q: What is your scheduling policy?**\
Preemptive priority scheduling. The ready process with the highest effective priority runs. Equal priorities share the CPU round-robin with a time quantum (default 20 ms). Aging raises the priority of waiting processes so nobody starves.

**Q: How do you get round-robin from a priority queue?**\
The queue is FIFO: processes are added at the tail. `rq_best()` takes the **first** process with the highest priority. When a process's slice ends, it goes to the tail, so the next one with the same priority is now first.

**Q: Is your scheduler preemptive? What can take the CPU away?**\
Yes. The timer interrupt every 1 ms counts down the slice and calls `schedule()` when it reaches 0. Also, when a more important process becomes ready (created, resumed, woken from sleep, received a message), the scheduler switches to it at once.

**Q: Where does a preempted process go in the queue?**\
If a higher priority process took the CPU before its slice ended: to the **head**, and it keeps the rest of its slice. If its slice ended or it yielded: to the **tail** with a fresh quantum next time.

**Q: What is aging and how does it work in your OS?**\
Every 100 ms, every process waiting in the ready queue gets +1 priority. When it gets the CPU, its priority goes back to its base value. A low-priority process behind a CPU hog slowly climbs until it gets a turn.

**Q: How can the time quantum be changed?**\
At run time with `sched_set_quantum(ms)`, the shell command `quantum <ms>` (1 to 5000 ms). `test rr` with 20 and 100 shows the difference.

**Q: What happens when no process is ready?**\
The null process (pid 0, priority 0) is always ready, so it runs. It halts the CPU until the next interrupt.

**Q: Why must interrupts be off inside `schedule()`?**\
`schedule()` changes the ready queue and `current_pid`. If the timer interrupted it in the middle and called `schedule()` again, the queue could be broken or a process lost.

**Q: Why is the running process not kept in the ready queue?**\
So `rq_best()` only compares processes that are waiting. The running one is compared separately, which lets `schedule()` decide whether it keeps the CPU and whether it goes to the head or the tail.
