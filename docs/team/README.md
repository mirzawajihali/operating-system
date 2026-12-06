# kacchiOS: Team Work Plan (6 parts)

**Course:** CSE 3202 Operating Systems Sessional, RUET\
**Team:** Series_XX_Section_X_Group_XX

The starter kacchiOS kernel could only boot, print to the serial port and echo what you typed. Our team added the three core parts of a real OS: a **memory manager**, a **process manager** and a **scheduler**. To make them work we also added interrupts, a context switch, IPC and a shell for demos.

This folder has one guide per part. Each guide shows that member's code, explains it, and tells how it was built, step by step, from the starter repo to the final version. It also names the Git branch the work was done on.

| # | Guide | Part |
|---|---|---|
| 1 | [member-1-memory-heap.md](member-1-memory-heap.md) | Memory manager: heap |
| 2 | [member-2-memory-stack.md](member-2-memory-stack.md) | Memory manager: stacks and cleanup |
| 3 | [member-3-process-table.md](member-3-process-table.md) | Process manager: table and life cycle |
| 4 | [member-4-process-states-ipc.md](member-4-process-states-ipc.md) | Process manager: states and IPC |
| 5 | [member-5-scheduler.md](member-5-scheduler.md) | Scheduler |
| 6 | [member-6-kernel-core-shell.md](member-6-kernel-core-shell.md) | Kernel core, interrupts, context switch, shell, release |

> Fill in names and roll numbers in each guide and in `docs/Individual_Contribution.md`. Viva marks are individual, so every member must be able to explain their own guide.

---

## 1. Who does what

| # | GitHub | Part | Branch(es) | Main files | Demo commands |
|---|---|---|---|---|---|
| 1 | @SarcasticSphinx | Memory: heap | `feature/memory-heap` | `memory.c` (pool, free list, `kmalloc`, `kfree`) | `test mem`, `mem` |
| 2 | @Hi-There-shuvo | Memory: stacks and cleanup | `feature/memory-stack` | `memory.c` (`stack_alloc`, `stack_free`, `mem_free_owner`, stats), `proc_reap` in `process.c` | `test mem`, `kill`, `mem` |
| 3 | @Rubaiat-Islam-Siam | Process: table and life cycle | `feature/process-table` | `process.h`, `process.c` (`proc_init`, `proc_create`, `proc_kill`, utilities) | `bg`, `ps`, `kill`, `prio` |
| 4 | @EyaminH | Process: states and IPC | `feature/process-states-ipc` | `process.c` (suspend, resume, sleep, yield), `ipc.h`, `ipc.c` | `test states`, `test ipc`, `suspend`, `resume`, `send` |
| 5 | @mirzawajihali | Scheduler | `feature/scheduler` | `scheduler.h`, `scheduler.c` | `test rr`, `test prio`, `test aging`, `quantum`, `aging`, `sched` |
| 6 | @mirzawajihali (code), @SarcasticSphinx (integration, docs, release) | Kernel core, interrupts, context switch, shell, release | `chore/project-setup`, `feature/interrupts-ctxsw`, `feature/shell`, `docs/report` | `ctxsw.S`, `isr.S`, `interrupt.c`, `kprintf.c`, `shell.c`, `tests.c` (framework), `kernel.c`, `Makefile` | `test fault`, every shell command |

Everyone also makes one commit on the shared `chore/interfaces` branch: the header file (or header lines) for their own part.

## 2. What was already in the starter repo (not counted as our work)

Our repo is a fork of `farhan-shakib/kacchiOS`. The last starter commit is `41f8a2f` ("Update serial.c"). We tag it `v0.0-starter`. It contained:

| File | What it already had |
|---|---|
| `boot.S` | Multiboot header, 16 KB boot stack, clears BSS, calls `kmain` |
| `link.ld` | Loads the kernel at 1 MB, defines `__kernel_end` |
| `serial.c/.h` | COM1 setup, `serial_putc`, `serial_puts`, `serial_getc` |
| `string.c/.h` | `strlen`, `strcmp`, `strcpy` |
| `io.h` | `outb`, `inb` |
| `types.h` | `uint8/16/32_t`, `int8/16/32_t`, `size_t`, `NULL` |
| `kernel.c` | Prints a banner, then loops forever echoing input ("You typed: ...") |
| `Makefile` | `gcc -m32` build of the 4 files above, `run`, `run-vga`, `debug`, `clean` |
| `Readme.md`, `LICENSE` | Starter description and MIT license |

`boot.S` and `link.ld` were not changed at all. In the other starter files, the guides show **only the lines we added**. Everything else (memory manager, process manager, scheduler, IPC, interrupts, context switch, kprintf, shell, demos, docs) is new.

## 3. The big picture (owner in brackets)

```
                 +-------------------------------------------------+
                 |  shell (pid 1, prio 50) + demo processes         |
                 |  shell.c, tests.c                        [M6]   |
                 +------------------------+------------------------+
                                          | calls
   +--------------------+   +-------------+--------------+   +-----------------+
   |  Memory manager    |<--|      Process manager       |-->|      IPC        |
   |  heap      [M1]    |   |  table, create, kill [M3]  |   |  ipc.c   [M4]   |
   |  stacks    [M2]    |   |  states, sleep       [M4]  |   +-----------------+
   +--------------------+   +-------------+--------------+
                                          |
                            +-------------+--------------+
                            |  Scheduler  scheduler.c [M5]|
                            |  context switch ctxsw.S [M6]|
                            +-------------+--------------+
                                          | every 1 ms
                            +-------------+--------------+
                            |  Timer interrupt (PIT)      |
                            |  interrupt.c, isr.S   [M6]  |
                            +-----------------------------+
   Shared helpers used by everyone: kprintf, irq_disable/irq_restore, string functions [M6]
```

## 4. From the starter to the final version

The work was done in 6 phases. Each row is one branch and one pull request (PR) into `develop`.

| Phase | Branch | Who | What it adds | Can start after |
|---|---|---|---|---|
| 0 | (starter) | – | Starter code, tagged `v0.0-starter` | – |
| 1 | `chore/project-setup` | M6 | `src/` folder, `.gitignore`, Makefile, `types.h`/`io.h`/`string` additions, `kprintf` | Phase 0 |
| 2 | `chore/interfaces` | All 6 | Every header file, one commit per member. After this, every `.c` file can be compiled on its own | Phase 1 |
| 3 | `feature/interrupts-ctxsw` | M6 | GDT, IDT, PIC, 1000 Hz timer, interrupt stubs, `ctxsw` | Phase 2 |
| 3 | `feature/shell` | M6 | Shell, demo framework (`tests.c`), `test fault`, final `kernel.c` | Phase 2 |
| 3 | `feature/memory-heap` | M1 | Pool, free list, `kmalloc`, `kfree`, merging | Phase 2 + `feature/shell` merged (for the demo) |
| 3 | `feature/process-table` | M3 | Process table, `proc_create`, `proc_kill`, utilities, `bg` | Phase 2 + `feature/shell` merged |
| 3 | `feature/scheduler` | M5 | Ready queue, priority + round-robin, quantum, aging | Phase 2 + `feature/shell` merged |
| 4 | `feature/memory-stack` | M2 | Stacks, `mem_free_owner`, `proc_reap`, stats | `feature/memory-heap` and `feature/process-table` merged |
| 4 | `feature/process-states-ipc` | M4 | Suspend, resume, sleep, yield, mailboxes, exit notice | `feature/process-table` and `feature/scheduler` merged |
| 5 | `fix/<short-name>` | Owner of the bug | First full `make run` on `develop`, run every demo, fix what breaks | Phase 4 |
| 6 | `docs/report` | M6 (+ everyone's section) | README, project report, checklist, individual contribution, demo video | Phase 5 |
| 6 | `develop` → `main` | M6 | Final PR, tag `v1.0` | Phase 6 docs merged |

### Why this order

- Headers come first (Phase 2). Once everyone agreed on the function names and arguments, each member could write their `.c` file at the same time without waiting for the others.
- `feature/shell` merges early because it creates `tests.c`. Every member adds their own demo to `tests.c` as the last commit of their branch.
- `feature/memory-stack` edits the same file as `feature/memory-heap` (`memory.c`), and adds `proc_reap` to `process.c`, so it waits for both.
- `feature/process-states-ipc` edits `process.c` and calls the scheduler, so it waits for `feature/process-table` and `feature/scheduler`.
- The kernel only **links** once every part is in `develop` (Phase 4 done). Before that, check your own file with `make <file>.o` (see section 6).

### Branch history from start to finish

```
main     o v0.0-starter ............................................................ o v1.0
          \                                                                         /
develop    o--[setup]--[interfaces]--[irq-ctxsw]--[shell]--[heap]--[table]--[sched]--[stack]--[states-ipc]--[fix/*]--[docs]
               |           |             |           |        |        |        |        |          |
               |           |             |           |        |        |        |        |          +- feature/process-states-ipc (M4)
               |           |             |           |        |        |        |        +- feature/memory-stack (M2)
               |           |             |           |        |        |        +- feature/scheduler (M5)
               |           |             |           |        |        +- feature/process-table (M3)
               |           |             |           |        +- feature/memory-heap (M1)
               |           |             |           +- feature/shell (M6)
               |           |             +- feature/interrupts-ctxsw (M6)
               |           +- chore/interfaces (all 6)
               +- chore/project-setup (M6)
```

## 5. Branch naming rules

| Branch | Purpose | Rule |
|---|---|---|
| `main` | Always the last working, submitted version | Protected. Only `develop` is merged into it, through a PR |
| `develop` | Integration branch. All PRs go here | Protected. No direct pushes |
| `feature/<part>` | New functionality | One per part, e.g. `feature/memory-heap` |
| `fix/<what>` | A bug fix found during testing | e.g. `fix/kill-while-sleeping` |
| `test/<what>` | Extra demos or tests added later | e.g. `test/aging-output` |
| `docs/<what>` | Documentation only | e.g. `docs/report` |
| `chore/<what>` | Build, folder layout, shared headers | e.g. `chore/project-setup` |
| `try/<anything>` | Your local experiments | Never push |

Names are lowercase, words joined with `-`, no spaces, no personal names. Delete the branch on GitHub after its PR is merged.

## 6. Git workflow

### One-time setup (Member 6, owner of the team repo)

1. Fork `farhan-shakib/kacchiOS` to the team's GitHub account and add the other members as collaborators.
2. Tag the starting point and create `develop`:

```bash
git clone https://github.com/mirzawajihali/operating-system.git
```
```bash
cd operating-system
```
```bash
git tag v0.0-starter 41f8a2f
```
```bash
git push origin v0.0-starter
```
```bash
git switch -c develop
```
```bash
git push -u origin develop
```

3. On GitHub: **Settings → General → Default branch = `develop`**, and **Settings → Branches → add rules for `main` and `develop`**: require a pull request with 1 approval, no direct pushes.

### Every member, for every branch

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c feature/<your-part>
```

Work in small steps. After each step:

```bash
git add src/<your files>
```
```bash
git commit -m "feat(<scope>): <what this step adds>"
```
```bash
git push -u origin feature/<your-part>
```

Before opening the PR, put your branch on top of the newest `develop`:

```bash
git fetch origin
```
```bash
git rebase origin/develop
```
```bash
git push --force-with-lease
```

Then open a PR **into `develop`**, ask one other member to review, and merge with **"Create a merge commit"** (not squash), so every step stays visible in the history.

### Trying your code before everything is merged

The kernel needs all parts to link. To test early, make a local branch that merges the other open branches. Never push it:

```bash
git switch -c try/integration origin/develop
```
```bash
git merge origin/feature/process-table origin/feature/scheduler
```
```bash
cd src && make clean && make && make run
```

### Commit messages

Format: `type(scope): short summary in present tense`

- **type:** `feat`, `fix`, `test`, `docs`, `chore`, `build`, `refactor`
- **scope:** `memory`, `process`, `ipc`, `sched`, `irq`, `lib`, `shell`, `kernel`, `build`, `docs`

Examples: `feat(memory): best-fit kmalloc with block header`, `fix(sched): keep remaining slice after early preemption`.

### PR checklist

- [ ] `make clean && make <your file>.o` compiles with no warnings (`-Wall -Wextra`)
- [ ] Function names and arguments match the header agreed in `chore/interfaces`
- [ ] No `*.o`, `kernel.elf` or `.DS_Store` committed (they are in `.gitignore`)
- [ ] Once the other parts are in `develop`: `make run` boots and your demo command works
- [ ] Every function that changes a shared table uses `irq_disable()` / `irq_restore()`

## 7. Interface contract: who calls whom

These calls cross from one member's code into another's. If you change one of these, tell the other member first.

| Function | Written by | Called by |
|---|---|---|
| `kmalloc`, `kfree` | M1 | any process, `test mem` |
| `stack_alloc` | M2 | `proc_create` (M3) |
| `stack_free` | M2 | `proc_kill` (M3), `proc_reap` (M2) |
| `mem_free_owner` | M2 | `proc_kill` (M3) |
| `proc_reap` | M2 | `schedule` (M5), `proc_create` (M3), `wait_for` (M6) |
| `proc_getpid` | M3 | `kmalloc` (M1, to set the owner) |
| `proc_create`, `proc_kill`, `proc_exit` | M3 | shell and tests (M6), `exception_handler` (M6) |
| `proc_exists` | M3 | `msg_post` (M4), shell (M6) |
| `proc_suspend`, `proc_resume`, `proc_sleep`, `proc_yield` | M4 | shell, tests (M6) |
| `proc_wakeup_sleepers` | M4 | `sched_tick` (M5) |
| `msg_post` | M4 | `proc_kill` (M3, exit notice) |
| `msg_send`, `msg_recv`, `msg_try_recv` | M4 | tests, `wait_for` (M6) |
| `schedule`, `sched_ready`, `sched_wakeup`, `sched_remove` | M5 | M3 and M4 |
| `sched_ticks` | M5 | `proc_create` (M3), `proc_sleep` (M4) |
| `sched_tick` | M5 | `timer_handler` (M6) |
| `ctxsw` | M6 | `schedule` (M5) |
| `irq_disable`, `irq_restore`, `kprintf` | M6 | everyone |

## 8. Final demo (who presents what)

Run from `src/` with `make && make run`, then type:

| Command | Shows | Presenter |
|---|---|---|
| `test mem` | Stack and heap allocation, free, merging, best fit, double-free check, auto cleanup | M1 (steps 2–5), M2 (steps 1 and 6) |
| `bg`, `ps`, `prio 2 30`, `kill 2`, `mem` | Process creation, table, priority change, termination, memory returned | M3 (M2 explains `mem`) |
| `test states`, `test ipc`, `bg`, `suspend 2`, `resume 2` | All 7 states, mailbox IPC | M4 |
| `test rr`, `quantum 100`, `test rr`, `quantum 20`, `test prio`, `test aging`, `aging off`, `test aging`, `sched` | Round-robin, quantum, priority, aging | M5 |
| `test fault`, `sched` (context-switch count) | Exception handling, context switches, timer | M6 |
