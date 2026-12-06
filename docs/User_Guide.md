# kacchiOS User Guide: what you can do with it

This guide covers every command, every built-in demo and a set of hands-on experiments. Each one has a short explanation and an example. All examples were copied from a real run of kacchiOS in QEMU. Your numbers (times, CPU ms, switch counts) will differ a little, but the pattern will be the same.

## Contents

1. [What kacchiOS is](#1-what-kacchios-is)
2. [Starting and stopping](#2-starting-and-stopping)
3. [Using the shell](#3-using-the-shell)
4. [Reading the output of `ps`, `sched` and `mem`](#4-reading-the-output-of-ps-sched-and-mem)
5. [Command reference](#5-command-reference)
6. [Built-in demos (`test ...`)](#6-built-in-demos-test-)
7. [Hands-on experiments](#7-hands-on-experiments)
8. [Limits](#8-limits)
9. [Things that may surprise you](#9-things-that-may-surprise-you)
10. [Cheat sheet](#10-cheat-sheet)

---

## 1. What kacchiOS is

kacchiOS is a small operating system for 32-bit x86 PCs. It runs in QEMU, a virtual machine, so nothing you do inside it can affect your Mac.

It has three main parts plus some helpers:

| Part | What it does | Commands that show it |
|---|---|---|
| Memory manager | Hands out and takes back memory: heap blocks (`kmalloc`/`kfree`) and process stacks | `mem`, `test mem` |
| Process manager | Creates, suspends, resumes, puts to sleep and kills processes; keeps the process table | `ps`, `bg`, `suspend`, `resume`, `kill`, `test states` |
| Scheduler | Decides which process runs: priority first, round-robin between equal priorities, a time quantum, and aging | `sched`, `quantum`, `aging`, `prio`, `test rr`, `test prio`, `test aging` |
| IPC (messages) | Each process has a mailbox; processes send numbers to each other | `send`, `test ipc` |
| Interrupts | A 1000 Hz timer drives preemption; CPU errors kill only the faulty process | `test fault` |

**What it does not have:** files, a disk, a network, a screen, user programs or Mac commands like `ls` and `cd`. Everything you do goes through the shell commands in this guide.

---

## 2. Starting and stopping

### Install the tools (once)

| Your computer | What to install |
|---|---|
| macOS | `brew install i686-elf-gcc qemu` |
| Windows | WSL with Ubuntu, then the Linux tools inside it. Follow the step-by-step guide in [README: Windows (using WSL)](../README.md#windows-using-wsl). |
| Linux (Ubuntu / Debian) | `sudo apt install build-essential gcc-multilib qemu-system-x86` |

**On Windows**, type every command in this guide into the **Ubuntu** (WSL) terminal, not PowerShell or Command Prompt. Once QEMU is running, kacchiOS works exactly the same as on a Mac.

### Build and run

The Makefile is in `src/`. From the project folder:

```bash
cd src && make && make run
```

### What you see at boot

```
========================================
    kacchiOS - Minimal Baremetal OS
========================================
[mem] pool 0x0010b000 - 0x00800000 (7124 KB free)
[sched] priority + round-robin, quantum 20 ms, aging ON
Shell started as pid 1. Type 'help' for commands.

kacchiOS>
```

Line by line:

- **`[mem] pool ...`**: the memory manager starts. It manages RAM from just after the kernel (`0x0010b000`) up to 8 MB (`0x00800000`). That is 7124 KB.
- **`[sched] ...`**: the scheduler starts with a 20 ms time quantum and aging turned on.
- **`Shell started as pid 1`**: the shell is an ordinary process with priority 50. Pid 0 is the null process, which runs only when nothing else can.
- **`kacchiOS>`**: the prompt. The OS is waiting for you to type.

### Stopping

- Press **Ctrl+C** to quit QEMU. The shell has no exit command.
- `make: Nothing to be done for 'all'` is normal. It means the kernel is already built and up to date.
- After changing code, run `make clean` and then `make run` again.
- The build prints one linker warning about an "RWX" segment. It comes from the starter `link.ld` and is harmless.

---

## 3. Using the shell

- Type a command and press **Enter**. **Backspace** deletes a character.
- A line can be up to 127 characters, and only the first 4 words are used.
- Extra spaces are fine: `   ps   ` works the same as `ps`.
- Numbers are read as whole numbers. Something that isn't a number, such as `bg abc`, is treated as 0, so you get an error message.
- A typo is harmless:

```
kacchiOS> hello
unknown command 'hello' (type 'help')
```

- While the shell waits for a key, it **sleeps** for 10 ms at a time instead of looping. This leaves the CPU free for other processes. It's also why the shell's CPU time in `ps` stays close to 0.

---

## 4. Reading the output of `ps`, `sched` and `mem`

These three commands show the inside of the OS. Most experiments below use them, so it helps to know every column.

### 4.1 `ps`: the process table

Example with three background processes running:

```
PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT
  0  null          READY          0     0       0     1560     0       0
  1  shell         CURRENT       50    50   16384        2     0       0
  2  busy          READY         29     5    8192     1200     0       1
  3  busy          READY         29     5    8192      400     0       1
  4  busy          READY         30    30    8192     2400     0       1
```

| Column | Meaning |
|---|---|
| `PID` | Process id. It is also the slot number in the table (0–15). |
| `NAME` | Name given when the process was created. `bg` processes are called `busy`. |
| `STATE` | One of the 7 states below. |
| `PRIO` | Current priority. Aging can push it above `BASE` while the process waits. |
| `BASE` | The priority the process was created with, or set with `prio`. `PRIO` goes back to this value when the process gets the CPU. |
| `STACK` | Stack size in bytes. The shell has 16384, other processes 8192, and the null process uses the boot stack (0). |
| `CPU(ms)` | How many milliseconds the process has run on the CPU. |
| `MSGS` | Messages waiting in its mailbox (0–8). |
| `PARENT` | Pid of the process that created it. Everything you start from the shell has parent 1. |

**The 7 process states:**

| State | Meaning | How a process gets there |
|---|---|---|
| `FREE` | Empty slot that has never been used; not shown in `ps` | At boot, every slot except 0 and 1 |
| `CURRENT` | Running on the CPU right now | The scheduler picked it. When you type `ps`, this is always the shell. |
| `READY` | Wants the CPU and waits in the ready queue | Created, woken up, resumed, or preempted |
| `SUSPENDED` | Paused; never scheduled until resumed | `suspend <pid>` |
| `SLEEPING` | Waiting for a timer to run out | The process called `proc_sleep(ms)` |
| `WAITING` | Waiting for a message | The process called `msg_recv()` on an empty mailbox |
| `TERMINATED` | Finished or killed; memory already given back | `kill <pid>`, the process returned, or it crashed |

**What the example tells you:**

- The null process has 1560 ms of CPU, and that number stops growing once `busy` processes exist. The null process runs only when no other process is ready.
- The two `busy` processes with base 5 have `PRIO 29`. Aging raised them while they waited behind pid 4 (priority 30).
- The shell's CPU time is 2 ms, because it sleeps while you aren't typing.

### 4.2 `sched`: scheduler status

```
Running : pid 1 (shell)
Ready   : 3(p20) 2(p20) 0(p0) 4(p30)
Policy  : priority + round-robin, quantum 20 ms, aging ON
Uptime  : 7162 ms, context switches: 1433
```

- **Running**: the process on the CPU (the shell, because it is running this command).
- **Ready**: the ready queue in order, written as `pid(p<priority>)`. The queue is first-in first-out. The scheduler looks through it for the highest priority, and among equal priorities the one nearest the front wins. That is how round-robin happens.
- **Policy**: the current quantum and aging setting.
- **Uptime**: milliseconds since boot (1 timer tick = 1 ms).
- **Context switches**: how many times the CPU changed from one process to another. The number keeps growing even when idle: the shell wakes every 10 ms to check the keyboard, which is about 200 switches per second (shell → null → shell).

### 4.3 `mem`: memory status

At boot:

```
Memory pool : 7124 KB  (0x0010b000 - 0x00800000)
Free        : 7278592 bytes in 1 hole(s), largest 7278592 bytes
Heap used   : 0 bytes in 0 block(s)
Stack used  : 16384 bytes
Free holes  :
   0x0010b000  7278592 bytes
```

- **Memory pool**: the whole area the memory manager controls.
- **Free**: free bytes, how many separate free pieces ("holes") there are, and the biggest one. A request bigger than the largest hole fails even when the total free is enough.
- **Heap used**: bytes and blocks handed out by `kmalloc`, headers included.
- **Stack used**: stacks of all live processes. At boot only the shell exists, so 16384.
- **Free holes**: every hole's start address and size, sorted by address. When memory is freed next to a hole, the two are merged straight away. That is why everything goes back to a single hole once all memory is freed.

Heap blocks come from the **bottom** of the pool (around `0x0010b000`). Stacks are cut from the **top** (just under `0x00800000`). Keeping them apart avoids splitting the free space into small pieces.

---

## 5. Command reference

### `help`

Lists all commands.

```
kacchiOS> help
Commands:
  help                 show this list
  ps                   show the process table
  sched                show ready queue and scheduler settings
  mem                  show memory usage and free holes
  quantum [ms]         show or set the time quantum
  aging on|off         turn aging on or off
  bg [prio]            start a CPU-bound background process
  prio <pid> <prio>    change the priority of a process
  suspend <pid>        suspend a process
  resume <pid>         resume a suspended process
  kill <pid>           terminate a process
  send <pid> <number>  send a message to a process
  test <name>          run a demo: mem rr prio aging ipc states fault all
```

### `ps`, `sched`, `mem`

Show the process table, the scheduler and memory. See [section 4](#4-reading-the-output-of-ps-sched-and-mem).

### `quantum [ms]`

Shows or sets the time quantum: how long a process may run before another process of the **same** priority gets a turn. The range is 1–5000 ms.

```
kacchiOS> quantum
time quantum = 20 ms
kacchiOS> quantum 50
time quantum = 50 ms
kacchiOS> quantum 0
quantum must be 1..5000 ms
kacchiOS> quantum 9999
quantum must be 1..5000 ms
kacchiOS> quantum 20
time quantum = 20 ms
```

- **Small quantum** (for example 5): processes take turns more often, and the CPU spends more of its time switching.
- **Large quantum** (for example 1000): fewer switches, but each process waits longer for its turn.
- The quantum only matters between processes of equal priority. A higher-priority process that becomes ready takes the CPU at once, whatever the quantum is.

You can see the effect in [`test rr`](#test-rr-round-robin).

### `aging on|off`

Shows or changes aging. With aging on, every process waiting in the ready queue gains +1 priority every 100 ms (up to 100). When it finally gets the CPU, its priority drops back to its base value. This stops a high-priority process from starving a low-priority one forever.

```
kacchiOS> aging
aging is ON
kacchiOS> aging off
aging is OFF
kacchiOS> aging on
aging is ON
```

You can see the effect in [`test aging`](#test-aging) and in [experiment 7.6](#76-starve-the-shell-and-rescue-it).

### `bg [prio]`

Starts a background process called `busy` that uses the CPU forever (it repeats 10 ms of work in a loop). The default priority is 5; any value from 1 to 100 is allowed. It prints the new pid.

```
kacchiOS> bg
started 'busy' as pid 2 with priority 5
kacchiOS> bg 30
started 'busy' as pid 4 with priority 30
kacchiOS> bg 0
could not create process (prio must be 1..100)
kacchiOS> bg 101
could not create process (prio must be 1..100)
```

- The shell has priority 50. A `busy` process below 50 never gets in your way. The shell checks the keyboard every 10 ms and, being more important, takes the CPU back at once.
- A `busy` process above 50 can make the shell slow, or freeze it if aging is off. See [experiment 7.6](#76-starve-the-shell-and-rescue-it).
- `bg` processes never end on their own. Use `kill` to stop them.

### `prio <pid> <prio>`

Changes a process's base priority (1–100). It also works on the shell.

```
kacchiOS> prio 2 40
pid 2 priority 5 -> 40
kacchiOS> prio 2 500
priority must be 1..100
kacchiOS> prio 2
priority must be 1..100
kacchiOS> prio 1 99
pid 1 priority 50 -> 99
kacchiOS> prio 0 5
priority must be 1..100
```

The null process (pid 0) always keeps priority 0, so you cannot change it.

### `suspend <pid>` and `resume <pid>`

`suspend` pauses a process: it leaves the ready queue and is never scheduled until `resume` puts it back.

```
kacchiOS> suspend 4
suspend 4: ok
kacchiOS> suspend 4
suspend 4 failed
kacchiOS> resume 4
resume 4: ok
kacchiOS> resume 4
resume 4 failed
```

- Suspending a process that is already suspended fails, and so does resuming one that isn't suspended.
- `suspend 1` gives `the shell can't suspend itself`. If the shell were suspended, nothing could resume it.
- `suspend 0` fails: the null process must always be able to run.
- A suspended process keeps its memory. Its `CPU(ms)` value stays the same while it is suspended.

### `kill <pid>`

Ends a process and gives back all its memory: its stack, any heap blocks it forgot to free, and its mailbox.

```
kacchiOS> kill 4
[kernel] pid 4 (busy) terminated: stack 8192 B + 0 heap block(s) 0 B released
kill 4: ok
kacchiOS> kill 4
no such process: 4
kacchiOS> kill 1
the shell can't kill itself
kacchiOS> kill 0
the null process can't be killed
kacchiOS> kill 9
no such process: 9
kacchiOS> kill
usage: kill <pid>
```

- The `[kernel]` line comes from the kernel. It tells you exactly how much memory went back.
- You can kill a process in any state: ready, sleeping, waiting or suspended.
- After the kill, `ps` still lists the process as `TERMINATED` until a new process reuses the slot. Commands treat it as gone ("no such process").
- When a process ends, the kernel sends its parent a message (the exit notice), unless the parent is the one who killed it. That is why the shell's `MSGS` column sometimes shows 1 after a demo.

### `send <pid> <number>`

Puts a number into a process's mailbox. The mailbox holds 8 messages.

```
kacchiOS> send 2 42
send to 2: ok
kacchiOS> send 2 7
send to 2: ok
kacchiOS> ps
PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT
  ...
  2  busy          READY         40    40    8192    11510     2       1
```

- Sending never blocks the sender. If the mailbox is full, `send` fails at once (see [experiment 7.4](#74-fill-a-mailbox)).
- A `busy` process never reads its mailbox, so messages pile up there. A process waiting in `msg_recv()` wakes up as soon as a message arrives (see [`test ipc`](#test-ipc)).
- You can even send to the shell (`send 1 5`). Its `MSGS` goes to 1.

### `test <name>`

Runs one of the built-in demos in [section 6](#6-built-in-demos-test-). While a demo runs, the shell waits for it to finish, so the prompt only comes back after `== test finished ==`.

```
kacchiOS> test xyz
usage: test mem|rr|prio|aging|ipc|states|fault|all
```

---

## 6. Built-in demos (`test ...`)

Each demo starts its own processes, prints what happens and cleans up after itself. `test all` runs `mem`, `states`, `rr`, `prio`, `ipc` and `aging` in a row. `fault` is left out, so run it separately.

### `test mem`

**Shows:** stack allocation, best-fit heap allocation, freeing with merging, error checks, and cleanup when a process exits without freeing its memory.

```
== Memory manager test (pid 2) ==
1) Stack allocation: my stack is 8192 bytes at 0x007fa000 - 0x007fc000
2) Heap allocation (best fit)
   before:                    holes=1  free=7270400 B  heap used=0 B
   a=kmalloc(100) -> 0x0010b010
   b=kmalloc(200) -> 0x0010b088
   c=kmalloc(300) -> 0x0010b160
   wrote into a: "hello from the heap"
   after 3 allocations:       holes=1  free=7269744 B  heap used=656 B
3) Heap deallocation + coalescing
   kfree(a):                  holes=2  free=7269864 B  heap used=536 B
   kfree(c) merges with rest: holes=2  free=7270184 B  heap used=216 B
   kfree(b) merges a+b+c:     holes=1  free=7270400 B  heap used=0 B
4) Best fit picks the smallest hole that fits
   holes of 416 B (old big1 0x0010b010) and 136 B (old small 0x0010b1d0)
   kmalloc(100) -> 0x0010b1d0  (reused the SMALL hole: best fit)
5) Error checks
   kfree(d) again   -> ERR (double free caught)
   kmalloc(64 MB)   -> NULL (not enough memory)
6) Leaving 2 blocks allocated on purpose and exiting...
[kernel] pid 2 (memtest) terminated: stack 8192 B + 2 heap block(s) 224 B released
After the process ended:
                              holes=1  free=7278592 B  heap used=0 B
== test finished ==
```

**How to read it:**

1. The test process's stack was cut from the **top** of memory (`0x007fa000`–`0x007fc000`).
2. Heap blocks come from the **bottom**. Each block has a 16-byte header in front of it, and sizes are rounded up to a multiple of 8. So `a` starts at `0x0010b000 + 16 = 0x0010b010`. `a` takes 104 + 16 = 120 bytes (`0x78`), so `b` starts at `0x0010b010 + 0x78 = 0x0010b088`. The 656 bytes of heap used are 120 + 216 + 320.
3. Freeing `a` makes a second hole, because `b` sits between it and the rest of the free space. Freeing `c` joins it to the big free area. Freeing `b` then joins everything back into **one** hole. This merging is called coalescing.
4. Two holes exist, of 416 and 136 bytes. A 100-byte request is placed in the **smaller** hole that fits. That is best fit: it keeps the big hole for big requests.
5. Freeing the same block twice is caught and returns `ERR` instead of corrupting memory. Asking for more memory than exists returns `NULL`.
6. The process exits while still holding 2 blocks. The kernel frees them anyway (`2 heap block(s) 224 B released`), along with its stack. Free memory ends 8192 bytes higher than "before", because the test's own stack is gone too.

### `test states`

**Shows:** one process in each state at the same moment, and that `kill` works from every state.

```
== Process states test ==
[kernel] pid 6 (short) terminated: stack 8192 B + 0 heap block(s) 0 B released
PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT
  0  null          READY          0     0       0     3960     0       0
  1  shell         CURRENT       50    50   16384        1     1       0
  2  sleeper       SLEEPING      20    20    8192        0     0       1
  3  receiver      WAITING       20    20    8192        0     0       1
  4  spinner       READY          5     5    8192      100     0       1
  5  victim        SUSPENDED      5     5    8192        0     0       1
  6  short         TERMINATED    20    20    8192        0     0       1

Killing the test processes...
[kernel] pid 2 (sleeper) terminated: stack 8192 B + 0 heap block(s) 0 B released
[kernel] pid 3 (receiver) terminated: stack 8192 B + 0 heap block(s) 0 B released
[kernel] pid 4 (spinner) terminated: stack 8192 B + 0 heap block(s) 0 B released
[kernel] pid 5 (victim) terminated: stack 8192 B + 0 heap block(s) 0 B released
```

| Process | What it does | State |
|---|---|---|
| `shell` | Printing this table | CURRENT |
| `sleeper` | Sleeps 1000 ms in a loop | SLEEPING |
| `receiver` | Waits for a message that never comes | WAITING |
| `spinner` | Uses the CPU but has a lower priority than the shell | READY |
| `victim` | Was suspended by the test | SUSPENDED |
| `short` | Returned immediately, so it already ended | TERMINATED |

The shell's `MSGS` is 1 because `short` sent its exit notice to its parent, the shell. After the kills, `ps` shows all of them as `TERMINATED`.

### `test rr` (round-robin)

**Shows:** processes with the same priority take turns, and the quantum decides how long each turn lasts.

With the default 20 ms quantum:

```
== Round-robin test: A, B, C have the SAME priority (20) ==
   Each needs 4 x 30 ms of CPU; quantum is 20 ms.
   [A] step 1/4   t=1631 ms
   [B] step 1/4   t=1651 ms
   [C] step 1/4   t=1671 ms
   [A] step 2/4   t=1741 ms
   [B] step 2/4   t=1761 ms
   [C] step 2/4   t=1781 ms
   ...
```

A, B and C alternate. Each step needs 30 ms of CPU, but a turn lasts only 20 ms, so nobody can do two steps in a row.

Now type `quantum 100` and run `test rr` again:

```
   Each needs 4 x 30 ms of CPU; quantum is 100 ms.
   [A] step 1/4   t=4791 ms
   [A] step 2/4   t=4821 ms
   [A] step 3/4   t=4851 ms
   [B] step 1/4   t=4891 ms
   [B] step 2/4   t=4921 ms
   [B] step 3/4   t=4951 ms
   [C] step 1/4   t=4991 ms
   ...
```

Now each process does 3 steps (90 ms) in one turn before the 100 ms quantum runs out. Type `quantum 20` afterwards to go back to the default.

### `test prio`

**Shows:** a higher priority always runs first, whatever order the processes were created in.

```
== Priority test: L=10, M=20, H=30 (created in that order) ==
   [H] started (priority 30)
   [H] step 1/3
   [H] step 2/3
   [H] step 3/3
[kernel] pid 4 (high) terminated: ...
   [M] started (priority 20)
   ...
[kernel] pid 3 (medium) terminated: ...
   [L] started (priority 10)
   ...
```

L was created first, but it does not even start until H and M have finished. The shell (priority 50) creates all three before any of them run, then waits. After that the scheduler always picks the highest priority in the ready queue.

### `test ipc`

**Shows:** two processes talking through mailboxes. The consumer waits (state `WAITING`) until a message arrives.

```
== IPC test: producer sends numbers, consumer replies with square ==
   [producer] sending 2
   [consumer] got 2 from pid 3, replying 4
   [producer] reply = 4
   [producer] sending 3
   [consumer] got 3 from pid 3, replying 9
   [producer] reply = 9
   ...
   [producer] reply = 25
```

Each message carries the sender's pid (`from pid 3`), so the consumer knows where to send the reply. Between messages both processes block in `msg_recv()` and use no CPU.

### `test aging`

**Shows:** a low-priority process still gets CPU time while a higher-priority process is busy, but only with aging on.

With aging on (the default):

```
== Aging test: HOG (prio 25) needs 3000 ms, low (prio 15) waits ==
   Aging is ON (+1 priority every 100 ms of waiting)
   [HOG] worked 500 ms
   [low] got the CPU! step 1/4  t=11321 ms
   [HOG] worked 1000 ms
   [HOG] worked 1500 ms
   [low] got the CPU! step 2/4  t=12311 ms
   ...
   [low] got the CPU! step 4/4  t=13311 ms
[kernel] pid 3 (low) terminated: ...
   [HOG] worked 3000 ms
```

`low` starts at 15 and gains +1 every 100 ms while it waits. After about a second it passes HOG's 25 and gets a turn. It then drops back to 15 and climbs again, so it runs about once a second and finishes **before** HOG.

Now type `aging off` and run `test aging` again:

```
   Aging is OFF (+1 priority every 100 ms of waiting)
   [HOG] worked 500 ms
   [HOG] worked 1000 ms
   ...
   [HOG] worked 3000 ms
[kernel] pid 2 (hog) terminated: ...
   [low] got the CPU! step 1/4  t=19791 ms
   ...
```

Now `low` gets nothing until HOG is completely finished. That is **starvation**: if HOG never ended, `low` would never run. Type `aging on` afterwards.

### `test fault`

**Shows:** a process that crashes is killed on its own; the rest of the OS keeps running.

```
== Exception test: a process crashes, the OS keeps running ==
   [faulty] about to execute an invalid instruction...

*** invalid opcode (vector 6) in pid 2 (faulty)
[kernel] pid 2 (faulty) terminated: stack 8192 B + 0 heap block(s) 0 B released
== test finished ==
kacchiOS>
```

The process runs an instruction the CPU doesn't know (`ud2`). The CPU raises exception 6. The kernel's handler prints which process caused it, kills only that process and frees its memory. The line `this line is never printed` really never appears, and you get the prompt back. Run `ps` and `mem` afterwards to confirm that nothing leaked.

### `test all`

Runs `mem`, `states`, `rr`, `prio`, `ipc` and `aging` one after another, with the current quantum and aging settings. It is a quick check that everything works before a demo or viva.

---

## 7. Hands-on experiments

These go beyond the demos. Type the commands yourself and compare with the results shown.

### 7.1 A process from birth to death

```
kacchiOS> bg
started 'busy' as pid 2 with priority 5
kacchiOS> ps                  → pid 2 is READY, CPU(ms) growing
kacchiOS> suspend 2
suspend 2: ok
kacchiOS> ps                  → pid 2 is SUSPENDED, CPU(ms) frozen
kacchiOS> resume 2
resume 2: ok
kacchiOS> kill 2
[kernel] pid 2 (busy) terminated: stack 8192 B + 0 heap block(s) 0 B released
kill 2: ok
kacchiOS> ps                  → pid 2 is TERMINATED
kacchiOS> mem                 → Stack used is back to 16384
```

**What you learn:** the states READY → SUSPENDED → READY → TERMINATED, and that killing a process gives its stack back.

### 7.2 Watch aging raise priorities

```
kacchiOS> bg
kacchiOS> bg
kacchiOS> bg 30
kacchiOS> ps
  2  busy          READY         29     5    8192     1200     0       1
  3  busy          READY         29     5    8192      400     0       1
  4  busy          READY         30    30    8192     2400     0       1
```

Pids 2 and 3 have base priority 5, but their `PRIO` climbs while they wait behind pid 4 (30). One `ps` showed 13, the next one 2 seconds later showed 29. When a process passes 30 it gets a short turn, drops back to 5 and starts climbing again. So it still gets a little CPU time every few seconds, and its `CPU(ms)` creeps up slowly over a few `ps` runs.

Then run `aging off` and `ps` a few times, a few seconds apart:

```
kacchiOS> aging off
kacchiOS> ps
  2  busy          READY         20     5    8192     1210     0       1
  3  busy          READY         20     5    8192      410     0       1
  4  busy          READY         30    30    8192     4790     0       1
kacchiOS> ps
  2  busy          READY         20     5    8192     1210     0       1
  3  busy          READY         20     5    8192      410     0       1
  4  busy          READY         30    30    8192     6390     0       1
```

`PRIO` stops changing and stays at whatever value aging had reached (20 here). It only goes back to 5 when the process gets the CPU, which now never happens. Pid 4 always wins, so pids 2 and 3 are frozen at 1210 and 410 ms. That is starvation. Run `aging on`, then `kill 2`, `kill 3` and `kill 4` when you're done.

### 7.3 Change priority while processes run

```
kacchiOS> bg
kacchiOS> bg
kacchiOS> prio 2 40
pid 2 priority 5 -> 40
kacchiOS> ps                  → pid 2 now gets most of the CPU time
```

Run `ps` twice, a few seconds apart, and compare `CPU(ms)`. Pid 2's value grows much faster than pid 3's.

### 7.4 Fill a mailbox

```
kacchiOS> bg
started 'busy' as pid 2 with priority 5
kacchiOS> send 2 1
send to 2: ok
   ... (send 2 2 up to send 2 8, all ok)
kacchiOS> send 2 9
send to 2 failed
kacchiOS> ps
  2  busy          READY          5     5    8192     7990     8       1
```

**What you learn:** a mailbox holds 8 messages. The 9th send fails at once instead of blocking, so a sender can never get stuck. `kill 2` empties the mailbox along with everything else.

### 7.5 Fill the process table

The table has 16 slots. Pid 0 is the null process and pid 1 is the shell, which leaves 14 for you.

```
kacchiOS> bg                 → pid 2
   ... (13 more times)
kacchiOS> bg                 → pid 15
kacchiOS> bg
could not create process (prio must be 1..100)
kacchiOS> kill 15
kacchiOS> bg
started 'busy' as pid 15 with priority 5
```

The 15th `bg` fails because the table is full. The message mentions priority, but the real cause here is the full table (see [section 9](#9-things-that-may-surprise-you)). After `kill 15` the slot is free again and the next process reuses pid 15. With 14 `busy` processes at priority 5, the shell still answers at once, because it has priority 50.

### 7.6 Starve the shell, and rescue it

**Warning:** this freezes the shell. You will have to quit with Ctrl+C.

```
kacchiOS> aging off
aging is OFF
kacchiOS> bg 60
```

Nothing more appears, and the shell no longer answers. The new process (priority 60) beats the shell (50), uses the CPU forever and never sleeps. With aging off, the shell's priority never rises, so it never runs again. Press **Ctrl+C** and start over.

**With aging on** (the default), the same `bg 60` does not freeze the shell. The shell's priority climbs while it waits, so it still gets turns, though it can feel slower. You can then `kill` the process.

**The other fix** is to raise the shell's priority first:

```
kacchiOS> prio 1 99
pid 1 priority 50 -> 99
kacchiOS> aging off
aging is OFF
kacchiOS> bg 60
started 'busy' as pid 2 with priority 60
kacchiOS> ps
  1  shell         CURRENT       99    99   16384        1     0       0
  2  busy          READY         60    60    8192     1600     0       1
kacchiOS> kill 2
```

**What you learn:** why aging exists, and why an interactive process (the shell) should have a high priority.

### 7.7 Count context switches

```
kacchiOS> sched
Uptime  : 8801 ms, context switches: 1761
kacchiOS> sched
Uptime  : 9601 ms, context switches: 1921
```

160 switches in 800 ms, about 200 per second, with nothing running except the shell. Every 10 ms the shell wakes up to check the keyboard (null → shell) and goes back to sleep (shell → null).

Now start two `bg` processes and set a small quantum:

```
kacchiOS> bg
kacchiOS> bg
kacchiOS> quantum 5
kacchiOS> sched
Uptime  : 5581 ms, context switches: 1198
kacchiOS> sched
Uptime  : 6381 ms, context switches: 1438
```

240 switches in 800 ms, about 300 per second. On top of the shell's wake-ups, the two `busy` processes now also take turns with each other every 5 ms. Type `quantum 20` and kill both when you're done.

### 7.8 Check that a crash leaks nothing

```
kacchiOS> mem                 → note "Free" and "Stack used"
kacchiOS> test fault
kacchiOS> mem                 → the same numbers as before
kacchiOS> ps                  → the shell is still CURRENT; faulty is TERMINATED
```

---

## 8. Limits

| Limit | Value | What happens past it |
|---|---|---|
| Processes | 16 slots: null, shell and 14 of yours | `bg` fails |
| Priority | 1–100 (null process is fixed at 0) | `bg` / `prio` print an error |
| Time quantum | 1–5000 ms (default 20) | `quantum must be 1..5000 ms` |
| Aging | +1 every 100 ms of waiting, up to 100 | — |
| Mailbox | 8 messages per process | `send ... failed` |
| Memory pool | 7124 KB (`0x0010b000`–`0x00800000`) | `kmalloc` returns `NULL` |
| Stack | 8192 bytes per process, 16384 for the shell | — |
| Heap block | 16-byte header, sizes rounded up to 8 | — |
| Timer | 1000 Hz (1 tick = 1 ms) | — |
| Shell line | 127 characters, first 4 words | Extra input is ignored |

---

## 9. Things that may surprise you

- **`could not create process (prio must be 1..100)` when the table is full.** The shell prints the same message for every failure of `bg`, including a full process table. If the priority is valid, the table is full: kill something first.
- **`TERMINATED` rows stay in `ps`.** A finished process keeps its row until a new process reuses the slot. Its memory has already been freed, and commands treat it as gone (`no such process`).
- **`suspend 0` just says `failed`.** The null process must always be ready, so it cannot be suspended.
- **The shell's `MSGS` is sometimes 1.** It's an exit notice from a child process that ended. It does no harm.
- **The switch count grows while you do nothing.** That is the shell waking every 10 ms to check the keyboard ([experiment 7.7](#77-count-context-switches)).
- **A demo's times (`t=... ms`) differ on each run.** They depend on how long the system has been up. Compare the gaps between lines, not the exact numbers.

---

## 10. Cheat sheet

| I want to... | Type |
|---|---|
| See all commands | `help` |
| See all processes | `ps` |
| See the ready queue and settings | `sched` |
| See memory | `mem` |
| Start a busy process | `bg` or `bg <prio>` |
| Change a priority | `prio <pid> <prio>` |
| Pause / unpause | `suspend <pid>` / `resume <pid>` |
| End a process | `kill <pid>` |
| Send a message | `send <pid> <number>` |
| Change the time slice | `quantum <ms>` |
| Turn aging on or off | `aging on` / `aging off` |
| Run every demo | `test all` |
| Show a crash being handled | `test fault` |
| Quit | Ctrl+C |
