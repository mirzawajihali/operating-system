# 🍚 kacchiOS

A minimal bare-metal x86 operating system for CSE 3202 (Operating Systems Sessional), RUET.
The starter kernel booted and ran one null process. This version adds the three required
components (**memory manager**, **process manager** and **scheduler**), plus
inter-process communication, timer interrupts with preemption, and a small shell for demos.

## Features

| Component | What it does |
|-----------|--------------|
| **Memory manager** (`memory.c`) | Heap allocation (`kmalloc`/`kfree`) uses **best fit** and takes memory from the low end of the pool. Stack allocation (`stack_alloc`/`stack_free`) takes memory from the high end. Freed blocks are **merged with neighbouring holes**. Every heap block records its owner, so a process's leftover memory is freed when it terminates. Double frees are detected. |
| **Process manager** (`process.c`) | 16-entry process table (PCB). Create, kill, exit, suspend, resume, sleep, yield. **7 states**: `FREE`, `CURRENT`, `READY`, `SUSPENDED`, `SLEEPING`, `WAITING`, `TERMINATED`. Utility functions: `getpid`, `getprio`, `setprio`, `getstate`, `getname`, process table printout. |
| **Scheduler** (`scheduler.c`, `ctxsw.S`) | Preemptive **priority scheduling with round-robin** among equal priorities. **Configurable time quantum** (default 20 ms). **Aging** prevents starvation. Context switch is written in assembly. |
| **IPC** (`ipc.c`) | Each process has an 8-message mailbox. `msg_send` never blocks; `msg_recv` blocks in the `WAITING` state. When a process ends, its parent gets a message. |
| **Interrupts** (`interrupt.c`, `isr.S`) | Own GDT and IDT, PIC remapping, PIT timer at 1000 Hz (1 tick = 1 ms). A CPU exception kills only the faulting process. |
| **Shell** (`shell.c`, `tests.c`) | Commands to inspect and control processes, and built-in demos for every feature. |

## Quick start

### Installation

You need three things: a C compiler that can build 32-bit x86 code, GNU `make`, and the QEMU emulator. Pick your system below.

#### macOS

```bash
brew install i686-elf-gcc qemu
```

#### Windows (using WSL)

The build uses Linux tools (`gcc`, `ld`, `make`) that don't run natively on Windows. The easiest way to get them is **WSL** (Windows Subsystem for Linux), which gives you a real Ubuntu terminal inside Windows. You need Windows 10 version 2004 or later, or Windows 11, on an Intel or AMD PC.

1. **Install WSL and Ubuntu.** Right-click the Start button, choose **Terminal (Admin)** (on Windows 10: **Windows PowerShell (Admin)**), and run:

   ```powershell
   wsl --install
   ```

   Restart the PC when asked. After the restart, an Ubuntu window opens and asks you to make a Linux username and password. This password is separate from your Windows password, and `sudo` will ask for it.

   If WSL is already installed but you have no Ubuntu, run `wsl --install -d Ubuntu` instead.

2. **Install the tools inside Ubuntu.** Open **Ubuntu** from the Start menu and run:

   ```bash
   sudo apt update
   sudo apt install -y build-essential gcc-multilib qemu-system-x86 git
   ```

3. **Get the code into your Linux home folder:**

   ```bash
   cd ~
   git clone https://github.com/mirzawajihali/operating-system.git
   cd operating-system/src
   ```

   Clone it from inside Ubuntu, not onto `C:` with Git for Windows, for two reasons. Files under `/mnt/c` build much more slowly. And Git for Windows usually converts line endings to Windows style (CRLF), which breaks `make` and the assembler.

4. **Build and run:**

   ```bash
   make
   make run
   ```

   Press `Ctrl+C` to quit QEMU. Next time, just open Ubuntu and run `cd ~/operating-system/src && make run`.

**Useful WSL tips**

- To see the project files in Windows Explorer, run `explorer.exe .` inside the folder in Ubuntu.
- To edit in VS Code, install the **WSL** extension in VS Code, then run `code .` inside the folder in Ubuntu.
- Use `make run`, not `make run-vga`. `make run` needs no window and works the same as on macOS and Linux.

**If something goes wrong**

| Problem | Fix |
|---------|-----|
| `wsl --install` fails with error `0x80370102`, or says virtualization is not enabled | Turn on virtualization (Intel VT-x, or AMD-V / SVM) in your PC's BIOS/UEFI settings, then run it again |
| `make: command not found` or `gcc: No such file or directory` | Step 2 was skipped. Run the `sudo apt install` line. |
| `qemu-system-i386: command not found` | Run `sudo apt install qemu-system-x86`. That package includes `qemu-system-i386`. |
| Errors that mention `\r` or `$'\r'` | The files have Windows line endings. Delete the folder and clone again from inside Ubuntu (step 3). |

#### Linux (Ubuntu / Debian)

```bash
sudo apt install build-essential gcc-multilib qemu-system-x86
```

The Makefile uses `i686-elf-gcc` when it is installed (macOS). Otherwise it uses the normal `gcc` with `-m32`, which is what happens on Linux and WSL.

### Build and run

```bash
git clone https://github.com/mirzawajihali/operating-system.git
cd operating-system/src
make
make run
```

Expected output:

```
========================================
    kacchiOS - Minimal Baremetal OS
========================================
[mem] pool 0x0010b000 - 0x00800000 (7124 KB free)
[sched] priority + round-robin, quantum 20 ms, aging ON
Shell started as pid 1. Type 'help' for commands.

kacchiOS>
```

Press `Ctrl+C` in the terminal to stop QEMU.

## Shell commands

| Command | Description |
|---------|-------------|
| `help` | List commands |
| `ps` | Process table (state, priority, stack, CPU time, messages, parent) |
| `sched` | Ready queue, quantum, aging, uptime, context-switch count |
| `mem` | Memory usage, free holes, live heap blocks |
| `quantum [ms]` | Show or set the time quantum |
| `aging on\|off` | Turn aging on or off |
| `bg [prio]` | Start a CPU-bound background process |
| `prio <pid> <p>` | Change priority |
| `suspend <pid>` / `resume <pid>` | Suspend or resume a process |
| `kill <pid>` | Terminate a process |
| `send <pid> <n>` | Send a message |
| `test <name>` | Run a demo: `mem`, `states`, `rr`, `prio`, `ipc`, `aging`, `fault`, `all` |

### Demo script (good for the video)

```
test mem          # stack + heap allocation, free, coalescing, best fit, auto-cleanup
test states       # every process state in one ps table
test rr           # round-robin, quantum 20 ms
quantum 100
test rr           # same test, bigger quantum -> longer turns
quantum 20
test prio         # high runs first, then medium, then low
test ipc          # producer/consumer with blocking receive
test aging        # low-priority process still gets the CPU
aging off
test aging        # without aging it starves until the hog finishes
test fault        # a process crashes, only it is killed
bg
ps
suspend 2
ps
resume 2
kill 2
mem
```

## Project structure

```
kacchiOS/
├── src/
│   ├── boot.S          # Multiboot header, boot stack, jump to kmain
│   ├── link.ld         # Linker script (kernel at 1 MB, __kernel_end)
│   ├── kernel.c        # kmain: init everything, start shell, null process
│   ├── memory.c/.h     # Memory manager (heap + stack)
│   ├── process.c/.h    # Process manager (PCB table, states, create/kill...)
│   ├── scheduler.c/.h  # Scheduler (ready queue, priority RR, quantum, aging)
│   ├── ctxsw.S         # Context switch
│   ├── ipc.c/.h        # Mailbox message passing
│   ├── interrupt.c/.h  # GDT, IDT, PIC, PIT timer, exception handler
│   ├── isr.S           # Interrupt entry stubs
│   ├── shell.c/.h      # Command shell (a normal process)
│   ├── tests.c/.h      # Demo programs
│   ├── kprintf.c/.h    # printf for the serial console
│   ├── serial.c/.h     # COM1 driver
│   ├── string.c/.h     # String/memory helpers
│   ├── io.h, types.h   # Port I/O, interrupt masking, basic types
│   └── Makefile
├── docs/
│   ├── Project_Report.pdf
│   ├── Checklist.pdf
│   └── Individual_Contribution.pdf
└── README.md
```

## Team

Series 22, Section A

| Name | Roll | GitHub | Part | Branch(es) |
|------|------|--------|------|------------|
| Suhail Ahmed Toha | 2203038 | [@SarcasticSphinx](https://github.com/SarcasticSphinx) | Memory manager: heap; integration, fixes, documents, v1.0 release | `feature/memory-heap`, `fix/*`, `test/states-ipc-demos`, `docs/report` |
| Rubaiat Islam Siam | 2203041 | [@Rubaiat-Islam-Siam](https://github.com/Rubaiat-Islam-Siam) | Process manager: table and life cycle | `feature/process-table` |
| Md Eyamin Hossan Molla | 2203045 | [@EyaminH](https://github.com/EyaminH) | Process manager: states and IPC | `feature/process-states-ipc` |
| Mirza Wajih Ali | 2203050 | [@mirzawajihali](https://github.com/mirzawajihali) | Scheduler; kernel core, interrupts, context switch, shell | `feature/scheduler`, `chore/project-setup`, `feature/interrupts-ctxsw`, `feature/shell` |
| Md Shuvo Mia | 2203052 | [@Hi-There-shuvo](https://github.com/Hi-There-shuvo) | Memory manager: stacks and clean-up | `feature/memory-stack` |

Everyone also committed their own header on `chore/interfaces`.

## Documents

| File | Contents |
|------|----------|
| [docs/Project_Report.pdf](docs/Project_Report.pdf) | Project report: design, implementation, test results |
| [docs/Checklist.pdf](docs/Checklist.pdf) | Every checklist item, where it is in the code, and the command that shows it |
| [docs/Individual_Contribution.pdf](docs/Individual_Contribution.pdf) | Who did what, with signatures |

## Makefile targets

| Command | Description |
|---------|-------------|
| `make` | Build `kernel.elf` |
| `make run` | Run in QEMU (serial console in the terminal) |
| `make run-vga` | Run with a VGA window |
| `make debug` | Start QEMU paused, waiting for GDB on port 1234 |
| `make clean` | Remove build files |

## References

- D. Comer, *Operating System Design: The Xinu Approach*, 2nd ed. (Chapters 4–9, 13)
- CSE 3202 lecture slides (Md. Farhan Shakib, RUET)
- [OSDev Wiki](https://wiki.osdev.org/)

## License

MIT, see [LICENSE](LICENSE).
