# kacchiOS: Project Checklist

**Course:** CSE 3202 Operating Systems Sessional, RUET\
**Team:** Series_XX_Section_X_Group_XX

Every item below is implemented and was tested in QEMU. The "Demo" column gives the shell command that shows it.

## Memory Manager

| Weight | Item | Done | Where | Demo |
|----------|-----------------|-----|----------------------------------------------|--------------------|
| Must (10%) | Stack allocation | Yes | `memory.c`: `stack_alloc()` (memory taken from the highest free hole), called by `proc_create()` | `test mem` (step 1), `mem` |
| Must (10%) | Heap allocation | Yes | `memory.c`: `kmalloc()` (best fit, 16-byte header with size, owner pid and magic) | `test mem` (step 2) |
| Good (5%) | Stack deallocation | Yes | `memory.c`: `stack_free()`; called from `proc_kill()` for other processes, and from `proc_reap()` for a process that exits itself | `kill <pid>`, then `mem` |
| Good (5%) | Heap deallocation | Yes | `memory.c`: `kfree()`; `mem_free_owner()` frees all of a process's blocks when it terminates | `test mem` (steps 3 and 6) |
| Bonus (2.5%) | Optimized memory allocation | Yes | Best fit for the heap, stacks kept at the top of memory, merging of neighbouring holes, small leftovers not split off, double-free check | `test mem` (steps 3, 4, 5) |

## Process Manager

| Weight | Item | Done | Where | Demo |
|----------|-----------------|-----|----------------------------------------------|--------------------|
| Must (10%) | Process table | Yes | `process.h`: `struct pcb`, `proc_table[NPROC]` | `ps` |
| Must (10%) | Process creation | Yes | `process.c`: `proc_create()` finds a slot, allocates a stack, builds the first stack frame and makes the process READY | `bg`, any `test` |
| Must (10%) | State transition | Yes | `proc_suspend()`, `proc_resume()`, `proc_sleep()`, `proc_yield()`, `msg_recv()`, `schedule()` | `test states`, `suspend`, `resume` |
| Must (10%) | Process termination | Yes | `process.c`: `proc_kill()`, `proc_exit()`; a process that returns from its function exits automatically (`proc_start()`) | `kill <pid>`, every test |
| Good (5%) | Utility functions | Yes | `proc_getpid()`, `proc_getprio()`, `proc_setprio()`, `proc_getstate()`, `proc_getname()`, `proc_state_name()`, `proc_exists()`, `proc_count()`, `proc_print_table()` | `ps`, `prio <pid> <p>` |
| Bonus (2.5%) | More states | Yes | `SUSPENDED`, `SLEEPING`, `WAITING`, plus `FREE`, on top of `CURRENT`/`READY`/`TERMINATED` | `test states` |
| Bonus (2.5%) | IPC | Yes | `ipc.c`: 8-slot mailbox per process; `msg_send()` (never blocks), `msg_recv()` (blocks in WAITING), `msg_try_recv()`; exit notice sent to the parent | `test ipc`, `send <pid> <n>` |

## Scheduler

| Weight | Item | Done | Where | Demo |
|----------|-----------------|-----|----------------------------------------------|--------------------|
| Must (10%) | Clear scheduling policy | Yes | `scheduler.c`: preemptive priority; round-robin among equal priorities; the null process runs only when nothing else is ready | `test prio`, `test rr`, `sched` |
| Must (10%) | Context switch | Yes | `ctxsw.S` saves EFLAGS, EBP, EBX, ESI, EDI and swaps stack pointers; the timer interrupt (`isr.S`, `sched_tick()`) preempts | every test, `sched` (switch count) |
| Good (5%) | Configurable time quantum | Yes | `sched_set_quantum()`; `quantum <ms>` command (1 to 5000 ms) | `quantum 100`, then `test rr` |
| Bonus (2.5%) | Aging | Yes | `age_ready_queue()`: +1 priority every 100 ms in the ready queue, reset to base when the process gets the CPU; `aging on/off` | `test aging`, then `aging off` and `test aging` |

## Extra work (not on the checklist)

- Own GDT and IDT, PIC remapping and a 1000 Hz PIT timer (`interrupt.c`, `isr.S`)
- A CPU exception kills only the faulting process; the system keeps running (`test fault`)
- Stack-overflow detection with a magic value at the bottom of each stack
- `kprintf` with width and padding, so one call is never mixed with another process's output
- Interactive shell with 13 commands and 7 demo programs
