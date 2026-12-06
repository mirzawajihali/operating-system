# Member 4: Process Manager (States and IPC)

kacchiOS · CSE 3202 Operating Systems Sessional · RUET · [Team plan](README.md)

| | |
|---|---|
| **Name / Roll** | ______________________ / __________ |
| **Part** | Process states and transitions (suspend, resume, sleep, yield, wait), inter-process communication with mailboxes, exit notification to the parent |
| **My branch** | `feature/process-states-ipc` (created from `develop` **after** `feature/process-table` and `feature/scheduler` were merged) |
| **Also commits to** | `chore/interfaces` (`ipc.h`, and the state / mailbox lines of `process.h`) |
| **Files** | `src/process.c` (state transitions), `src/ipc.h`, `src/ipc.c`, `src/tests.c` (`test states`, `test ipc`) |
| **I use from others** | Process table, `proc_exists`, `proc_kill` (Member 3), `schedule`, `sched_ready`, `sched_wakeup`, `sched_remove`, `sched_ticks`, `current_pid` (Member 5), `irq_disable`, `kprintf` (Member 6) |
| **Others use from me** | `sched_tick` calls `proc_wakeup_sleepers` (Member 5). `proc_kill` calls `msg_post` (Member 3). The shell sleeps while waiting for keys. `wait_for` in the demos blocks in `msg_recv` (Member 6) |
| **Demo** | `test states`, `test ipc`, `bg` + `suspend` / `resume`, `send <pid> <n>` |

---

## 1. The job

The course asks for at least the states CURRENT, READY and TERMINATED. A real process also has to stop and wait: for the user (suspended), for time (sleeping) or for another process (waiting for a message). My part is:

- **Three more states** with their transitions: `SUSPENDED`, `SLEEPING`, `WAITING`
- The functions that move processes between states: `proc_suspend`, `proc_resume`, `proc_sleep`, `proc_yield`, and the timer wake-up `proc_wakeup_sleepers`
- **IPC (inter-process communication):** each process has a mailbox; `msg_send`, `msg_recv` (blocking), `msg_try_recv` (non-blocking)
- **Exit notification:** when a process ends, its parent gets a message

## 2. Starting point

The starter repo (tag `v0.0-starter`) had no processes, so it had no states and no way for programs to talk to each other. Everything in this guide is new. My branch builds on Member 3's process table and Member 5's scheduler, so I started it after both were merged.

## 3. Design

### 3.1 All 7 states

| State | Meaning | In the ready queue? |
|---|---|---|
| `FREE` | Slot not used | no |
| `CURRENT` | Running on the CPU now (only one) | no |
| `READY` | Wants the CPU, waiting for its turn | **yes** |
| `SUSPENDED` | Stopped by `proc_suspend`, waits for `proc_resume` | no |
| `SLEEPING` | Waits until a time (`proc_sleep`) | no |
| `WAITING` | Blocked in `msg_recv` until a message arrives | no |
| `TERMINATED` | Finished, kept so `ps` can still show it | no |

### 3.2 State diagram

```
             proc_create
                  |
                  v
           +-----------+    schedule() picks it    +-----------+
    +----> |   READY   | ------------------------> |  CURRENT  | -----+
    |      +-----------+ <------------------------ +-----------+      | exit /
    |                      slice over / preempted /      |            | kill
    |                      proc_yield                    |            v
    | proc_resume /                  proc_suspend /      |     +------------+
    | sleep time over /              proc_sleep /        |     | TERMINATED |
    | message arrives                msg_recv (empty)    |     +------------+
    |                                                    v
    |      +-------------+   +-------------+   +-------------+
    +----- |  SUSPENDED  |   |  SLEEPING   |   |   WAITING   |
           +-------------+   +-------------+   +-------------+
```

### 3.3 The one rule for blocking

To block the **running** process: write the new state into its PCB first, then call `schedule()`. The scheduler (Member 5) puts the old process back in the ready queue **only if its state is still `CURRENT`**. So a process that set itself to `SLEEPING` or `WAITING` simply leaves the CPU and stays out of the queue. When something makes it ready again, `sched_ready()` puts it back in the queue, and when it is picked, `schedule()` returns inside the function that blocked it.

### 3.4 Mailbox design

Each PCB holds a mailbox of 8 messages `{from, value}`, used as a **circular queue**:

```
 mbox: [ 0 ][ 1 ][ 2 ][ 3 ][ 4 ][ 5 ][ 6 ][ 7 ]
              ^ mbox_head            (mbox_count = 3: slots 1, 2, 3)
 next free slot = (mbox_head + mbox_count) % 8
```

| Choice | Reason |
|---|---|
| Mailbox inside the PCB | No memory allocation needed to send a message |
| `msg_send` never blocks | A sender can never get stuck; if the mailbox is full it gets `ERR` |
| `msg_recv` blocks in `WAITING` | The receiver uses no CPU while it waits (no busy loop) |
| 8 slots, FIFO | Messages are read in the order they were sent |
| Separate `msg_post` for the kernel | `proc_kill` must deliver the exit notice without switching process in the middle of its work |

---

## 4. From start to final: how the work was done

### Step 0: The interface

**Branch:** `chore/interfaces` · **Commits:** `feat(ipc): mailbox interface in ipc.h`, `feat(process): extra states, mailbox fields and state functions in process.h`

**File:** [`src/ipc.h`](../../src/ipc.h)

```c
/* ipc.h - Inter-process communication with mailboxes
 *
 * Every process has a small mailbox (MBOX_SIZE messages, FIFO).
 *  - msg_send     never blocks; it fails if the mailbox is full.
 *  - msg_recv     blocks (state WAITING) until a message arrives.
 *  - msg_try_recv never blocks; returns ERR if the mailbox is empty.
 *
 * The kernel also uses mailboxes: when a process terminates, its parent
 * gets a message whose value is the pid of the finished child.
 */
#ifndef IPC_H
#define IPC_H

#include "types.h"

int msg_send(int to_pid, int value);
int msg_recv(int* from_pid);
int msg_try_recv(int* value, int* from_pid);

/* Kernel internal: deliver a message but never switch process.
   Interrupts must already be disabled. */
int msg_post(int to_pid, int from_pid, int value);

#endif
```

Lines I added to Member 3's `process.h`: the extra states, the message type, the sleep time, the mailbox, and the state-transition functions:

**File:** [`src/process.h`, lines 15–29](../../src/process.h#L15-L29)

```c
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
```

**File:** [`src/process.h`, line 49](../../src/process.h#L49)

```c
    uint32_t   wake_tick;           /* SLEEPING: tick at which to wake up */
```

**File:** [`src/process.h`, lines 54–56](../../src/process.h#L54-L56)

```c
    struct message mbox[MBOX_SIZE]; /* IPC mailbox (circular buffer)      */
    int        mbox_head;
    int        mbox_count;
```

**File:** [`src/process.h`, lines 69–74](../../src/process.h#L69-L74)

```c
/* State transitions */
int  proc_suspend(int pid);
int  proc_resume(int pid);
int  proc_sleep(uint32_t ms);
void proc_yield(void);
bool proc_wakeup_sleepers(uint32_t now);
```

### Step 1: Suspend and resume

**Branch:** `feature/process-states-ipc` · **Commit:** `feat(process): suspend and resume`

**File:** [`src/process.c`, lines 209–248](../../src/process.c#L209-L248)

```c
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
```

- **`proc_suspend(pid)`**
  - A `READY` process is taken out of the ready queue and marked `SUSPENDED`. It will not be picked any more.
  - The `CURRENT` process (suspending itself) marks itself `SUSPENDED` and calls `schedule()`. It continues on the line after `schedule()` when someone resumes it.
  - Sleeping or waiting processes cannot be suspended. Otherwise the timer or a message would wake them up into `READY` and break the suspension. Keeping this rule makes the code simple and correct.
  - The null process can never be suspended.
- **`proc_resume(pid)`** only works on a `SUSPENDED` process. `sched_wakeup` (Member 5) makes it `READY`, and switches to it at once if it is more important than the caller.

### Step 2: Sleep, yield and the timer wake-up

**Commit:** `feat(process): sleep, yield and timer wake-up`

**File:** [`src/process.c`, lines 250–290](../../src/process.c#L250-L290)

```c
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
```

- **`proc_sleep(ms)`**
  - The null process must never block, so it gets `ERR`.
  - `ms = 0` means "just let others run": same as `proc_yield`.
  - Otherwise store the wake-up time `now + ms` (1 tick = 1 ms) in `wake_tick`, set `SLEEPING`, call `schedule()`.
- **`proc_yield()`** calls `schedule()` while the process is still `CURRENT`. If another ready process has the same or higher priority, the scheduler moves us to the end of the queue (round-robin) and switches. If not, we keep running.
- **`proc_wakeup_sleepers(now)`** is called by Member 5's `sched_tick` on every timer tick. Every `SLEEPING` process whose time has come becomes `READY`. It returns `TRUE` if one of them is more important than the running process, so `sched_tick` switches to it right away.
  - `(int32_t)(now - p->wake_tick) >= 0` is used instead of `now >= wake_tick`. The tick counter wraps around after 2^32 ms (about 49 days); the signed difference still gives the right answer across the wrap.

### Step 3: Mailboxes and `msg_post`

**Commit:** `feat(ipc): mailbox and msg_post`

**File:** [`src/ipc.c`, lines 1–35](../../src/ipc.c#L1-L35)

```c
/* ipc.c - Mailbox message passing between processes */
#include "ipc.h"
#include "process.h"
#include "scheduler.h"
#include "io.h"

/* Take the oldest message out of process p's mailbox */
static struct message mbox_take(struct pcb* p) {
    struct message m = p->mbox[p->mbox_head];
    p->mbox_head = (p->mbox_head + 1) % MBOX_SIZE;
    p->mbox_count--;
    return m;
}

/* Put a message in the mailbox of 'to_pid' without switching process */
int msg_post(int to_pid, int from_pid, int value) {
    if (!proc_exists(to_pid)) {
        return ERR;
    }
    struct pcb* p = &proc_table[to_pid];
    if (p->mbox_count == MBOX_SIZE) {
        return ERR;                         /* mailbox full */
    }

    int slot = (p->mbox_head + p->mbox_count) % MBOX_SIZE;
    p->mbox[slot].from  = from_pid;
    p->mbox[slot].value = value;
    p->mbox_count++;

    /* receiver was blocked waiting for this: WAITING -> READY */
    if (p->state == P_WAITING) {
        sched_ready(to_pid);
    }
    return OK;
}
```

- `mbox_take()` reads the oldest message at `mbox_head`, moves the head forward (with `% MBOX_SIZE` it goes back to 0 after slot 7), and lowers the count.
- `msg_post()` writes the message into the next free slot `(head + count) % 8`. If the receiver was `WAITING`, it becomes `READY` (`sched_ready`). It **never switches process**, so the kernel can call it from inside other kernel functions. The caller must already have interrupts off.

### Step 4: Send and receive

**Commit:** `feat(ipc): msg_send, blocking msg_recv, msg_try_recv`

**File:** [`src/ipc.c`, lines 37–87](../../src/ipc.c#L37-L87)

```c
int msg_send(int to_pid, int value) {
    uint32_t mask = irq_disable();

    int rc = msg_post(to_pid, current_pid, value);

    /* if the receiver woke up and is more important, let it run now */
    if (rc == OK && proc_table[to_pid].state == P_READY &&
        proc_table[to_pid].prio > proc_table[current_pid].prio) {
        schedule();
    }

    irq_restore(mask);
    return rc;
}

int msg_recv(int* from_pid) {
    uint32_t mask = irq_disable();
    struct pcb* p = &proc_table[current_pid];

    /* CURRENT -> WAITING until somebody sends us something */
    while (p->mbox_count == 0) {
        if (current_pid == NULL_PID) {      /* null process may not block */
            irq_restore(mask);
            return ERR;
        }
        p->state = P_WAITING;
        schedule();
    }

    struct message m = mbox_take(p);
    irq_restore(mask);

    if (from_pid) *from_pid = m.from;
    return m.value;
}

int msg_try_recv(int* value, int* from_pid) {
    uint32_t mask = irq_disable();
    struct pcb* p = &proc_table[current_pid];

    if (p->mbox_count == 0) {
        irq_restore(mask);
        return ERR;
    }
    struct message m = mbox_take(p);
    irq_restore(mask);

    if (value)    *value = m.value;
    if (from_pid) *from_pid = m.from;
    return OK;
}
```

- **`msg_send(pid, value)`**: delivers with `msg_post` (sender = current pid). If the receiver woke up and has a higher priority than the sender, switch to it now, so important processes react at once.
- **`msg_recv(&from)`**: while the mailbox is empty, set `WAITING` and call `schedule()`. The loop checks again after waking up, to be safe. Then take the oldest message and return its value (and the sender's pid).
- **`msg_try_recv(&value, &from)`**: the same without blocking: returns `ERR` at once if there is nothing.

### Step 5: Exit notification to the parent

**Commit:** `feat(process): notify the parent when a child terminates`

I added these lines inside Member 3's `proc_kill` (reviewed by Member 3):

**File:** [`src/process.c`, lines 166–171](../../src/process.c#L166-L171)

```c
    /* 3. tell the parent that its child has finished (the parent can
          wait for this message). Not needed if the parent is the killer. */
    int parent = p->parent;
    if (parent != current_pid) {
        msg_post(parent, pid, pid);
    }
```

**File:** [`src/process.c`, lines 181–185](../../src/process.c#L181-L185)

```c
        /* the parent may have woken up; let it run if it is more important */
        if (proc_table[parent].state == P_READY &&
            proc_table[parent].prio > proc_table[current_pid].prio) {
            schedule();
        }
```

- The parent receives a message whose value is the pid of the child that finished.
- `msg_post` is used, not `msg_send`, because `proc_kill` is in the middle of removing a process and must not switch yet.
- If the parent was blocked in `msg_recv`, it is now `READY`. After the child's stack is freed, if the parent is more important than the running process, `schedule()` lets it run.
- Member 6 uses this in `wait_for()` in the demos: the shell blocks in `msg_recv` until its demo children have finished, instead of checking in a busy loop.

### Step 6: Demos for states and IPC

**Commit:** `test(process): states and ipc demos`

**File:** [`src/tests.c`, lines 147–177](../../src/tests.c#L147-L177)

```c
/* ======================================================== IPC test */

static void consumer_proc(int arg) {
    (void)arg;
    for (int i = 0; i < 4; i++) {
        int from;
        int value = msg_recv(&from);          /* blocks: state WAITING */
        kprintf("   [consumer] got %d from pid %d, replying %d\n", value, from, value * value);
        msg_send(from, value * value);
    }
}

static void producer_proc(int consumer) {
    for (int value = 2; value <= 5; value++) {
        kprintf("   [producer] sending %d\n", value);
        if (msg_send(consumer, value) == ERR) {
            kprintf("   [producer] send failed\n");
            return;
        }
        int reply = msg_recv(NULL);
        kprintf("   [producer] reply = %d\n", reply);
        proc_sleep(50);
    }
}

/* ==================================================== states test */

static void sleeper_proc(int arg) { (void)arg; for (;;) proc_sleep(1000); }
static void receiver_proc(int arg) { (void)arg; for (;;) msg_recv(NULL); }
static void spinner_proc(int arg)  { (void)arg; for (;;) cpu_work(10); }
static void short_proc(int arg)    { (void)arg; }
```

**File:** [`src/tests.c`, lines 230–254](../../src/tests.c#L230-L254)

```c
static void test_ipc(void) {
    kprintf("\n== IPC test: producer sends numbers, consumer replies with square ==\n");
    int pids[2];
    pids[0] = proc_create(consumer_proc, 0, "consumer", 20, DEFAULT_STACK);
    pids[1] = proc_create(producer_proc, pids[0], "producer", 20, DEFAULT_STACK);
    wait_for(pids, 2);
}

static void test_states(void) {
    kprintf("\n== Process states test ==\n");
    int pids[5];
    pids[0] = proc_create(sleeper_proc,  0, "sleeper",  20, DEFAULT_STACK);
    pids[1] = proc_create(receiver_proc, 0, "receiver", 20, DEFAULT_STACK);
    pids[2] = proc_create(spinner_proc,  0, "spinner",  5,  DEFAULT_STACK);
    pids[3] = proc_create(spinner_proc,  0, "victim",   5,  DEFAULT_STACK);
    pids[4] = proc_create(short_proc,    0, "short",    20, DEFAULT_STACK);
    proc_suspend(pids[3]);
    proc_sleep(100);                /* let them all run once */

    proc_print_table();

    kprintf("\nKilling the test processes...\n");
    for (int i = 0; i < 4; i++) proc_kill(pids[i]);
    proc_print_table();
}
```

**`test ipc`:** the consumer waits in `msg_recv` (`WAITING`). The producer sends 2, 3, 4, 5. For each number the consumer wakes up, prints it, and replies with its square. The producer blocks in `msg_recv` for the reply, then sleeps 50 ms. This uses blocking receive, non-blocking send, and the sender pid.

**`test states`:** creates one process for each state, then prints the table:

| Process | How it reaches its state |
|---|---|
| `sleeper` | loops on `proc_sleep(1000)` → `SLEEPING` |
| `receiver` | loops on `msg_recv` with nobody sending → `WAITING` |
| `spinner` | priority 5, only uses CPU; the shell (50) is running → `READY` |
| `victim` | suspended by the shell right after creation → `SUSPENDED` |
| `short` | its function returns at once → `TERMINATED` |
| `shell` | printing the table → `CURRENT` |
| `null` | waiting for a free CPU → `READY` |

`spinner_proc` was written by Member 3 for the `bg` command; I reused it. At the end, the test kills its 4 live processes, which shows termination from the `SLEEPING`, `WAITING`, `READY` and `SUSPENDED` states.

---

## 5. My branch from start to merge

My branch starts after `feature/process-table` and `feature/scheduler` are in `develop`:

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c feature/process-states-ipc
```

After each step: `git add` the files of that step, `git commit -m "<message>"`, `git push`.

Compile my files on their own:

```bash
cd src && make process.o ipc.o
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

Open the PR `feature/process-states-ipc` → `develop`. Reviewers: Member 3 (same file, and step 5 changes `proc_kill`) and Member 5 (I call the scheduler).

This is the last feature branch. After it is merged, `develop` has every part and the kernel links and boots for the first time (Phase 5 in the [team plan](README.md)).

Final history of my branch:

```
chore/interfaces            feat(ipc): mailbox interface in ipc.h
                            feat(process): extra states, mailbox fields and state functions in process.h
feature/process-states-ipc  feat(process): suspend and resume
                            feat(process): sleep, yield and timer wake-up
                            feat(ipc): mailbox and msg_post
                            feat(ipc): msg_send, blocking msg_recv, msg_try_recv
                            feat(process): notify the parent when a child terminates
                            test(process): states and ipc demos
```

## 6. Testing my part

In `src/`: `make && make run`.

**`test states`** (real QEMU output, CPU times will differ):

```
== Process states test ==
[kernel] pid 6 (short) terminated: stack 8192 B + 0 heap block(s) 0 B released
PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT
  0  null          READY          0     0       0     3880     0       0
  1  shell         CURRENT       50    50   16384        5     1       0
  2  sleeper       SLEEPING      20    20    8192        0     0       1
  3  receiver      WAITING       20    20    8192        0     0       1
  4  spinner       READY          5     5    8192      100     0       1
  5  victim        SUSPENDED      5     5    8192        0     0       1
  6  short         TERMINATED    20    20    8192        0     0       1
```

The shell shows 1 unread message: the exit notice from `short`. The `spinner` used exactly 100 ms of CPU, the time the shell slept.

**`test ipc`** (real output):

```
   [producer] sending 2
   [consumer] got 2 from pid 3, replying 4
   [producer] reply = 4
   [producer] sending 3
   [consumer] got 3 from pid 3, replying 9
   [producer] reply = 9
   ...
   [producer] sending 5
   [consumer] got 5 from pid 3, replying 25
[kernel] pid 2 (consumer) terminated: stack 8192 B + 0 heap block(s) 0 B released
   [producer] reply = 25
[kernel] pid 3 (producer) terminated: stack 8192 B + 0 heap block(s) 0 B released
```

**By hand:**

```
kacchiOS> bg
kacchiOS> suspend 2
kacchiOS> ps          <- pid 2 is SUSPENDED
kacchiOS> resume 2
kacchiOS> ps          <- pid 2 is READY again
kacchiOS> send 2 42
kacchiOS> ps          <- MSGS column of pid 2 shows 1
kacchiOS> kill 2
```

## 7. Viva questions

**Q: Which states did you add and why?**\
`SUSPENDED` (stopped by the user or another process), `SLEEPING` (waiting for time), `WAITING` (waiting for a message). In all three the process must not get the CPU, so they are kept out of the ready queue. `FREE` marks an unused slot.

**Q: How does a running process block itself?**\
It writes the new state into its PCB and calls `schedule()`. The scheduler only puts a process back in the ready queue if it is still `CURRENT`, so the blocked process leaves the CPU and is not picked again until someone makes it `READY`.

**Q: Who wakes up a sleeping process?**\
The timer. Every 1 ms `sched_tick` calls `proc_wakeup_sleepers(now)`, which makes every process whose `wake_tick` has passed `READY`, and asks for a switch if one of them is more important.

**Q: Why can't you suspend a sleeping or waiting process?**\
The timer or a message would make it `READY` later and undo the suspension. Supporting it would need a second flag. We chose to refuse it and keep the code simple.

**Q: Is your `msg_send` blocking? Is `msg_recv`?**\
`msg_send` never blocks: if the mailbox is full it returns `ERR`. `msg_recv` blocks in `WAITING` until a message arrives. `msg_try_recv` is the non-blocking receive.

**Q: How does the mailbox work?**\
A circular queue of 8 messages inside the PCB. `mbox_head` is the oldest message, `mbox_count` how many there are. A new message goes to `(head + count) % 8`.

**Q: What is the difference between `msg_post` and `msg_send`?**\
`msg_post` only delivers and never switches process; the kernel uses it inside `proc_kill`. `msg_send` is for processes: it delivers and then switches if the receiver woke up and is more important.

**Q: How does the shell know a demo process has finished, without busy waiting?**\
When a process terminates, `proc_kill` posts its pid to the parent's mailbox. The shell waits in `msg_recv`, so it sleeps in `WAITING` and wakes up only when a child ends.

**Q: Why `(int32_t)(now - wake_tick) >= 0` and not `now >= wake_tick`?**\
The tick counter is 32 bits and wraps to 0 after about 49 days. The signed difference still gives the right answer when the counter wraps; a plain comparison would not.
