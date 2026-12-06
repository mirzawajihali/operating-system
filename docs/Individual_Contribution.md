# kacchiOS: Individual Contribution

**Course:** CSE 3202 Operating Systems Sessional, RUET\
**Team:** Series_XX_Section_X_Group_XX\
**Repository:** <https://github.com/mirzawajihali/operating-system>

> Fill in the names and roll numbers. Viva marks are individual, so every member should be able to explain their own part.

| # | Name | Roll | GitHub | Main part | Files | Work done |
|--|--------------|----------|------------|----------------|--------------|------------------------------|
| 1 | ____________ | ________ | SarcasticSphinx | Memory manager: heap | `memory.c`, `memory.h` | Memory pool and sorted hole list, `kmalloc` (best fit), `kfree`, block header and magic check, double-free check, hole merging (`release_region`), heap steps of `test mem` |
| 2 | ____________ | ________ | Hi-There-shuvo | Memory manager: stack and cleanup | `memory.c`, `process.c` | `stack_alloc` / `stack_free`, `mem_free_owner`, `proc_reap`, memory statistics (`mem_get_stats`, `mem_print`), stack and clean-up steps of `test mem` |
| 3 | ____________ | ________ | Rubaiat-Islam-Siam | Process manager: table and life cycle | `process.c`, `process.h` | PCB design, process table and null process (`proc_init`), `proc_create` (initial stack frame), `proc_kill`, `proc_exit`, utility functions, process table printout, `bg` |
| 4 | ____________ | ________ | EyaminH | Process manager: states and IPC | `process.c`, `ipc.c`, `ipc.h` | `proc_suspend`, `proc_resume`, `proc_sleep`, `proc_yield`, timer wake-up, the WAITING state, mailbox IPC (`msg_send`, `msg_recv`, `msg_try_recv`), exit notification |
| 5 | ____________ | ________ | mirzawajihali | Scheduler | `scheduler.c`, `scheduler.h` | Ready queue, priority + round-robin policy, early-preemption rule, configurable quantum, aging, `sched` printout, `test rr`, `test prio`, `test aging` |
| 6 | ____________ | ________ | mirzawajihali | Kernel core, interrupts, context switch, shell | `Makefile`, `types.h`, `io.h`, `string.c`, `kprintf.c`, `ctxsw.S`, `isr.S`, `interrupt.c`, `serial.c`, `shell.c`, `tests.c`, `kernel.c` | Project setup and shared helpers, GDT/IDT/PIC/PIT setup, timer preemption, exception handling, `ctxsw`, shell commands, demo framework, `test fault`, boot sequence |
| 6 | ____________ | ________ | SarcasticSphinx | Integration, documents and release | `tests.c`, `memory.c`, `process.c`, `README.md`, `docs/` | Merged every branch into `develop` and resolved the conflicts, fixed the two build errors found at the first full build, added `test states`, `test ipc` and `test all`, tested every demo in QEMU, README, report, checklist, this form, release of `v1.0` |

Every member also committed their own header on the shared `chore/interfaces` branch.

## Signatures

| # | Name | Signature | Date |
|--|------------------------|------------------------|--------------|
| 1 | ______________________ | ______________________ | __________ |
| 2 | ______________________ | ______________________ | __________ |
| 3 | ______________________ | ______________________ | __________ |
| 4 | ______________________ | ______________________ | __________ |
| 5 | ______________________ | ______________________ | __________ |
