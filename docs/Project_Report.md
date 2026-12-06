# kacchiOS: A Memory Manager, Process Manager and Scheduler for a Bare-Metal x86 Kernel

Project Report

Course: CSE 3202 Operating Systems Sessional\
Department: Computer Science & Engineering, Rajshahi University of Engineering & Technology (RUET)\
Team: Series_XX_Section_X_Group_XX\
Submitted to: Md. Farhan Shakib, Course Teacher, CSE 3202\
Repository: <https://github.com/mirzawajihali/operating-system>\
Date of submission: ____________

| # | Name | Roll |
|---|------|------|
| 1 | ______________________ | __________ |
| 2 | ______________________ | __________ |
| 3 | ______________________ | __________ |
| 4 | ______________________ | __________ |
| 5 | ______________________ | __________ |
| 6 | ______________________ | __________ |

## Abstract

kacchiOS is a small operating system for 32-bit x86 computers. The starter kernel given in the course could boot, print to the serial port and run one process that echoed the keyboard. In this project we extended it into a small multitasking operating system. We added a memory manager with best-fit heap allocation, separate stack allocation, merging of free blocks and automatic clean-up when a process ends. We added a process manager with a 16-entry process table, seven process states, and functions to create, suspend, resume, put to sleep and terminate processes. We added a preemptive scheduler that uses priorities, shares the CPU round-robin between processes of equal priority, has a configurable time quantum and uses aging to stop starvation. To support these parts we also wrote timer interrupts at 1000 Hz, a context switch in assembly, mailbox message passing between processes, CPU exception handling and an interactive shell with built-in demonstrations. Every feature was tested in the QEMU emulator, and all 21 test cases in this report passed.

## 1. Introduction

### 1.1 Background

An operating system shares one computer between many programs. It has to decide which program uses the CPU, give memory to programs and take it back, and keep programs from disturbing each other. In the theory course we studied these ideas through the Xinu operating system [1]. In this sessional course we had to put them into a real kernel that runs on (emulated) hardware.

The course provided the starter kernel kacchiOS. It already had:

- a Multiboot header, so QEMU (or GRUB) can load it;
- a driver for the COM1 serial port;
- a few string functions;
- a single null process that read characters and echoed them back.

There was no memory management, no process table, no scheduler and no interrupts.

### 1.2 Objectives

The project had three required parts:

1. Memory manager: stack and heap allocation, and their deallocation.
2. Process manager: a process table, process creation, state transitions, termination and utility functions.
3. Scheduler: a clear scheduling policy and a context switch, with a configurable time quantum.

Bonus items were optimized memory allocation, more process states, inter-process communication (IPC) and aging. We completed all required and bonus items (Section 11).

### 1.3 What we added to the starter code

Table 1. Starter code and the work added in this project.

| Area | In the starter kernel | Added in this project |
|---|---|---|
| Boot | Multiboot header, boot stack, jump to `kmain` | Moved to `src/`, otherwise unchanged |
| Output | Serial port driver | `kprintf` with `%d %u %x %p %s %c`, width and padding; a non-blocking key check |
| Memory | Nothing | Heap (`kmalloc`/`kfree`), stacks, hole merging, clean-up on exit |
| Processes | One echo loop in `kmain` | Process table, 7 states, create, kill, suspend, resume, sleep, yield |
| Scheduling | Nothing | Priority + round-robin, time quantum, aging, context switch |
| IPC | Nothing | Mailbox with 8 messages per process |
| Interrupts | Nothing (interrupts never enabled) | GDT, IDT, PIC remapping, 1000 Hz PIT timer, exception handler |
| User interface | Echo of typed characters | Shell with 13 commands and 7 demonstrations |

### 1.4 Organisation of this report

Section 2 lists the tools we used. Section 3 gives the overall design. Sections 4 to 8 describe the memory manager, the process manager, the scheduler, IPC and interrupts. Section 9 covers the shell, and Section 10 the tests and their results. Section 11 maps the work to the marking checklist, Section 12 explains how the team worked, and Sections 13 and 14 discuss the limitations and conclude.

## 2. Development Environment and Tools

Table 2. Tools used in the project.

| Tool | Version | Use |
|---|---|---|
| C (GNU C11) | — | Kernel code, compiled freestanding (no C library) |
| GNU assembler (AT&T syntax) | — | Boot code, context switch, interrupt entry points |
| `i686-elf-gcc` cross compiler | 16.2.0 | Compiling on macOS (Linux and Windows/WSL use `gcc -m32`) |
| GNU `ld` (`i686-elf-ld`) | 2.47 | Linking with the linker script `link.ld` |
| QEMU (`qemu-system-i386`) | 11.1.3 | Running and testing the kernel |
| GNU Make | 3.81 | Build (`make`, `make run`, `make debug`, `make clean`) |
| Git and GitHub | — | Version control and team work |

The kernel is compiled with `-ffreestanding -nostdinc -fno-builtin -fno-stack-protector -fno-pie`, so it uses no code from a host operating system. The whole system is 2430 lines of C, assembly, linker script and Makefile.

## 3. System Design

### 3.1 Architecture

Figure 1 shows the main parts of kacchiOS and how they use each other. All code runs in kernel mode (ring 0) in one address space, as in Xinu. A "process" is a function with its own stack, its own saved registers and its own entry in the process table.

```mermaid
flowchart TB
    subgraph L1["Processes"]
        SH["Shell<br/>pid 1, priority 50"]
        DP["Demo processes<br/>tests.c"]
        BG["Background processes<br/>bg command"]
    end
    subgraph L2["Kernel services"]
        PM["Process manager<br/>process.c"]
        MM["Memory manager<br/>memory.c"]
        IPC["Message passing<br/>ipc.c"]
    end
    subgraph L3["CPU management"]
        SC["Scheduler<br/>scheduler.c"]
        CS["Context switch<br/>ctxsw.S"]
    end
    subgraph L4["Interrupts and devices"]
        INT["GDT, IDT, PIC, PIT<br/>interrupt.c, isr.S"]
        SER["Serial console<br/>serial.c, kprintf.c"]
    end
    HW["x86 hardware emulated by QEMU"]
    L1 --> PM
    L1 --> MM
    L1 --> IPC
    L1 --> SER
    PM --> MM
    PM --> SC
    IPC --> SC
    SC --> CS
    INT -->|"timer tick every 1 ms"| SC
    L4 --> HW
```

Figure 1. Architecture of kacchiOS.

Table 3. Source files.

| File | Lines | Purpose |
|---|---|---|
| `boot.S`, `link.ld` | 61 | Multiboot header, boot stack; kernel placed at 1 MB (starter code) |
| `kernel.c` | 44 | `kmain`: starts every part, creates the shell, then becomes the null process |
| `memory.c`, `memory.h` | 359 | Memory manager |
| `process.c`, `process.h` | 450 | Process manager |
| `scheduler.c`, `scheduler.h` | 255 | Scheduler |
| `ctxsw.S` | 46 | Context switch |
| `ipc.c`, `ipc.h` | 111 | Mailbox message passing |
| `interrupt.c`, `interrupt.h`, `isr.S` | 234 | GDT, IDT, PIC, PIT, interrupt and exception entry |
| `shell.c`, `shell.h` | 173 | Command shell |
| `tests.c`, `tests.h` | 288 | Demonstration programs |
| `kprintf.c`, `serial.c`, `string.c`, `io.h`, `types.h` and headers | 358 | Output, serial driver, string functions, port I/O, types |
| `Makefile` | 51 | Build rules |

### 3.2 Boot sequence

QEMU loads the kernel at 1 MB and jumps to `boot.S`, which sets up a stack and calls `kmain`. Figure 2 shows what happens next. The code that runs `kmain` becomes process 0, the null process. As soon as the shell is created, the scheduler switches to it, because the shell has a higher priority than the null process.

```mermaid
sequenceDiagram
    participant Q as QEMU
    participant B as boot.S
    participant K as kmain (pid 0)
    participant SH as Shell (pid 1)
    Q->>B: load at 1 MB
    B->>K: call kmain()
    Note over K: serial, GDT, IDT, PIC,<br/>memory, process table,<br/>scheduler, 1 ms timer
    K->>SH: proc_create()
    Note over SH: priority 50 beats 0:<br/>ctxsw() to the shell
    SH-->>K: when nothing is ready
    Note over K: null loop: hlt
```

Figure 2. Boot sequence.

### 3.3 Protecting shared data

The process table, the ready queue and the free-memory list are shared by all processes and by the timer interrupt. If the timer switched processes while one of these lists was half updated, the list could break. Every kernel function that changes shared data therefore runs with interrupts disabled. It calls `irq_disable()`, which saves the old EFLAGS and executes `cli`, and at the end it calls `irq_restore()`, which puts back the saved flags. Because the old state is restored instead of always enabling interrupts, these calls can be nested: `proc_create()` can call `stack_alloc()`, and both protect themselves.

## 4. Memory Manager

### 4.1 Requirements

The memory manager has to:

- give each new process a stack and take it back when the process ends;
- give processes heap memory on request (`kmalloc`) and take it back (`kfree`);
- avoid wasting memory (fragmentation) and detect wrong use, such as freeing a block twice.

### 4.2 Memory layout

kacchiOS uses the memory between the end of the kernel image and 8 MB as one pool (Figure 3). The linker script defines the symbol `__kernel_end`; the pool starts there, rounded up to 8 bytes. In the current build the pool runs from `0x0010b000` to `0x00800000`, which is 7124 KB.

Heap blocks are taken from the low end of the pool and stacks from the high end. Small heap blocks are created and freed often, while stacks are large and live as long as their process. Keeping the two apart stops small heap blocks from cutting the free space between stacks into pieces.

```mermaid
flowchart LR
    K["Kernel code and data<br/>0x00100000 to 0x0010b000"] --- H["Heap blocks<br/>kmalloc, grow upward"] --- F["Free holes"] --- S["Process stacks<br/>stack_alloc, grow downward<br/>up to 0x00800000"]
```

Figure 3. Memory layout. Addresses increase from left to right.

### 4.3 Data structures

Free memory is kept as a singly linked list of holes, sorted by address. The list needs no extra memory: the header of each hole (its size and a pointer to the next hole) is stored in the first 8 bytes of the hole itself.

Every heap block starts with a 16-byte header (Figure 4):

- `size`: the size of the whole block, header included;
- `owner`: the pid of the process that allocated the block;
- `magic`: the value `0x4B414348` ("KACH") while the block is allocated;
- `next`: a link in the list of all allocated blocks (the used list).

The `owner` field and the used list let the kernel find every block of a process when it terminates. The `magic` value lets `kfree` reject a pointer that does not point to a live block.

```mermaid
classDiagram
    class MemoryManager {
        hole_list : hole pointer
        used_list : heap_header pointer
        pool_start : uint32_t
        pool_end : uint32_t
        heap_used : uint32_t
        stack_used : uint32_t
        +kmalloc(size) void pointer
        +kfree(ptr) int
        +stack_alloc(size) void pointer
        +stack_free(base, size) int
        +mem_free_owner(pid, bytes) int
        +mem_print() void
    }
    class hole {
        size : uint32_t
        next : hole pointer
    }
    class heap_header {
        size : uint32_t
        owner : int32_t
        magic : uint32_t
        next : heap_header pointer
    }
    MemoryManager --> "0..*" hole : free list sorted by address
    MemoryManager --> "0..*" heap_header : used list
```

Figure 4. Data structures of the memory manager (UML class diagram).

### 4.4 Heap allocation: `kmalloc`

`kmalloc` uses the best-fit strategy (Figure 5). It adds the 16-byte header to the requested size and rounds the result up to a multiple of 8. It then scans the whole hole list and remembers the smallest hole that is big enough, stopping early if it finds an exact fit. A request for 0 bytes simply returns `NULL`. The block is cut from the front of that hole. If the piece left over would be smaller than 32 bytes, the whole hole is given out instead, because such a small hole could never be used and would only make the list longer.

```mermaid
flowchart TD
    A(["kmalloc(size)"]) --> C["need = round_up(size + 16)"]
    C --> D["best fit: smallest hole<br/>with size ≥ need"]
    D --> E{"hole found?"}
    E -->|no| R1(["return NULL"])
    E -->|yes| F{"leftover ≥ 32 bytes?"}
    F -->|yes| G["split: block from the front,<br/>rest stays a hole"]
    F -->|no| H["use the whole hole"]
    G --> I["write header,<br/>add to used list"]
    H --> I
    I --> R2(["return address after header"])
```

Figure 5. Heap allocation with best fit.

Worked example. The memory test allocates 100, 200 and 300 bytes from an empty heap. 100 + 16 = 116 is rounded to 120 bytes (`0x78`), so block `a` starts at `0x0010b000` and the caller gets `0x0010b010`, just after the header. Block `b` starts 120 bytes later, so the caller gets `0x0010b088`. The output of `test mem` shows exactly these addresses (Section 10.3). The heap then holds 120 + 216 + 320 = 656 bytes.

### 4.5 Heap deallocation and merging of holes

`kfree` first checks that the header lies inside the pool and that its magic value is correct. It then removes the block from the used list, clears the magic value and returns the memory with `release_region` (Figure 6).

`release_region` walks the sorted hole list to find the holes just before and just after the freed region. If the region overlaps either of them, the memory was already free, so it returns an error. Otherwise it inserts the region as a new hole and merges it with the next hole and with the previous hole when they touch. After merging, freed memory always forms the largest possible holes, so the pool returns to a single hole when everything is freed.

```mermaid
flowchart TD
    A(["kfree(ptr)"]) --> B{"valid block?<br/>in pool, magic,<br/>on used list"}
    B -->|no| E1(["return ERR"])
    B -->|yes| D["unlink from used list,<br/>clear magic"]
    D --> G["release_region(): find the<br/>previous and next hole"]
    G --> H{"overlaps a hole?"}
    H -->|yes| E2(["ERR: already free"])
    H -->|no| I["insert as a new hole"]
    I --> J["merge with the next hole<br/>if they touch"]
    J --> M["merge into the previous hole<br/>if they touch"]
    M --> R(["return OK"])
```

Figure 6. Heap deallocation and merging (coalescing) of holes.

Table 4. Merging during `test mem` (output in Section 10.3).

| Step | Holes | Free bytes | Explanation |
|---|---|---|---|
| after `a`, `b`, `c` allocated | 1 | 7 269 744 | One large hole above `c` |
| `kfree(a)` | 2 | 7 269 864 | `a` becomes a hole, but `b` separates it from the large hole |
| `kfree(c)` | 2 | 7 270 184 | `c` merges with the large hole above it |
| `kfree(b)` | 1 | 7 270 400 | `b` touches both holes, so all three merge into one |

### 4.6 Stack allocation and deallocation

`stack_alloc` looks for the hole with the highest address that is big enough and cuts the stack from the top end of that hole. If the hole is exactly the size of the stack, the whole hole is removed from the list. The size is at least 1 KB and is rounded up to a multiple of 8. A normal process gets 8 KB and the shell gets 16 KB. `stack_alloc` returns the lowest address of the block. The process's stack pointer starts at the highest address, because the x86 stack grows downward.

`proc_create` writes the value `0xC0FFEE11` (`STACK_MAGIC`) at the bottom of each stack. Every time the scheduler switches away from a process, it checks this value, and if a process has overwritten it, prints a stack-overflow warning.

`stack_free` gives the stack back through the same `release_region` function, so stacks are merged with their neighbours in exactly the same way.

### 4.7 Clean-up when a process ends

A process may end without freeing its heap memory. When a process terminates, `proc_kill` calls `mem_free_owner(pid)`. It walks the used list and frees every block whose owner is that pid. The process's stack is freed as well, so a process can never leak memory after it has ended. `test mem` shows this: the test process leaves two blocks allocated on purpose, and the kernel reports `2 heap block(s) 224 B released`.

### 4.8 Why the allocation is "optimized"

- Best fit leaves the smallest possible leftover and keeps large holes for large requests.
- Coalescing joins neighbouring holes as soon as memory is freed.
- Separate ends for heap blocks and stacks reduce fragmentation.
- No tiny holes: a leftover under 32 bytes is given to the caller instead of being kept.
- Safety checks: wrong pointers and double frees are detected with the magic value and the overlap check.
- Automatic clean-up of every block and stack of a terminated process.

Table 5. Time complexity (h = number of holes, u = number of allocated heap blocks).

| Operation | Cost |
|---|---|
| `kmalloc` | O(h) |
| `kfree` | O(u + h) |
| `stack_alloc` | O(h) |
| `stack_free` | O(h) |
| `mem_free_owner` | O(u · h) in the worst case |

## 5. Process Manager

### 5.1 Process table

The process table is an array of 16 process control blocks (PCBs), `proc_table[16]`. A process's pid is its index in this table, so a PCB is found in constant time. Pid 0 is reserved for the null process. Figure 7 shows the PCB, and Table 6 explains the fields.

```mermaid
classDiagram
    class pcb {
        pid : int
        state : int
        name : char x 16
        parent : int
        base_prio : int
        prio : int
        saved_sp : uint32_t pointer
        stack_base : void pointer
        stack_size : uint32_t
        entry : function pointer
        arg : int
        slice_left : uint32_t
        wake_tick : uint32_t
        cpu_ticks : uint32_t
        start_tick : uint32_t
        next : int
        mbox_head : int
        mbox_count : int
    }
    class message {
        from : int
        value : int
    }
    class proc_state {
        <<enumeration>>
        P_FREE
        P_CURRENT
        P_READY
        P_SUSPENDED
        P_SLEEPING
        P_WAITING
        P_TERMINATED
    }
    pcb "1" *-- "8" message : mailbox
    pcb --> proc_state : state
```

Figure 7. The process control block (UML class diagram).

Table 6. Fields of the PCB.

| Field | Meaning |
|---|---|
| `pid`, `name`, `parent` | Identity of the process; `parent` receives the exit notice |
| `state` | One of the seven states in Section 5.2 |
| `base_prio`, `prio` | Priority given by the user, and effective priority (base plus aging) |
| `saved_sp` | Stack pointer saved by the context switch |
| `stack_base`, `stack_size` | The process's stack block |
| `entry`, `arg` | The function the process runs and its argument |
| `slice_left` | Unused part of the time slice when the process was preempted early |
| `wake_tick` | Time (in ticks) at which a sleeping process wakes up |
| `cpu_ticks`, `start_tick` | Statistics: CPU time used and creation time, in milliseconds |
| `next` | Link to the next process in the ready queue |
| `mbox`, `mbox_head`, `mbox_count` | Mailbox of 8 messages for IPC (Section 7) |

### 5.2 Process states

A process is always in one of seven states. The required states were CURRENT, READY and TERMINATED; we added SUSPENDED, SLEEPING and WAITING, and FREE for unused table slots. Figure 8 shows every allowed transition.

```mermaid
stateDiagram-v2
    [*] --> READY : create
    READY --> CURRENT : dispatch
    CURRENT --> READY : preempt, yield
    CURRENT --> SUSPENDED : suspend
    READY --> SUSPENDED : suspend
    SUSPENDED --> READY : resume
    CURRENT --> SLEEPING : sleep
    SLEEPING --> READY : timer
    CURRENT --> WAITING : receive
    WAITING --> READY : message
    CURRENT --> TERMINATED : exit
    READY --> TERMINATED : kill
    SUSPENDED --> TERMINATED : kill
    SLEEPING --> TERMINATED : kill
    WAITING --> TERMINATED : kill
    TERMINATED --> [*] : slot reused
```

Figure 8. Process state diagram (UML state machine). The start and end points stand for a FREE table slot; Table 8 gives the function behind each transition.

Table 7. The seven states.

| State | Meaning |
|---|---|
| FREE | The table slot is unused |
| CURRENT | The process is running on the CPU (exactly one process at any time) |
| READY | The process can run and waits in the ready queue |
| SUSPENDED | Stopped by `proc_suspend()`; it is not scheduled until `proc_resume()` |
| SLEEPING | Waiting for a timer set by `proc_sleep(ms)` |
| WAITING | Blocked in `msg_recv()` until a message arrives |
| TERMINATED | Finished or killed; its memory has been freed and the slot can be reused |

We followed one rule for every transition of the running process, as in Xinu: the function first writes the new state into the PCB and then calls `schedule()`. The scheduler puts the old process back in the ready queue only if its state is still CURRENT. A process that set itself to SLEEPING, WAITING, SUSPENDED or TERMINATED is simply left out of the queue. This one rule keeps all state changes consistent.

### 5.3 Process creation

`proc_create(entry, arg, name, prio, stack_size)` creates a new process (Figure 9).

```mermaid
flowchart TD
    A(["proc_create()"]) --> B{"valid entry<br/>and priority?"}
    B -->|no| E(["return ERR"])
    B -->|yes| C{"free slot?"}
    C -->|no| E
    C -->|yes| F{"stack_alloc()<br/>succeeded?"}
    F -->|no| E
    F -->|yes| H["fill the PCB,<br/>write STACK_MAGIC"]
    H --> J["build the first<br/>stack frame"]
    J --> K["sched_wakeup(pid)"]
    K --> R(["return pid"])
```

Figure 9. Process creation.

A new process has never run, so it has no saved registers yet. The context switch, however, expects every process to have the frame that `ctxsw` itself leaves behind. `proc_create` therefore builds a fake frame at the top of the new stack (Figure 10). When the scheduler switches to the new process for the first time, `ctxsw` pops zeros into EDI, ESI, EBX and EBP, pops `0x202` into EFLAGS (interrupts enabled), and its `ret` instruction jumps to `proc_start`. `proc_start` calls `entry(arg)`. If that function returns, `proc_start` calls `proc_exit()`, so a process ends cleanly when its function finishes.

```mermaid
flowchart TB
    T["High address: stack_base + stack_size"]
    A["0: fake return address for proc_start"]
    B["Address of proc_start: target of ret in ctxsw"]
    C["0x202: EFLAGS with interrupts enabled"]
    D["0: EBP"]
    E["0: EBX"]
    F["0: ESI"]
    G["0: EDI"]
    S(["saved_sp points here"])
    T --- A --- B --- C --- D --- E --- F --- G
    S --> G
```

Figure 10. The first stack frame of a new process. The stack grows downward, from the top of the figure to the bottom.

### 5.4 Process termination

`proc_kill(pid)` ends a process in any state (Figure 11). The null process can never be killed, because the scheduler needs at least one process that is always ready.

```mermaid
flowchart TD
    A(["proc_kill(pid)"]) --> B{"pid 0 or<br/>not alive?"}
    B -->|yes| E(["return ERR"])
    B -->|no| C["free its heap blocks,<br/>leave the ready queue,<br/>empty the mailbox"]
    C --> F["state = TERMINATED;<br/>exit notice to the parent"]
    F --> I{"killing itself?"}
    I -->|yes| J(["schedule(); proc_reap()<br/>frees the stack later"])
    I -->|no| K(["stack_free(), return OK"])
```

Figure 11. Process termination.

A process cannot free the stack it is running on. When a process kills itself (for example by returning from its function), its stack is freed later by `proc_reap()`, which runs at the start of every `schedule()` and before every `proc_create()`. A TERMINATED slot is reused for a new process only after its stack has been freed.

### 5.5 State transition functions

Table 8. Functions that change the state of a process.

| Function | Transition | Notes |
|---|---|---|
| `proc_suspend(pid)` | READY or CURRENT → SUSPENDED | A sleeping or waiting process cannot be suspended; the null process cannot be suspended |
| `proc_resume(pid)` | SUSPENDED → READY | Runs at once if it is more important than the caller |
| `proc_sleep(ms)` | CURRENT → SLEEPING | Woken by the timer; `proc_sleep(0)` only yields |
| `proc_yield()` | CURRENT → READY | Gives the CPU to another process of equal or higher priority |
| `msg_recv()` | CURRENT → WAITING | Only when the mailbox is empty |
| `proc_kill(pid)`, `proc_exit()` | any live state → TERMINATED | Frees all memory, notifies the parent |

### 5.6 Utility functions

The process manager also provides `proc_getpid()`, `proc_getprio()`, `proc_setprio()`, `proc_getstate()`, `proc_getname()`, `proc_state_name()`, `proc_exists()`, `proc_count()` and `proc_print_table()`. The shell commands `ps` and `prio` are built on these functions.

## 6. Scheduler

### 6.1 Scheduling policy

At any time, the READY process with the highest effective priority runs. Processes with the same priority share the CPU in round-robin order, each for at most one time quantum. A process that waits in the ready queue slowly gains priority (aging), so it cannot starve.

Priorities run from 1 (lowest) to 100 (highest) for normal processes. The null process has priority 0, so it runs only when no other process is ready. The scheduler is preemptive: when a more important process becomes ready (it is created, resumed, woken up or receives a message), it takes the CPU at once, without waiting for the end of the current time slice.

### 6.2 Ready queue

The ready queue is a FIFO linked list of the READY processes, linked through the `next` field of the PCB. The running process is not in the queue; its pid is kept in `current_pid`. New and returning processes are added at the tail. To choose the next process, `rq_best()` scans the queue and takes the first process with the highest priority. Among processes of equal priority, the one that has waited longest is therefore chosen, which gives round-robin order. Figure 12 shows the queue as the `sched` command printed it during a test.

```mermaid
flowchart LR
    H(["rq_head"]) --> P3["pid 3<br/>priority 20"] --> P2["pid 2<br/>priority 20"] --> P0["pid 0, null<br/>priority 0"] --> P4["pid 4<br/>priority 30"]
    T(["rq_tail"]) --> P4
    P4 -.->|"rq_best() chooses the highest priority"| X(["runs next"])
```

Figure 12. The ready queue printed by `sched` as `Ready: 3(p20) 2(p20) 0(p0) 4(p30)`. Pid 4 has the highest priority, so it runs next.

### 6.3 The `schedule()` function

`schedule()` is called whenever the running process may have to give up the CPU: when its slice ends, when it blocks, or when a more important process becomes ready. Figure 13 shows its logic.

```mermaid
flowchart TD
    A(["schedule(): first proc_reap()"]) --> C{"old process<br/>still CURRENT?"}
    C -->|no| N
    C -->|yes| D{"best ready process<br/>less important?"}
    D -->|yes| K(["keep running"])
    D -->|no| E{"preempted before<br/>its slice ended?"}
    E -->|yes| F["old to HEAD,<br/>keeps rest of slice"]
    E -->|no| G["old to TAIL"]
    F --> N["next = rq_best()"]
    G --> N
    N --> O["next is CURRENT, prio = base,<br/>slice = rest or quantum"]
    O --> P{"next is old?"}
    P -->|yes| Q(["return"])
    P -->|no| S(["stack check,<br/>ctxsw(old, next)"])
```

Figure 13. The `schedule()` function.

Two details are important. First, a process that is preempted early by a more important process goes to the head of the queue and keeps the unused part of its slice. When the important process is finished, the preempted process continues before the other processes of its own priority, so round-robin stays fair. Second, the null process is always either running or in the queue, so `rq_best()` always finds a process.

### 6.4 Timer interrupt and preemption

The Programmable Interval Timer (PIT) is set to 1000 interrupts per second, so one tick is 1 ms. Figure 14 shows what happens on every tick. The End Of Interrupt (EOI) is sent to the PIC before the scheduler is called. `schedule()` may switch to another process, and the interrupted process finishes its interrupt handler only when it runs again. If the EOI were sent at the end, no new timer interrupts would arrive in the meantime.

```mermaid
sequenceDiagram
    participant HW as PIT, PIC
    participant ISR as timer_isr
    participant H as timer_handler
    participant ST as sched_tick
    participant SC as schedule
    HW->>ISR: IRQ 0
    Note over ISR: pushal
    ISR->>H: call
    H->>HW: EOI
    H->>ST: call
    Note over ST: ticks + 1<br/>wake sleepers<br/>aging (100 ms)<br/>slice_left - 1
    opt slice over or preempted
        ST->>SC: call
        SC-->>ST: returns later
    end
    ST-->>H: return
    H-->>ISR: return
    Note over ISR: popal, iret
```

Figure 14. One timer tick (UML sequence diagram).

### 6.5 Configurable time quantum

The time quantum is the longest time a process may run before another process of the same priority gets the CPU. The default is 20 ms. It can be changed while the system runs with `sched_set_quantum(ms)`, or with the shell command `quantum <ms>`, to any value from 1 to 5000 ms.

`test rr` starts three processes A, B and C with the same priority. Each needs 120 ms of CPU time and prints a line after every 30 ms. Figures 15 and 16 show the ideal schedule for quanta of 20 ms and 100 ms, leaving out the short moments when the shell and the null process run. With 20 ms, the processes take turns every 20 ms. With 100 ms, each process works for 100 ms (three of its 30 ms steps) before the next one starts. The real output in Section 10.3 follows the same pattern.

```mermaid
---
displayMode: compact
---
gantt
    title Quantum 20 ms
    dateFormat x
    axisFormat %L
    section A
    A : 0, 20ms
    A : 60, 20ms
    A : 120, 20ms
    A : 180, 20ms
    A : 240, 20ms
    A : 300, 20ms
    section B
    B : 20, 20ms
    B : 80, 20ms
    B : 140, 20ms
    B : 200, 20ms
    B : 260, 20ms
    B : 320, 20ms
    section C
    C : 40, 20ms
    C : 100, 20ms
    C : 160, 20ms
    C : 220, 20ms
    C : 280, 20ms
    C : 340, 20ms
```

Figure 15. Gantt chart of `test rr` with a 20 ms quantum (time in ms).

```mermaid
---
displayMode: compact
---
gantt
    title Quantum 100 ms
    dateFormat x
    axisFormat %L
    section A
    A : 0, 100ms
    A : 300, 20ms
    section B
    B : 100, 100ms
    B : 320, 20ms
    section C
    C : 200, 100ms
    C : 340, 20ms
```

Figure 16. Gantt chart of `test rr` with a 100 ms quantum (time in ms).

A small quantum gives a faster response, because every process gets a turn sooner, but more of the CPU time goes into context switches. A large quantum has fewer switches but longer waits. When the shell is idle it wakes up every 10 ms, which already causes about 200 context switches per second. With two busy processes and a 5 ms quantum, we measured about 300 switches per second.

### 6.6 Aging

With strict priorities, a low-priority process can wait forever while a higher-priority process keeps the CPU busy. This is starvation. Every 100 ms, the timer handler adds 1 to the effective priority of every process in the ready queue (up to 100). When a process gets the CPU, its priority goes back to its base value. A waiting process therefore climbs until it beats the busy process, runs for one slice, and then starts climbing again.

In `test aging`, a process `low` with priority 15 waits behind a process `HOG` with priority 25 that needs 3000 ms of CPU. With aging on, `low` gets the CPU about once a second and finishes before HOG. With aging off, `low` does not run at all until HOG has finished (Section 10.3). Aging can be switched on and off with the shell command `aging on|off`.

### 6.7 Context switch

The context switch, `ctxsw(&old->saved_sp, new->saved_sp)`, is written in assembly (`ctxsw.S`), because C cannot change the stack pointer. Figure 17 shows its steps.

```mermaid
sequenceDiagram
    participant A as Process A
    participant C as ctxsw
    participant B as Process B
    A->>C: call ctxsw()
    Note over C: push EFLAGS, EBP, EBX, ESI, EDI<br/>on the stack of A
    Note over C: A.saved_sp = ESP<br/>ESP = B.saved_sp
    Note over C: pop EDI, ESI, EBX, EBP, EFLAGS<br/>from the stack of B
    C->>B: ret
    Note over B: B continues where it stopped
```

Figure 17. The context switch (UML sequence diagram).

Only EFLAGS and the registers that a C function must preserve (EBP, EBX, ESI, EDI) are saved. EAX, ECX and EDX may be changed by any function call, so the caller of `ctxsw` does not expect to keep them. When the switch happens inside the timer interrupt, `timer_isr` has already saved all registers with `pushal`, so an interrupted process gets every register back through `popal` and `iret` when it runs again. Saving EFLAGS keeps each process's own interrupt-enable flag.

## 7. Inter-Process Communication

### 7.1 Mailbox design

Each process has a mailbox that holds up to 8 messages. A message has two integers: the pid of the sender and a value. The mailbox is a circular buffer inside the PCB (Figure 18). `mbox_head` is the position of the oldest message and `mbox_count` is the number of messages. A new message goes into position `(mbox_head + mbox_count) mod 8`.

```mermaid
flowchart LR
    S0["0"] --- S1["1"] --- S2["2<br/>oldest"] --- S3["3"] --- S4["4<br/>newest"] --- S5["5<br/>next free"] --- S6["6"] --- S7["7"]
    HD(["mbox_head = 2"]) --> S2
    CT(["mbox_count = 3"]) -.-> S5
```

Figure 18. The mailbox as a circular buffer, holding three messages.

### 7.2 Operations

Table 9. IPC functions.

| Function | Behaviour |
|---|---|
| `msg_send(pid, value)` | Never blocks. Fails if the receiver does not exist or its mailbox is full. A WAITING receiver becomes READY and runs at once if it is more important. |
| `msg_recv(&from)` | Returns the oldest message. If the mailbox is empty, the process enters the WAITING state until a message arrives. |
| `msg_try_recv(&value, &from)` | Like `msg_recv`, but returns an error at once instead of waiting. |
| `msg_post(pid, from, value)` | Used inside the kernel; puts a message in a mailbox without switching processes (used for the exit notice). |

`msg_send` never blocks, so a sender can never become stuck behind a full mailbox. The null process is not allowed to block in `msg_recv`, because it must always be ready to run.

### 7.3 Example

In `test ipc`, a producer sends the numbers 2 to 5 to a consumer, and the consumer replies with the square of each number. Figure 19 shows the first exchange. While a process waits for a message it is in the WAITING state and uses no CPU time.

```mermaid
sequenceDiagram
    participant C as consumer (pid 2)
    participant K as kernel
    participant P as producer (pid 3)
    C->>K: msg_recv()
    Note over C: WAITING
    P->>K: msg_send(2, 2)
    K-->>C: READY, receives 2
    P->>K: msg_recv()
    Note over P: WAITING
    C->>K: msg_send(3, 4)
    K-->>P: READY, receives 4
```

Figure 19. Message exchange in `test ipc` (UML sequence diagram).

### 7.4 Exit notice

When a process ends, the kernel posts the child's pid to the parent's mailbox, unless the parent is the process that killed it. The shell uses this to wait for demo processes: it blocks in `msg_recv()` until a child ends, instead of checking again and again. Because it is WAITING, it does not affect the scheduling being demonstrated.

## 8. Interrupts and Exceptions

Table 10. Interrupt set-up.

| Part | Set-up |
|---|---|
| GDT | A null descriptor, a flat code segment (selector 0x08) and a flat data segment (0x10), each covering 4 GB |
| IDT | 256 interrupt gates (type 0x8E): vectors 0 to 31 go to exception stubs, vector 32 to the timer, all others to a stub that ignores them |
| PIC | Remapped so that IRQ 0 to 15 use vectors 32 to 47 instead of clashing with CPU exceptions; only IRQ 0 (timer) is unmasked |
| PIT | Channel 0, divisor 1193 (1 193 182 Hz / 1000), giving one interrupt every millisecond |

If a process causes a CPU exception, such as dividing by zero or running an invalid instruction, only that process is killed and the rest of the system keeps running (Figure 20). `test fault` shows this with the `ud2` instruction, which always raises exception 6 (invalid opcode).

```mermaid
flowchart TD
    A(["CPU exception, for example ud2"]) --> B["Stub exc_N in isr.S:<br/>cli, push the vector number"]
    B --> C["exception_handler(vector)"]
    C --> D["Print the exception name, vector,<br/>pid and process name"]
    D --> E{"is the faulting process pid 0?"}
    E -->|no| F["proc_kill(current pid): free its memory<br/>and switch to another process"]
    E -->|yes| G(["print system halted"])
    F --> H(["The rest of the system keeps running"])
```

Figure 20. Handling a CPU exception.

## 9. Shell and Demonstration Programs

The shell is an ordinary process with pid 1 and priority 50. It reads a line from the serial port, splits it into words and runs the command. While no key is pressed it does not loop on the port: it sleeps for 10 ms at a time, so the CPU stays free for other processes (Figure 21).

```mermaid
flowchart TD
    A(["shell_main()"]) --> B["Print the prompt"]
    B --> C{"is a key waiting on COM1?"}
    C -->|no| D["proc_sleep(10 ms)"]
    D --> C
    C -->|yes| E["Read the character, echo it,<br/>handle backspace"]
    E --> F{"Enter pressed?"}
    F -->|no| C
    F -->|yes| G["Split the line into at most 4 words"]
    G --> H["run_command(): ps, sched, mem,<br/>bg, kill, test and others"]
    H --> B
```

Figure 21. The shell's main loop.

Table 11. Shell commands.

| Command | Action |
|---|---|
| `help` | List the commands |
| `ps` | Show the process table |
| `sched` | Show the ready queue, quantum, aging, uptime and number of context switches |
| `mem` | Show memory use and every free hole |
| `quantum [ms]` | Show or set the time quantum |
| `aging on\|off` | Turn aging on or off |
| `bg [prio]` | Start a CPU-bound background process |
| `prio <pid> <prio>` | Change a process's priority |
| `suspend <pid>`, `resume <pid>` | Suspend or resume a process |
| `kill <pid>` | Terminate a process |
| `send <pid> <n>` | Send a message to a process |
| `test <name>` | Run a demonstration: `mem`, `states`, `rr`, `prio`, `ipc`, `aging`, `fault` or `all` |

Each demonstration in `tests.c` creates its own processes, prints what happens and cleans up. The shell waits for the demonstration processes to finish with the exit notices described in Section 7.4.

## 10. Testing and Results

### 10.1 Method

All tests were run in QEMU 11.1.3 (`qemu-system-i386 -m 64M`) through the serial console. We used the built-in demonstrations and also typed commands by hand to test limits and error cases. After every test we used `mem` to check that all memory had been returned, and `ps` to check the process states.

### 10.2 Test cases

Table 12. Test cases and results.

| ID | Feature | How it was tested | Expected result | Observed result | Pass |
|---|---|---|---|---|---|
| T1 | Boot | `make run` | Memory pool and scheduler start, shell is pid 1 | Pool of 7124 KB, quantum 20 ms, shell pid 1 | Yes |
| T2 | Heap allocation (best fit) | `test mem`, step 2 and 4 | Blocks placed one after another; small request uses the smaller hole | `0x0010b010`, `0x0010b088`, `0x0010b160`; the 100-byte request reused the 136-byte hole | Yes |
| T3 | Heap deallocation, merging | `test mem`, step 3 | Holes merge back into one | Holes 2, 2, then 1 | Yes |
| T4 | Error checks | `test mem`, step 5 | Double free and too-large request are refused | `ERR (double free caught)`, `NULL (not enough memory)` | Yes |
| T5 | Clean-up on exit | `test mem`, step 6 | Leftover blocks and stack freed | `2 heap block(s) 224 B released`; free memory back to 7 278 592 B | Yes |
| T6 | Stack allocation and deallocation | `bg` three times, `mem`, `kill`, `mem` | Stack use rises by 8192 per process and falls after `kill` | 16 384 → 40 960 → 32 768 bytes | Yes |
| T7 | Process creation | `bg`, `bg 30`, `ps` | New processes appear as READY with parent 1 | Pids 2, 3, 4 READY, parent 1 | Yes |
| T8 | Full process table | `bg` until it fails, `kill 15`, `bg` | 14 user processes fit; a freed slot is reused | 15th `bg` refused; after `kill 15` a new process got pid 15 | Yes |
| T9 | All process states | `test states` | One process in each state | SLEEPING, WAITING, READY, SUSPENDED, TERMINATED and CURRENT shown together | Yes |
| T10 | Suspend and resume | `suspend 4` twice, `resume 4` twice | Second call of each fails | `ok`, `failed`, `ok`, `failed` | Yes |
| T11 | Termination from every state | `test states` (kills its processes) | Sleeping, waiting, ready and suspended processes can be killed | All four terminated and their stacks released | Yes |
| T12 | Protected processes | `kill 1`, `kill 0`, `suspend 1` | Refused | All three refused with a message | Yes |
| T13 | Priority scheduling | `test prio` | H (30), then M (20), then L (10) | H, M, L, although created as L, M, H | Yes |
| T14 | Round-robin and quantum | `test rr` with quantum 20, then 100 | Turns of one step, then of three steps | A B C alternate; then A A A B B B C C C | Yes |
| T15 | Quantum limits | `quantum 0`, `quantum 9999` | Refused | `quantum must be 1..5000 ms` | Yes |
| T16 | Aging on | `test aging` | `low` runs while HOG is busy | `low` ran 4 times and finished before HOG | Yes |
| T17 | Aging off (starvation) | `aging off`, `test aging` | `low` waits until HOG ends | `low` ran only after HOG finished | Yes |
| T18 | Blocking IPC | `test ipc` | Replies are the squares | 4, 9, 16, 25 | Yes |
| T19 | Full mailbox | `send 2 1` to `send 2 9` | 8 messages fit, the 9th is refused | 9th `send` failed; `ps` showed 8 messages | Yes |
| T20 | Exception isolation | `test fault`, then `ps` and `mem` | Only the faulty process is killed | `invalid opcode (vector 6) in pid 2`; shell still running; no memory lost | Yes |
| T21 | Context switching | `sched` twice while idle | Switch counter grows | About 200 switches per second | Yes |

### 10.3 Selected outputs

Memory manager (`test mem`):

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
```

Process states (`test states`):

```
PID  NAME          STATE       PRIO  BASE  STACK   CPU(ms)  MSGS  PARENT
  0  null          READY          0     0       0     3960     0       0
  1  shell         CURRENT       50    50   16384        1     1       0
  2  sleeper       SLEEPING      20    20    8192        0     0       1
  3  receiver      WAITING       20    20    8192        0     0       1
  4  spinner       READY          5     5    8192      100     0       1
  5  victim        SUSPENDED      5     5    8192        0     0       1
  6  short         TERMINATED    20    20    8192        0     0       1
```

Round-robin (`test rr`), quantum 20 ms and then 100 ms:

```
   Each needs 4 x 30 ms of CPU; quantum is 20 ms.
   [A] step 1/4   t=1631 ms
   [B] step 1/4   t=1651 ms
   [C] step 1/4   t=1671 ms
   [A] step 2/4   t=1741 ms
   [B] step 2/4   t=1761 ms
   [C] step 2/4   t=1781 ms

   Each needs 4 x 30 ms of CPU; quantum is 100 ms.
   [A] step 1/4   t=4791 ms
   [A] step 2/4   t=4821 ms
   [A] step 3/4   t=4851 ms
   [B] step 1/4   t=4891 ms
   [B] step 2/4   t=4921 ms
   [B] step 3/4   t=4951 ms
   [C] step 1/4   t=4991 ms
```

Priority (`test prio`):

```
== Priority test: L=10, M=20, H=30 (created in that order) ==
   [H] started (priority 30)
   ...
[kernel] pid 4 (high) terminated: stack 8192 B + 0 heap block(s) 0 B released
   [M] started (priority 20)
   ...
[kernel] pid 3 (medium) terminated: stack 8192 B + 0 heap block(s) 0 B released
   [L] started (priority 10)
```

IPC (`test ipc`):

```
   [producer] sending 2
   [consumer] got 2 from pid 3, replying 4
   [producer] reply = 4
   [producer] sending 3
   [consumer] got 3 from pid 3, replying 9
   [producer] reply = 9
```

Aging (`test aging`), first with aging on and then with aging off:

```
   Aging is ON (+1 priority every 100 ms of waiting)
   [HOG] worked 500 ms
   [low] got the CPU! step 1/4  t=11321 ms
   [HOG] worked 1000 ms
   [HOG] worked 1500 ms
   [low] got the CPU! step 2/4  t=12311 ms
   [low] got the CPU! step 3/4  t=12321 ms
   [HOG] worked 2000 ms
   [HOG] worked 2500 ms
   [low] got the CPU! step 4/4  t=13311 ms
   [HOG] worked 3000 ms

   Aging is OFF (+1 priority every 100 ms of waiting)
   [HOG] worked 500 ms
   ...
   [HOG] worked 3000 ms
[kernel] pid 2 (hog) terminated: stack 8192 B + 0 heap block(s) 0 B released
   [low] got the CPU! step 1/4  t=19791 ms
```

Exception (`test fault`):

```
   [faulty] about to execute an invalid instruction...

*** invalid opcode (vector 6) in pid 2 (faulty)
[kernel] pid 2 (faulty) terminated: stack 8192 B + 0 heap block(s) 0 B released
== test finished ==
```

### 10.4 Discussion

All 21 test cases passed. The memory tests show that best fit, merging and clean-up work as designed: after every test the pool returns to a single free hole. The scheduler tests show the three parts of the policy: priority (`test prio`), round-robin with a configurable quantum (`test rr`) and aging (`test aging`). The aging test also shows the reason for aging: with aging off, the low-priority process starved for the whole 3 seconds that the HOG process was running. The fault test shows that an error in one process does not stop the system.

## 11. Requirement Checklist

Table 13. Marking checklist and where each item is implemented.

| Part | Item | Weight | Status | Where | Shown by |
|---|---|---|---|---|---|
| Memory | Stack allocation | Must, 10% | Done | `stack_alloc()` | `test mem`, `mem` |
| Memory | Heap allocation | Must, 10% | Done | `kmalloc()` | `test mem` |
| Memory | Stack deallocation | Good, 5% | Done | `stack_free()`, `proc_reap()` | `kill`, `mem` |
| Memory | Heap deallocation | Good, 5% | Done | `kfree()`, `mem_free_owner()` | `test mem` |
| Memory | Optimized allocation | Bonus, 2.5% | Done | Best fit, merging, separate ends, checks | `test mem` |
| Process | Process table | Must, 10% | Done | `struct pcb proc_table[16]` | `ps` |
| Process | Process creation | Must, 10% | Done | `proc_create()` | `bg`, every test |
| Process | State transition | Must, 10% | Done | suspend, resume, sleep, yield, receive, `schedule()` | `test states` |
| Process | Process termination | Must, 10% | Done | `proc_kill()`, `proc_exit()` | `kill`, every test |
| Process | Utility functions | Good, 5% | Done | `proc_getpid()` and eight others | `ps`, `prio` |
| Process | More states | Bonus, 2.5% | Done | SUSPENDED, SLEEPING, WAITING, FREE | `test states` |
| Process | IPC | Bonus, 2.5% | Done | `ipc.c` mailboxes | `test ipc`, `send` |
| Scheduler | Clear scheduling policy | Must, 10% | Done | Priority + round-robin (Section 6.1) | `test prio`, `test rr` |
| Scheduler | Context switch | Must, 10% | Done | `ctxsw.S`, timer preemption | every test, `sched` |
| Scheduler | Configurable time quantum | Good, 5% | Done | `sched_set_quantum()` | `quantum`, `test rr` |
| Scheduler | Aging | Bonus, 2.5% | Done | `age_ready_queue()` | `test aging` |

Work beyond the checklist: our own GDT and IDT, PIC remapping and timer interrupts, isolation of CPU exceptions, stack-overflow detection, a complete `kprintf`, and an interactive shell with demonstrations.

## 12. Team Organisation

The work was divided into six parts. Each part has an owner and its own Git branch, and every member can explain their own part in the viva. The individual contribution form gives the details for each member.

Table 14. Division of work.

| Member | Part | Branch |
|---|---|---|
| 1 | Memory manager: heap, `kmalloc`, `kfree`, merging | `feature/memory-heap` |
| 2 | Memory manager: stacks, clean-up, memory statistics | `feature/memory-stack` |
| 3 | Process manager: process table, creation, termination | `feature/process-table` |
| 4 | Process manager: states and IPC | `feature/process-states-ipc` |
| 5 | Scheduler: ready queue, policy, quantum, aging | `feature/scheduler` |
| 6 | Interrupts, context switch, shell, integration and documents | `chore/project-setup`, `feature/interrupts-ctxsw`, `feature/shell`, `fix/*`, `docs/report` |

The team plan uses a `develop` branch for integration and keeps `main` for finished versions. The members first agree on the header files (the interfaces between the parts) on one shared branch. Each part is then developed on its own feature branch and merged into `develop` through a pull request. Parts that depend on others are merged later (Figure 22).

```mermaid
flowchart TD
    S(["main: starter code"]) --> P1["chore/project-setup"]
    P1 --> P2["chore/interfaces"]
    P2 --> A1["feature/interrupts-ctxsw"] & A2["feature/shell"] & A3["feature/memory-heap"] & A4["feature/process-table"] & A5["feature/scheduler"]
    A1 & A2 & A3 & A4 & A5 --> D1(["develop"])
    D1 --> B1["feature/memory-stack"] & B2["feature/process-states-ipc"]
    B1 & B2 --> D2(["develop"])
    D2 --> R(["main: tag v1.0"])
```

Figure 22. Branch and merge plan of the team.

## 13. Limitations and Future Work

- No memory protection. All processes run in kernel mode and share one address space, so a faulty process could overwrite another process's memory. Paging and user mode (ring 3) with system calls would fix this.
- Fixed limits. The process table has 16 entries and the memory pool ends at 8 MB, although QEMU gives 64 MB. The pool could be sized from the memory map that the boot loader provides.
- Sleeping processes are found by scanning. The timer checks every table entry on every tick. A delta list, as in Xinu, would make this faster when there are many processes.
- Small messages. A message is a single integer. Larger messages would need shared buffers or copying.
- No synchronisation primitives. Semaphores or mutexes are not provided; processes can only co-ordinate through messages.
- Serial console only. There is no keyboard or screen driver; all input and output goes through COM1.
- Timer accuracy. Under QEMU, some 1 ms ticks can be lost when the host is busy, so the uptime shown by `sched` can fall behind real time. This does not affect correctness.
- A misleading message. When the process table is full, the `bg` command reports an invalid priority instead of a full table.

## 14. Conclusion

We extended the kacchiOS starter kernel into a small multitasking operating system. It now has a memory manager with best-fit allocation, merging of free memory and automatic clean-up; a process manager with seven states and a complete process life cycle; and a preemptive priority scheduler with round-robin, a configurable time quantum and aging. Timer interrupts, an assembly context switch, mailbox IPC and exception handling make these parts work together, and the shell makes every feature easy to show. All required and bonus items of the checklist are complete, and every test passed in QEMU.

The project showed us in practice ideas that are easy to state but hard to get right: that a new process needs a hand-made stack frame before its first context switch, that shared tables must be protected from the timer interrupt, that the End Of Interrupt must be sent before switching processes, and that strict priorities lead to starvation unless something like aging is added.

## References

1. D. Comer, *Operating System Design: The Xinu Approach*, 2nd ed. Boca Raton, FL, USA: CRC Press, 2015.
2. A. Silberschatz, P. B. Galvin and G. Gagne, *Operating System Concepts*, 10th ed. Hoboken, NJ, USA: Wiley, 2018.
3. Intel Corporation, *Intel 64 and IA-32 Architectures Software Developer's Manual, Volume 3: System Programming Guide*.
4. Md. Farhan Shakib, CSE 3202 lecture slides, Department of CSE, RUET.
5. OSDev Wiki, "8259 PIC", "Programmable Interval Timer" and "Interrupt Descriptor Table". [Online]. Available: <https://wiki.osdev.org/>
6. Free Software Foundation, *Multiboot Specification*, version 0.6.96.
7. QEMU Project, *QEMU System Emulation User's Guide*. [Online]. Available: <https://www.qemu.org/docs/master/>

## Appendix A: Building and Running

The source code is in the `src` folder of the repository.

macOS:

```bash
brew install i686-elf-gcc qemu
cd src && make && make run
```

Linux (Ubuntu or Debian):

```bash
sudo apt install build-essential gcc-multilib qemu-system-x86
cd src && make && make run
```

Windows: install Ubuntu with WSL (`wsl --install` in an administrator terminal), then follow the Linux steps inside the Ubuntu terminal. The README in the repository gives the full steps.

Press `Ctrl+C` to stop QEMU. `make debug` starts QEMU paused and waits for the GDB debugger on port 1234.
