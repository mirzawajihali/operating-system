# Member 6: Kernel Core, Interrupts, Context Switch, Shell and Release

kacchiOS · CSE 3202 Operating Systems Sessional · RUET · [Team plan](README.md)

| | |
|---|---|
| **Name / Roll** | ______________________ / __________ |
| **Part** | Project setup and shared helpers, interrupts (GDT, IDT, PIC, timer), the context switch, the shell and demo framework, the boot sequence, integration, documents and the final release |
| **My branches** | `chore/project-setup` → `feature/interrupts-ctxsw` → `feature/shell` → `docs/report`, then the release PR `develop` → `main` |
| **Also commits to** | `chore/interfaces` (`interrupt.h`, `shell.h`, `tests.h`) |
| **Files** | `src/Makefile`, `.gitignore`, `src/types.h`, `src/io.h`, `src/string.c/.h`, `src/kprintf.c/.h`, `src/interrupt.c/.h`, `src/isr.S`, `src/ctxsw.S`, `src/serial.c/.h`, `src/shell.c/.h`, `src/tests.c/.h` (framework), `src/kernel.c`, `README.md`, `docs/` |
| **I use from others** | Every part: the shell and `kernel.c` start and control everything |
| **Others use from me** | Everyone uses `kprintf`, `irq_disable` / `irq_restore` and the string helpers. Member 5 calls `ctxsw`; my timer interrupt calls Member 5's `sched_tick`. Every member's demo plugs into my `tests.c` framework |
| **Demo** | `test fault`, `sched` (context switches), every shell command |
| **Team role** | Owner of the team repo, keeps `develop` and `main` healthy, merges PRs in the right order |

---

## 1. The job

The memory manager, process manager and scheduler cannot work without some machinery under them and around them:

- **Under them:** a clock that interrupts the CPU (preemption), a way to save one process and resume another (**context switch**), protection against interrupts while tables are changed, and a `printf`.
- **Around them:** a boot sequence that starts everything in the right order, and a **shell** to run demos.
- **For the team:** the project layout, the build, the Git setup, the merge order, the report and the release.

## 2. Starting point: what the starter repo had

The starter repo (tag `v0.0-starter`) had:

- `boot.S` and `link.ld`: Multiboot header, 16 KB boot stack, kernel at 1 MB. **Not changed by us.**
- `serial.c`: COM1 driver with `serial_putc`, `serial_puts`, `serial_getc` (busy-waiting).
- `string.c`: `strlen`, `strcmp`, `strcpy`. `io.h`: `outb`, `inb`. `types.h`: integer types and `NULL`.
- `kernel.c`: printed a banner, then looped forever echoing input ("You typed: ...").
- A `Makefile` for those 4 files.

There were **no interrupts at all** (`boot.S` runs `cli` and nothing turned them back on), no timer, no context switch and no `printf`. In this guide, starter files show only the lines I added. `boot.S`, `link.ld` and the original serial and string functions are not my work and are not shown.

## 3. Design

### 3.1 How a timer preemption works from start to end

```
Process A is running, interrupts ON
   |
   |  PIT fires IRQ0 (every 1 ms)
   v
CPU: pushes EFLAGS, CS, EIP onto A's stack, turns interrupts OFF (interrupt gate)
   |
timer_isr (isr.S): pushal             <- saves all 8 general registers of A
   |
timer_handler (interrupt.c): send EOI to the PIC
   |
sched_tick (Member 5): slice over? -> schedule() -> ctxsw(&A.saved_sp, B.saved_sp)
   |
   |   ...... process B runs. Later some schedule() picks A again ......
   |
ctxsw returns inside A -> schedule returns -> sched_tick returns -> timer_handler returns
   |
timer_isr: popal; iret                <- A's registers, EIP and EFLAGS (interrupts ON) are back
   v
Process A continues exactly where it was interrupted
```

### 3.2 Stack of a process that was preempted by the timer

```
high  | EFLAGS, CS, EIP     |  pushed by the CPU when IRQ0 arrived
      | EAX ... EDI (8)      |  pushed by pushal in timer_isr
      | return addresses     |  timer_handler -> sched_tick -> schedule
      | EFLAGS EBP EBX ESI EDI | pushed by ctxsw
low   <- saved_sp in the PCB
```

Every register of the process is somewhere on its own stack. Only the stack pointer is stored in the PCB.

### 3.3 Boot order

```
serial_init -> gdt_init -> idt_init (+PIC) -> mem_init -> proc_init -> sched_init
            -> timer_init -> create the shell -> enable interrupts -> null process loop
```

Each step needs the one before it: printing needs the serial port, interrupts need the GDT and IDT, processes need memory, the scheduler needs pid 0 to exist, the timer must not fire before the scheduler is ready.

---

## 4. From start to final: how the work was done

### Phase 1: Project setup, branch `chore/project-setup`

This was the first branch of the project. It prepares the repo so the other 5 members can start.

#### Step 1.1: Folder layout and `.gitignore`

**Commit:** `chore: move sources into src/ and add .gitignore`

```bash
mkdir src
```
```bash
git mv Makefile boot.S io.h kernel.c link.ld serial.c serial.h string.c string.h types.h src/
```
```bash
git mv Readme.md README.md
```

**File:** [`.gitignore`](../../.gitignore)

```text
*.o
*.elf
.DS_Store
```

Build output (`*.o`, `kernel.elf`) and macOS files are never committed. The repo root now holds `src/`, `docs/`, `video/`, `README.md` and `LICENSE`.

#### Step 1.2: The Makefile

**Commit:** `build: cross-compiler on macOS, header dependencies, new objects`

**Changes to the starter file** (`-` removed, `+` added):

```diff
--- starter/Makefile
+++ src/Makefile
@@ -1,8 +1,18 @@
 # Makefile for kacchiOS
-CC = gcc
-LD = ld
-AS = as
+#
+# On macOS use the i686-elf cross compiler (brew install i686-elf-gcc qemu).
+# On Linux the normal gcc with -m32 works (gcc-multilib).
+ifneq ($(shell which i686-elf-gcc 2>/dev/null),)
+  CC = i686-elf-gcc
+  LD = i686-elf-ld
+  AS = i686-elf-as
+else
+  CC = gcc
+  LD = ld
+  AS = as
+endif
 
-CFLAGS = -m32 -ffreestanding -O2 -Wall -Wextra -nostdinc \
-         -fno-builtin -fno-stack-protector -I.
+CFLAGS = -m32 -std=gnu11 -ffreestanding -O2 -Wall -Wextra -nostdinc \
+         -fno-builtin -fno-stack-protector -fno-pie -fno-pic \
+         -fno-asynchronous-unwind-tables -I.
 ASFLAGS = --32
@@ -10,3 +20,6 @@
 
-OBJS = boot.o kernel.o serial.o string.o
+OBJS = boot.o kernel.o serial.o string.o kprintf.o \
+       interrupt.o isr.o ctxsw.o \
+       memory.o process.o scheduler.o ipc.o \
+       shell.o tests.o
 
@@ -14,6 +27,6 @@
 
-kernel.elf: $(OBJS)
-	$(LD) $(LDFLAGS) -T link.ld -o $@ $^
+kernel.elf: $(OBJS) link.ld
+	$(LD) $(LDFLAGS) -T link.ld -o $@ $(OBJS)
 
-%.o: %.c
+%.o: %.c *.h
 	$(CC) $(CFLAGS) -c $< -o $@
```

| Change | Why |
|---|---|
| Use `i686-elf-gcc` when it is installed | On macOS, `gcc` is really clang with Apple's linker, which cannot produce a 32-bit ELF kernel. Linux keeps using `gcc -m32` |
| `-std=gnu11` | Same C standard on every member's compiler (we declare variables inside `for`, a C99 feature) |
| `-fno-pie -fno-pic` | The kernel runs at a fixed address (1 MB); position-independent code would need a loader |
| `-fno-asynchronous-unwind-tables` | No exception-unwind tables in a bare-metal kernel |
| `OBJS` lists every new file | memory, process, scheduler, IPC, interrupts, ctxsw, kprintf, shell, tests |
| `%.o: %.c *.h` | When a header changes, every `.c` file is rebuilt, so a changed struct never mixes with old code |
| `link.ld` is a dependency of `kernel.elf` | Changing the linker script relinks. The link line uses `$(OBJS)` instead of `$^`, because `$^` would now also pass `link.ld` to the linker as an input file |

#### Step 1.3: Shared types

**Commit:** `feat(lib): bool, OK/ERR and va_list in types.h`

**File:** [`src/types.h`, line 13](../../src/types.h#L13)

```c
typedef int      bool;
```

**File:** [`src/types.h`, lines 16–27](../../src/types.h#L16-L27)

```c
#define TRUE  1
#define FALSE 0

/* Return codes used by every kernel function */
#define OK    0
#define ERR   (-1)

/* Variable arguments (we cannot include <stdarg.h> because of -nostdinc) */
typedef __builtin_va_list va_list;
#define va_start(ap, last)  __builtin_va_start(ap, last)
#define va_arg(ap, type)    __builtin_va_arg(ap, type)
#define va_end(ap)          __builtin_va_end(ap)
```

- `bool`, `TRUE`, `FALSE` for readable code.
- `OK` / `ERR`: every kernel function returns one of these, so every member checks errors the same way.
- `va_list`: we build with `-nostdinc`, so `<stdarg.h>` is not available. The compiler's built-ins do the same job. `kprintf` needs them.

#### Step 1.4: Turning interrupts off safely

**Commit:** `feat(lib): irq_disable, irq_restore, irq_enable, cpu_halt`

**File:** [`src/io.h`, lines 17–40](../../src/io.h#L17-L40)

```c
/*
 * irq_disable / irq_restore
 * A kernel function that touches shared tables (process table, ready
 * queue, free list) must not be interrupted half way. It saves the
 * current EFLAGS, turns interrupts off, does its work and then puts the
 * old EFLAGS back (so nested calls work correctly).
 */
static inline uint32_t irq_disable(void) {
    uint32_t flags;
    __asm__ volatile ("pushfl; popl %0; cli" : "=r"(flags) : : "memory");
    return flags;
}

static inline void irq_restore(uint32_t flags) {
    __asm__ volatile ("pushl %0; popfl" : : "r"(flags) : "memory", "cc");
}

static inline void irq_enable(void) {
    __asm__ volatile ("sti" : : : "memory");
}

static inline void cpu_halt(void) {
    __asm__ volatile ("hlt");
}
```

This is the most used helper in the whole OS. Every function that changes a shared table (free list, process table, ready queue) does:

```c
uint32_t mask = irq_disable();   /* remember old EFLAGS, then cli */
... change the table ...
irq_restore(mask);               /* put the old EFLAGS back */
```

Why not just `cli` and `sti`? Because the calls **nest**. Example: `proc_create` turns interrupts off and calls `stack_alloc`, which also turns them off. With `sti` at the end of `stack_alloc`, interrupts would come back **in the middle of** `proc_create`. With `irq_restore`, the inner call restores "off", and only the outermost call restores "on".

`cpu_halt` (`hlt`) stops the CPU until the next interrupt. The null process uses it so it does not burn the CPU.

#### Step 1.5: More string helpers

**Commit:** `feat(lib): strncpy, memset, memcpy, atoi`

**File:** [`src/string.h`, lines 10–13](../../src/string.h#L10-L13)

```c
char* strncpy(char* dest, const char* src, size_t n);
void* memset(void* dest, int value, size_t n);
void* memcpy(void* dest, const void* src, size_t n);
int atoi(const char* str);
```

**File:** [`src/string.c`, lines 26–71](../../src/string.c#L26-L71)

```c
/* Copies at most n-1 characters and always terminates the string */
char* strncpy(char* dest, const char* src, size_t n) {
    size_t i = 0;
    if (n == 0) {
        return dest;
    }
    while (i < n - 1 && src[i]) {
        dest[i] = src[i];
        i++;
    }
    dest[i] = '\0';
    return dest;
}

void* memset(void* dest, int value, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    while (n--) {
        *d++ = (uint8_t)value;
    }
    return dest;
}

void* memcpy(void* dest, const void* src, size_t n) {
    uint8_t* d = (uint8_t*)dest;
    const uint8_t* s = (const uint8_t*)src;
    while (n--) {
        *d++ = *s++;
    }
    return dest;
}

/* Converts a decimal string to int. Returns -1 if it is not a number. */
int atoi(const char* str) {
    int value = 0;
    if (str == NULL || *str == '\0') {
        return -1;
    }
    while (*str) {
        if (*str < '0' || *str > '9') {
            return -1;
        }
        value = value * 10 + (*str - '0');
        str++;
    }
    return value;
}
```

- `strncpy` always ends the string with `'\0'` (unlike the C library one), so a long process name can never overflow `name[16]`.
- `memset` clears the process table and PCBs.
- `atoi` returns `-1` for anything that is not a number, so the shell can reject bad input like `kill abc`.

#### Step 1.6: `kprintf`

**Commit:** `feat(lib): kprintf for formatted output`

**File:** [`src/kprintf.h`](../../src/kprintf.h)

```c
/* kprintf.h - Formatted output to the serial console */
#ifndef KPRINTF_H
#define KPRINTF_H

#include "types.h"

/*
 * Supports: %d %u %x %s %c %p %%
 * Optional width, '-' (left align) and '0' (zero pad), e.g. %-10s %4d %08x
 */
void kprintf(const char* fmt, ...);

#endif
```

**File:** [`src/kprintf.c`](../../src/kprintf.c)

```c
/* kprintf.c - A small printf for the kernel (output goes to COM1) */
#include "kprintf.h"
#include "serial.h"
#include "string.h"
#include "io.h"

/* Print 'str' inside a field of 'width' characters */
static void put_padded(const char* str, int width, bool left, char pad) {
    int len = (int)strlen(str);
    if (!left) {
        while (len < width) { serial_putc(pad); width--; }
    }
    serial_puts(str);
    if (left) {
        while (len < width) { serial_putc(' '); width--; }
    }
}

/* Convert an unsigned number to text in the given base */
static void utoa(uint32_t value, int base, char* out) {
    char tmp[12];
    int i = 0, j = 0;
    const char* digits = "0123456789abcdef";

    do {
        tmp[i++] = digits[value % base];
        value /= base;
    } while (value);

    while (i > 0) {
        out[j++] = tmp[--i];
    }
    out[j] = '\0';
}

void kprintf(const char* fmt, ...) {
    va_list ap;
    char buf[16];

    /* One kprintf call is printed as a whole: other processes
       cannot cut into the middle of the line. */
    uint32_t mask = irq_disable();

    va_start(ap, fmt);
    while (*fmt) {
        if (*fmt != '%') {
            serial_putc(*fmt++);
            continue;
        }
        fmt++;

        /* flags and width */
        bool left = FALSE;
        char pad = ' ';
        int width = 0;
        if (*fmt == '-') { left = TRUE; fmt++; }
        if (*fmt == '0') { pad = '0'; fmt++; }
        while (*fmt >= '0' && *fmt <= '9') {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }

        switch (*fmt) {
        case 'd': {
            int v = va_arg(ap, int);
            if (v < 0) {
                buf[0] = '-';
                utoa(0u - (uint32_t)v, 10, buf + 1);
            } else {
                utoa((uint32_t)v, 10, buf);
            }
            put_padded(buf, width, left, pad);
            break;
        }
        case 'u':
            utoa(va_arg(ap, uint32_t), 10, buf);
            put_padded(buf, width, left, pad);
            break;
        case 'x':
            utoa(va_arg(ap, uint32_t), 16, buf);
            put_padded(buf, width, left, pad);
            break;
        case 'p':
            serial_puts("0x");
            utoa(va_arg(ap, uint32_t), 16, buf);
            put_padded(buf, 8, FALSE, '0');
            break;
        case 's': {
            const char* s = va_arg(ap, const char*);
            put_padded(s ? s : "(null)", width, left, ' ');
            break;
        }
        case 'c':
            serial_putc((char)va_arg(ap, int));
            break;
        case '%':
            serial_putc('%');
            break;
        default:            /* unknown format: print it as it is */
            serial_putc('%');
            serial_putc(*fmt);
            break;
        }
        if (*fmt) fmt++;
    }
    va_end(ap);

    irq_restore(mask);
}
```

- Supports `%d %u %x %s %c %p %%`, a width, `-` (left align) and `0` (zero pad). That is enough for the `ps`, `mem` and `sched` tables.
- `utoa` converts a number to text by repeated division, writing digits backwards and then reversing them.
- The **whole call runs with interrupts off**. Without that, a timer switch in the middle of a line would mix the output of two processes on the same line.

### Phase 2: Interfaces, branch `chore/interfaces`

Each member committed their own header on this branch. Mine:

**Commit:** `feat(irq): interrupt interface`, `feat(shell): shell and tests interface`

**File:** [`src/interrupt.h`](../../src/interrupt.h)

```c
/* interrupt.h - GDT, IDT, PIC and timer (PIT) setup */
#ifndef INTERRUPT_H
#define INTERRUPT_H

#include "types.h"

void gdt_init(void);              /* our own flat code/data segments      */
void idt_init(void);              /* exception + IRQ table, PIC remapping */
void timer_init(uint32_t hz);     /* program the PIT to tick 'hz' times/s */

#endif
```

**File:** [`src/shell.h`](../../src/shell.h)

```c
/* shell.h - Command shell (runs as its own process) */
#ifndef SHELL_H
#define SHELL_H

#define SHELL_PRIO   50

void shell_main(int arg);

#endif
```

**File:** [`src/tests.h`](../../src/tests.h)

```c
/* tests.h - Demo programs that show each part of the OS working */
#ifndef TESTS_H
#define TESTS_H

/* name: mem | rr | prio | aging | ipc | states | fault | all
   Returns 0 on success, -1 if the name is unknown. */
int  run_test(const char* name);

/* Start a CPU-bound background process (for kill/suspend/resume demos) */
int  start_background(int prio);

#endif
```

After this branch was merged, every `.c` file of every member could be compiled on its own (`make memory.o` etc.) even before the others were written.

### Phase 3a: Interrupts and context switch, branch `feature/interrupts-ctxsw`

#### Step 3.1: Our own GDT

**Commit:** `feat(irq): load our own GDT`

**File:** [`src/interrupt.c`, lines 1–49](../../src/interrupt.c#L1-L49)

```c
/* interrupt.c - GDT, IDT, PIC and timer setup
 *
 * Preemption needs a clock: the PIT (Programmable Interval Timer) is set
 * to interrupt 1000 times per second. Each interrupt calls sched_tick(),
 * which counts down the time slice of the running process.
 */
#include "interrupt.h"
#include "scheduler.h"
#include "process.h"
#include "kprintf.h"
#include "io.h"

/* ------------------------------------------------------------------ GDT */

struct gdt_entry {
    uint16_t limit_low;
    uint16_t base_low;
    uint8_t  base_mid;
    uint8_t  access;
    uint8_t  granularity;
    uint8_t  base_high;
} __attribute__((packed));

struct table_ptr {
    uint16_t limit;
    uint32_t base;
} __attribute__((packed));

/* null, kernel code (0x08), kernel data (0x10): flat 0 - 4 GB */
static struct gdt_entry gdt[3] = {
    { 0, 0, 0, 0x00, 0x00, 0 },
    { 0xFFFF, 0, 0, 0x9A, 0xCF, 0 },
    { 0xFFFF, 0, 0, 0x92, 0xCF, 0 },
};

void gdt_init(void) {
    struct table_ptr gp = { sizeof(gdt) - 1, (uint32_t)gdt };
    __asm__ volatile (
        "lgdt %0\n\t"
        "ljmp $0x08, $1f\n"         /* reload CS */
        "1:\n\t"
        "movw $0x10, %%ax\n\t"      /* reload data segments */
        "movw %%ax, %%ds\n\t"
        "movw %%ax, %%es\n\t"
        "movw %%ax, %%fs\n\t"
        "movw %%ax, %%gs\n\t"
        "movw %%ax, %%ss\n\t"
        : : "m"(gp) : "eax", "memory");
}
```

- The bootloader leaves some GDT behind, but we do not know where it is and we must not depend on it. The IDT entries below need a known code segment (`0x08`).
- Three entries: the required null entry, a code segment (`0x08`) and a data segment (`0x10`). Both cover all 4 GB from address 0 ("flat"), so addresses are just addresses.
  - Access `0x9A` = present, ring 0, code, readable. `0x92` = present, ring 0, data, writable.
  - Granularity `0xCF` = 4 KB units and 32-bit mode, so limit `0xFFFFF` × 4 KB = 4 GB.
- `lgdt` loads the table. A far jump `ljmp $0x08` reloads `CS`; then all data segment registers are loaded with `0x10`.

#### Step 3.2: IDT, exception stubs and the PIC

**Commit:** `feat(irq): IDT, exception stubs and PIC remapping`

**File:** [`src/interrupt.c`, lines 51–106](../../src/interrupt.c#L51-L106)

```c
/* ------------------------------------------------------------------ IDT */

struct idt_entry {
    uint16_t offset_low;
    uint16_t selector;
    uint8_t  zero;
    uint8_t  type;
    uint16_t offset_high;
} __attribute__((packed));

static struct idt_entry idt[256];

extern uint32_t exception_stubs[32];   /* isr.S */
extern void timer_isr(void);           /* isr.S */
extern void ignore_isr(void);          /* isr.S */

static void idt_set(int n, uint32_t handler) {
    idt[n].offset_low  = handler & 0xFFFF;
    idt[n].selector    = 0x08;          /* kernel code segment */
    idt[n].zero        = 0;
    idt[n].type        = 0x8E;          /* present, ring 0, 32-bit interrupt gate */
    idt[n].offset_high = (handler >> 16) & 0xFFFF;
}

/* The 8259 PIC sends IRQ 0-15 to vectors 8-15 by default, which clash
   with CPU exceptions. Move them to 32-47 and only allow IRQ0 (timer). */
#define PIC1_CMD   0x20
#define PIC1_DATA  0x21
#define PIC2_CMD   0xA0
#define PIC2_DATA  0xA1
#define IRQ_BASE   32

static void pic_remap(void) {
    outb(PIC1_CMD, 0x11);       /* start initialisation */
    outb(PIC2_CMD, 0x11);
    outb(PIC1_DATA, IRQ_BASE);  /* master: IRQ 0-7  -> 32-39 */
    outb(PIC2_DATA, IRQ_BASE + 8); /* slave: IRQ 8-15 -> 40-47 */
    outb(PIC1_DATA, 0x04);      /* slave is on IRQ2 */
    outb(PIC2_DATA, 0x02);
    outb(PIC1_DATA, 0x01);      /* 8086 mode */
    outb(PIC2_DATA, 0x01);
    outb(PIC1_DATA, 0xFE);      /* mask everything except IRQ0 */
    outb(PIC2_DATA, 0xFF);
}

void idt_init(void) {
    int i;
    for (i = 0; i < 32; i++)  idt_set(i, exception_stubs[i]);
    for (i = 32; i < 256; i++) idt_set(i, (uint32_t)ignore_isr);
    idt_set(IRQ_BASE + 0, (uint32_t)timer_isr);

    pic_remap();

    struct table_ptr ip = { sizeof(idt) - 1, (uint32_t)idt };
    __asm__ volatile ("lidt %0" : : "m"(ip));
}
```

**File:** [`src/isr.S`, lines 17–77](../../src/isr.S#L17-L77)

```asm
/* Any other (masked or spurious) hardware interrupt: ignore it */
.global ignore_isr
ignore_isr:
    iret

/* CPU exceptions 0..31: push the vector number and call the C handler.
   The handler never returns. */
.macro EXCEPTION num
exc_\num:
    cli
    pushl   $\num
    jmp     exc_common
.endm

EXCEPTION 0
EXCEPTION 1
EXCEPTION 2
EXCEPTION 3
EXCEPTION 4
EXCEPTION 5
EXCEPTION 6
EXCEPTION 7
EXCEPTION 8
EXCEPTION 9
EXCEPTION 10
EXCEPTION 11
EXCEPTION 12
EXCEPTION 13
EXCEPTION 14
EXCEPTION 15
EXCEPTION 16
EXCEPTION 17
EXCEPTION 18
EXCEPTION 19
EXCEPTION 20
EXCEPTION 21
EXCEPTION 22
EXCEPTION 23
EXCEPTION 24
EXCEPTION 25
EXCEPTION 26
EXCEPTION 27
EXCEPTION 28
EXCEPTION 29
EXCEPTION 30
EXCEPTION 31

exc_common:
    call    exception_handler   /* argument = vector number on the stack */
1:  cli
    hlt
    jmp     1b

/* Table of the 32 exception entry points, used by idt_init() */
.section .rodata
.global exception_stubs
exception_stubs:
    .long exc_0,  exc_1,  exc_2,  exc_3,  exc_4,  exc_5,  exc_6,  exc_7
    .long exc_8,  exc_9,  exc_10, exc_11, exc_12, exc_13, exc_14, exc_15
    .long exc_16, exc_17, exc_18, exc_19, exc_20, exc_21, exc_22, exc_23
    .long exc_24, exc_25, exc_26, exc_27, exc_28, exc_29, exc_30, exc_31
```

- **IDT:** 256 entries. Vectors 0–31 (CPU exceptions) go to 32 small stubs, vector 32 to the timer, everything else to `ignore_isr`.
  - Type `0x8E` = present, ring 0, **32-bit interrupt gate**. An interrupt gate turns interrupts off when it is entered. That is exactly what Member 5's `schedule()` needs.
- **PIC remapping:** by default the PIC sends IRQ 0–7 to vectors 8–15, which are CPU exception numbers (8 = double fault). The four initialisation words move IRQ 0–15 to vectors 32–47. Then everything is masked except IRQ0 (the timer). The keyboard is not used: input comes from the serial port.
- **Exception stubs:** a macro writes 32 stubs. Each one turns interrupts off, pushes its vector number and jumps to `exc_common`, which calls the C handler. `exception_stubs` is a table of their addresses that `idt_init` reads.

#### Step 3.3: The timer at 1000 Hz

**Commit:** `feat(irq): PIT timer at 1000 Hz and timer interrupt entry`

**File:** [`src/interrupt.c`, lines 108–122](../../src/interrupt.c#L108-L122)

```c
/* ---------------------------------------------------------------- timer */

void timer_init(uint32_t hz) {
    uint32_t divisor = 1193182 / hz;     /* PIT input clock is 1.193182 MHz */
    outb(0x43, 0x36);                    /* channel 0, lo/hi byte, square wave */
    outb(0x40, divisor & 0xFF);
    outb(0x40, (divisor >> 8) & 0xFF);
}

/* Called from timer_isr (isr.S) */
void timer_handler(void) {
    outb(PIC1_CMD, 0x20);       /* End Of Interrupt first: we may switch
                                   process and not come back here soon */
    sched_tick();
}
```

**File:** [`src/isr.S`, lines 1–15](../../src/isr.S#L1-L15)

```asm
/* isr.S - Low level interrupt entry points */

.text

/* IRQ0: timer. Save all registers, run the C handler, restore, return.
   The C handler may call schedule(), which can switch to another
   process; this process then finishes the 'popal; iret' later, when it
   is chosen again. */
.global timer_isr
timer_isr:
    pushal
    cld
    call    timer_handler
    popal
    iret
```

- **PIT:** its input clock is 1,193,182 Hz. Divisor `1193182 / 1000 = 1193` gives about 1000 interrupts per second, so **1 tick = 1 ms**. Command `0x36` = channel 0, low byte then high byte, square-wave mode.
- **`timer_isr`:** `pushal` saves all 8 general registers, `cld` clears the direction flag (the C compiler expects it clear), call the C handler, then `popal` and `iret` (which also restores EIP, CS and EFLAGS with interrupts on).
- **`timer_handler`:** sends **End Of Interrupt (EOI) first**, then calls `sched_tick()` (Member 5).
  - Why first? `sched_tick` may switch to another process, and this function may not return for a long time. Until the PIC gets the EOI, it sends **no more timer interrupts**, so preemption would stop for the whole system.

#### Step 3.4: Exceptions kill only the faulting process

**Commit:** `feat(irq): exception handler kills only the faulting process`

**File:** [`src/interrupt.c`, lines 124–146](../../src/interrupt.c#L124-L146)

```c
/* ----------------------------------------------------------- exceptions */

static const char* exception_name(int v) {
    switch (v) {
    case 0:  return "divide by zero";
    case 6:  return "invalid opcode";
    case 8:  return "double fault";
    case 13: return "general protection fault";
    case 14: return "page fault";
    default: return "cpu exception";
    }
}

/* Called from isr.S. A faulting user process is killed; if the null
   process faults the whole system stops. */
void exception_handler(int vector) {
    kprintf("\n*** %s (vector %d) in pid %d (%s)\n",
            exception_name(vector), vector, current_pid, proc_getname(current_pid));
    if (current_pid != NULL_PID) {
        proc_kill(current_pid);     /* switches away, never returns */
    }
    kprintf("*** system halted\n");
}
```

- Prints which exception happened and in which process.
- If a normal process faulted, `proc_kill` (Member 3) removes it and switches to another process; the OS keeps running.
- Only if the null process faults is the system halted (there would be nothing left to run).
- Some exceptions (8, 10–14, 17) also push an error code. The stubs do not remove it, which is fine because the handler **never returns** to the faulting code.

#### Step 3.5: The context switch

**Commit:** `feat(sched): context switch in assembly`

**File:** [`src/ctxsw.S`](../../src/ctxsw.S)

```asm
/* ctxsw.S - Context switch
 *
 *   void ctxsw(uint32_t **save_sp, uint32_t *load_sp);
 *
 * 1. Push the registers that a C function must preserve (EFLAGS, EBP,
 *    EBX, ESI, EDI) on the stack of the OLD process.
 * 2. Store the old stack pointer in *save_sp (old process's PCB).
 * 3. Load the stack pointer of the NEW process.
 * 4. Pop the same registers from the new stack and 'ret'.
 *
 * EAX, ECX and EDX are not saved: the C calling convention says the
 * caller of ctxsw does not expect them to survive a function call.
 * The return address left on the stack by 'call ctxsw' is the place
 * where the old process will continue when it is chosen again.
 *
 * Stack of a switched-out process (low address at the bottom):
 *
 *      | load_sp       |  +28
 *      | save_sp       |  +24
 *      | return addr   |  +20
 *      | EFLAGS        |  +16
 *      | EBP           |  +12
 *      | EBX           |  +8
 *      | ESI           |  +4
 *      | EDI           |  <- saved stack pointer
 */
.text
.global ctxsw

ctxsw:
    pushfl                      /* save flags (includes interrupt flag) */
    pushl   %ebp
    pushl   %ebx
    pushl   %esi
    pushl   %edi

    movl    24(%esp), %eax      /* eax = save_sp                        */
    movl    %esp, (%eax)        /* *save_sp = esp   (old process saved) */
    movl    28(%esp), %esp      /* esp = load_sp    (switch stacks!)    */

    popl    %edi                /* restore the new process's registers  */
    popl    %esi
    popl    %ebx
    popl    %ebp
    popfl
    ret                         /* continue where the new process stopped */
```

`ctxsw(save_sp, load_sp)` is called by Member 5's `schedule()`:

1. Push EFLAGS, EBP, EBX, ESI, EDI on the **old** process's stack.
2. After 5 pushes (20 bytes), the return address is at `20(%esp)`, `save_sp` at `24(%esp)` and `load_sp` at `28(%esp)`.
3. `*save_sp = esp`: the old stack pointer goes into the old PCB.
4. `esp = load_sp`: **this one instruction is the switch**. From now on we are on the new process's stack.
5. Pop the same 5 values from the new stack and `ret`, which jumps to the address saved on the new stack: the place where the new process called `ctxsw` earlier (or `proc_start` for a brand-new process, see Member 3's guide).

Why only these registers? The C calling convention says EAX, ECX and EDX may be destroyed by any function call, so the caller of `ctxsw` does not expect them to survive. EBX, ESI, EDI, EBP must be kept. EFLAGS is saved so each process keeps its own interrupt flag. If the switch happens inside the timer interrupt, `pushal` in `timer_isr` has already saved **all** registers, so a preempted process loses nothing.

### Phase 3b: Shell and demo framework, branch `feature/shell`

I merged this branch early, right after `feature/interrupts-ctxsw`, because it creates `tests.c`. Every other member then added their own demo to `tests.c` at the end of their branch.

#### Step 3.6: Non-blocking serial read

**Commit:** `feat(serial): non-blocking serial_can_read`

**File:** [`src/serial.h`, line 11](../../src/serial.h#L11)

```c
int  serial_can_read(void);
```

**File:** [`src/serial.c`, lines 62–67](../../src/serial.c#L62-L67)

```c
/* Non-blocking check: returns 1 if a character is waiting to be read.
   The shell uses this so it can sleep (and let other processes run)
   instead of spinning inside serial_getc(). */
int serial_can_read(void) {
    return serial_received() ? 1 : 0;
}
```

The starter's `serial_getc` waits in a busy loop until a key arrives. In a multitasking OS that would burn the shell's whole time slice while it does nothing. `serial_can_read` lets the shell check first, and sleep if there is no key.

#### Step 3.7: The shell

**Commit:** `feat(shell): command shell running as a process`

**File:** [`src/shell.c`](../../src/shell.c)

```c
/* shell.c - A small command shell to drive and demonstrate the OS */
#include "shell.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "ipc.h"
#include "tests.h"
#include "serial.h"
#include "kprintf.h"
#include "string.h"

#define LINE_MAX  128
#define MAX_ARGS  4

/* Read one line. While no key is pressed the shell SLEEPS, so other
   processes can use the CPU (instead of busy-waiting in serial_getc). */
static void read_line(char* line) {
    int pos = 0;
    for (;;) {
        if (!serial_can_read()) {
            proc_sleep(10);
            continue;
        }
        char c = serial_getc();
        if (c == '\r' || c == '\n') {
            line[pos] = '\0';
            kprintf("\n");
            return;
        } else if ((c == '\b' || c == 0x7F) && pos > 0) {
            pos--;
            kprintf("\b \b");
        } else if (c >= 32 && c < 127 && pos < LINE_MAX - 1) {
            line[pos++] = c;
            kprintf("%c", c);
        }
    }
}

/* Split the line into words. Returns the number of words. */
static int split(char* line, char* argv[]) {
    int argc = 0;
    while (*line && argc < MAX_ARGS) {
        while (*line == ' ') *line++ = '\0';
        if (*line == '\0') break;
        argv[argc++] = line;
        while (*line && *line != ' ') line++;
    }
    while (*line == ' ') *line++ = '\0';
    return argc;
}

static void help(void) {
    kprintf("Commands:\n");
    kprintf("  help                 show this list\n");
    kprintf("  ps                   show the process table\n");
    kprintf("  sched                show ready queue and scheduler settings\n");
    kprintf("  mem                  show memory usage and free holes\n");
    kprintf("  quantum [ms]         show or set the time quantum\n");
    kprintf("  aging on|off         turn aging on or off\n");
    kprintf("  bg [prio]            start a CPU-bound background process\n");
    kprintf("  prio <pid> <prio>    change the priority of a process\n");
    kprintf("  suspend <pid>        suspend a process\n");
    kprintf("  resume <pid>         resume a suspended process\n");
    kprintf("  kill <pid>           terminate a process\n");
    kprintf("  send <pid> <number>  send a message to a process\n");
    kprintf("  test <name>          run a demo: mem rr prio aging ipc states fault all\n");
}

/* Parse a pid argument and print an error if it is wrong */
static int get_pid(int argc, char* argv[]) {
    if (argc < 2) {
        kprintf("usage: %s <pid>\n", argv[0]);
        return ERR;
    }
    int pid = atoi(argv[1]);
    if (!proc_exists(pid)) {
        kprintf("no such process: %s\n", argv[1]);
        return ERR;
    }
    return pid;
}

static void report(int rc, const char* what, int pid) {
    if (rc == ERR) kprintf("%s %d failed\n", what, pid);
    else           kprintf("%s %d: ok\n", what, pid);
}

static void run_command(int argc, char* argv[]) {
    const char* cmd = argv[0];
    int pid;

    if (strcmp(cmd, "help") == 0) {
        help();
    } else if (strcmp(cmd, "ps") == 0) {
        proc_print_table();
    } else if (strcmp(cmd, "sched") == 0) {
        sched_print_queue();
    } else if (strcmp(cmd, "mem") == 0) {
        mem_print();
    } else if (strcmp(cmd, "quantum") == 0) {
        if (argc > 1) {
            int ms = atoi(argv[1]);
            if (ms <= 0 || ms > MAX_QUANTUM) {
                kprintf("quantum must be 1..%d ms\n", MAX_QUANTUM);
                return;
            }
            sched_set_quantum(ms);
        }
        kprintf("time quantum = %u ms\n", sched_get_quantum());
    } else if (strcmp(cmd, "aging") == 0) {
        if (argc > 1 && strcmp(argv[1], "on") == 0)  sched_set_aging(TRUE);
        if (argc > 1 && strcmp(argv[1], "off") == 0) sched_set_aging(FALSE);
        kprintf("aging is %s\n", sched_get_aging() ? "ON" : "OFF");
    } else if (strcmp(cmd, "bg") == 0) {
        int prio = (argc > 1) ? atoi(argv[1]) : 5;
        pid = start_background(prio);
        if (pid == ERR) kprintf("could not create process (prio must be %d..%d)\n", MIN_PRIO, MAX_PRIO);
        else            kprintf("started 'busy' as pid %d with priority %d\n", pid, prio);
    } else if (strcmp(cmd, "prio") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        int prio = (argc > 2) ? atoi(argv[2]) : -1;
        int old = proc_setprio(pid, prio);
        if (old == ERR) kprintf("priority must be %d..%d\n", MIN_PRIO, MAX_PRIO);
        else            kprintf("pid %d priority %d -> %d\n", pid, old, prio);
    } else if (strcmp(cmd, "suspend") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        if (pid == proc_getpid()) { kprintf("the shell can't suspend itself\n"); return; }
        report(proc_suspend(pid), "suspend", pid);
    } else if (strcmp(cmd, "resume") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        report(proc_resume(pid), "resume", pid);
    } else if (strcmp(cmd, "kill") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        if (pid == proc_getpid()) { kprintf("the shell can't kill itself\n"); return; }
        if (pid == NULL_PID)      { kprintf("the null process can't be killed\n"); return; }
        report(proc_kill(pid), "kill", pid);
    } else if (strcmp(cmd, "send") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        int value = (argc > 2) ? atoi(argv[2]) : 0;
        report(msg_send(pid, value), "send to", pid);
    } else if (strcmp(cmd, "test") == 0) {
        if (argc < 2 || run_test(argv[1]) == ERR) {
            kprintf("usage: test mem|rr|prio|aging|ipc|states|fault|all\n");
        }
    } else {
        kprintf("unknown command '%s' (type 'help')\n", cmd);
    }
}

void shell_main(int arg) {
    (void)arg;
    char line[LINE_MAX];
    char* argv[MAX_ARGS];

    kprintf("Shell started as pid %d. Type 'help' for commands.\n\n", proc_getpid());
    for (;;) {
        kprintf("kacchiOS> ");
        read_line(line);
        int argc = split(line, argv);
        if (argc > 0) {
            run_command(argc, argv);
        }
    }
}
```

- The shell is a **normal process** (pid 1, priority 50), not part of the kernel. It can be preempted like any other process.
- `read_line` is the starter's echo loop, moved here and changed: when no key is waiting it calls `proc_sleep(10)` (Member 4), so the shell is `SLEEPING` most of the time and other processes get the CPU.
- `split` cuts the line into at most 4 words. `run_command` compares the first word with each command and calls the right function of Members 1 to 5.
- `get_pid` checks the pid with `proc_exists` before using it. The shell refuses to kill or suspend itself and to kill the null process.

#### Step 3.8: The demo framework and the fault demo

**Commit:** `test: demo framework (cpu_work, wait_for, run_test) and fault demo`

**File:** [`src/tests.c`, lines 1–45](../../src/tests.c#L1-L45)

```c
/* tests.c - Demo programs for the memory manager, process manager,
 *           scheduler and IPC. Started from the shell with "test <name>".
 *
 * The shell runs at priority 50, so the demo processes only start when
 * the shell goes to sleep inside wait_for().
 */
#include "tests.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "ipc.h"
#include "kprintf.h"
#include "string.h"

/* Use the CPU for 'ms' milliseconds of this process's own CPU time.
   Unlike proc_sleep, this keeps the CPU busy, so only the timer
   (preemption) can take the CPU away. */
static void cpu_work(uint32_t ms) {
    volatile uint32_t* used = &proc_table[proc_getpid()].cpu_ticks;
    uint32_t start = *used;
    while (*used - start < ms) {
        /* busy */
    }
}

/* The shell waits until all given processes are finished.
   Every child sends its parent a message when it terminates, so the
   shell simply blocks in msg_recv() (state WAITING) between checks and
   does not disturb the scheduling of the demo processes. */
static void wait_for(int* pids, int n) {
    while (msg_try_recv(NULL, NULL) == OK) {
        /* throw away old messages */
    }
    for (;;) {
        bool alive = FALSE;
        for (int i = 0; i < n; i++) {
            if (pids[i] >= 0 && proc_exists(pids[i])) alive = TRUE;
        }
        if (!alive) {
            proc_reap();                /* give back their stacks now */
            return;
        }
        msg_recv(NULL);
    }
}
```

**File:** [`src/tests.c`, lines 179–186](../../src/tests.c#L179-L186)

```c
/* Executes an invalid instruction: the CPU raises exception 6 and the
   kernel kills only this process */
static void fault_proc(int arg) {
    (void)arg;
    kprintf("   [faulty] about to execute an invalid instruction...\n");
    __asm__ volatile ("ud2");
    kprintf("   [faulty] this line is never printed\n");
}
```

**File:** [`src/tests.c`, lines 256–276](../../src/tests.c#L256-L276)

```c
static void test_fault(void) {
    kprintf("\n== Exception test: a process crashes, the OS keeps running ==\n");
    int pid = proc_create(fault_proc, 0, "faulty", 20, DEFAULT_STACK);
    wait_for(&pid, 1);
}

int run_test(const char* name) {
    if      (strcmp(name, "mem") == 0)    test_mem();
    else if (strcmp(name, "rr") == 0)     test_rr();
    else if (strcmp(name, "prio") == 0)   test_prio();
    else if (strcmp(name, "aging") == 0)  test_aging();
    else if (strcmp(name, "ipc") == 0)    test_ipc();
    else if (strcmp(name, "states") == 0) test_states();
    else if (strcmp(name, "fault") == 0)  test_fault();
    else if (strcmp(name, "all") == 0) {
        test_mem(); test_states(); test_rr(); test_prio(); test_ipc(); test_aging();
    }
    else return ERR;
    kprintf("== test finished ==\n");
    return OK;
}
```

- **`cpu_work(ms)`** keeps the CPU busy until **this process** has used `ms` milliseconds of CPU time (its own `cpu_ticks`). Waiting on the wall clock would be wrong, because the process also counts time while others run. `volatile` because the timer interrupt changes `cpu_ticks` behind the compiler's back.
- **`wait_for(pids, n)`**: the shell must wait for demo processes to finish without stealing CPU from them. It blocks in `msg_recv` (Member 4) and wakes up when a child ends (the exit notice from `proc_kill`). Then it calls `proc_reap` so their stacks are back before the next `mem`.
- **`run_test`**: one line per demo. I wrote the dispatcher with `fault`; each member added their own line in their branch (`mem`, `rr`, `prio`, `aging`, `ipc`, `states`). The version above is the final one.
- **`test fault`**: `ud2` is an instruction that is guaranteed to be invalid, so the CPU raises exception 6. My exception handler kills only that process and the shell keeps working.

#### Step 3.9: The boot sequence

**Commit:** `feat(kernel): boot sequence, shell process and null process`

**File:** [`src/kernel.c`](../../src/kernel.c)

```c
/* kernel.c - Kernel entry point and the null process */
#include "types.h"
#include "serial.h"
#include "kprintf.h"
#include "interrupt.h"
#include "memory.h"
#include "process.h"
#include "scheduler.h"
#include "shell.h"
#include "io.h"

void kmain(void) {
    /* Initialize hardware */
    serial_init();

    kprintf("\n");
    kprintf("========================================\n");
    kprintf("    kacchiOS - Minimal Baremetal OS\n");
    kprintf("========================================\n");

    gdt_init();                 /* segments                         */
    idt_init();                 /* exceptions + timer interrupt      */
    mem_init();                 /* memory manager                    */
    proc_init();                /* process table, we become pid 0    */
    sched_init();               /* ready queue, quantum, aging       */
    timer_init(TIMER_HZ);       /* 1 tick = 1 ms                     */

    kprintf("[sched] priority + round-robin, quantum %u ms, aging %s\n",
            sched_get_quantum(), sched_get_aging() ? "ON" : "OFF");

    /* The shell is a normal process. It has a higher priority than the
       null process, so it starts running right away. */
    if (proc_create(shell_main, 0, "shell", SHELL_PRIO, 16384) == ERR) {
        kprintf("could not start the shell\n");
    }

    /* Null process: runs only when no other process is ready.
       It must never sleep or block, so it just halts until the
       next interrupt. */
    irq_enable();
    for (;;) {
        cpu_halt();
    }
}
```

The starter `kmain` was an echo loop. Now it:

1. Sets up the serial port and prints the banner (with `kprintf`).
2. Calls the init functions in the order of section 3.3.
3. Creates the shell with a 16 KB stack. The shell (50) is more important than the running code (pid 0, priority 0), so `proc_create` → `sched_wakeup` → `schedule()` **switches to the shell immediately**. The shell's first stack frame has EFLAGS `0x202`, so it runs with interrupts on and the timer starts preempting from that moment.
4. When the shell first sleeps (waiting for a key), the scheduler comes back to pid 0, which finishes `proc_create`, turns interrupts on, and from then on only runs `hlt` in a loop: this is the **null process**.

### Phase 4 and 5: Integration

Members 2 and 4 merged last (Phase 4). With everything in `develop` I did the first full build and boot:

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
cd src && make clean && make && make run
```

Then I ran every demo (`test all`, `test fault`) and the hand-tested commands from each guide. If a demo failed, the owner of that part fixed it on a `fix/<what>` branch with its own PR into `develop`.

### Phase 6: Documents and release

**Branch:** `docs/report`

| Commit | What |
|---|---|
| `docs: rewrite README for the finished OS` | `README.md`: features, build, shell commands, demo script |
| `docs: project report` | `docs/Project_Report.md`: design of every part (each member wrote their section) |
| `docs: checklist with where and how to demo` | `docs/Checklist.md` |
| `docs: individual contribution` | `docs/Individual_Contribution.md` |
| `docs: team guides` | `docs/team/` (this folder) |
| `docs: demo video` | `video/` |

**Release:**

1. PR `develop` → `main`, titled `Release v1.0`, approved by all members.
2. Tag the submitted version:

```bash
git switch main
```
```bash
git pull origin main
```
```bash
git tag -a v1.0 -m "kacchiOS v1.0: memory manager, process manager, scheduler"
```
```bash
git push origin v1.0
```

---

## 5. My branches from start to merge

```
chore/project-setup       chore: move sources into src/ and add .gitignore
                          build: cross-compiler on macOS, header dependencies, new objects
                          feat(lib): bool, OK/ERR and va_list in types.h
                          feat(lib): irq_disable, irq_restore, irq_enable, cpu_halt
                          feat(lib): strncpy, memset, memcpy, atoi
                          feat(lib): kprintf for formatted output
chore/interfaces          feat(irq): interrupt interface
                          feat(shell): shell and tests interface
feature/interrupts-ctxsw  feat(irq): load our own GDT
                          feat(irq): IDT, exception stubs and PIC remapping
                          feat(irq): PIT timer at 1000 Hz and timer interrupt entry
                          feat(irq): exception handler kills only the faulting process
                          feat(sched): context switch in assembly
feature/shell             feat(serial): non-blocking serial_can_read
                          feat(shell): command shell running as a process
                          test: demo framework (cpu_work, wait_for, run_test) and fault demo
                          feat(kernel): boot sequence, shell process and null process
docs/report               docs: README, report, checklist, contribution, team guides, video
develop -> main           Release v1.0 (tag v1.0)
```

For each branch:

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c <branch name>
```

Compile on their own before the PR (full linking only works once every part is merged):

```bash
cd src && make interrupt.o isr.o ctxsw.o kprintf.o shell.o tests.o kernel.o
```

Reviewers: Member 5 for `feature/interrupts-ctxsw` (the scheduler calls `ctxsw`), any member for the others.

## 6. Testing my part

In `src/`: `make && make run`.

The linker prints `warning: kernel.elf has a LOAD segment with RWX permissions`. It comes from the starter's `link.ld`, which puts code and data in one segment. It is harmless here: kacchiOS has no paging, so there are no page permissions to enforce. Real QEMU output:

```
========================================
    kacchiOS - Minimal Baremetal OS
========================================
[mem] pool 0x0010b000 - 0x00800000 (7124 KB free)
[sched] priority + round-robin, quantum 20 ms, aging ON
Shell started as pid 1. Type 'help' for commands.

kacchiOS> test fault
== Exception test: a process crashes, the OS keeps running ==
   [faulty] about to execute an invalid instruction...

*** invalid opcode (vector 6) in pid 2 (faulty)
[kernel] pid 2 (faulty) terminated: stack 8192 B + 0 heap block(s) 0 B released
== test finished ==
kacchiOS> sched
Running : pid 1 (shell)
Ready   : 0(p0)
Policy  : priority + round-robin, quantum 20 ms, aging ON
Uptime  : ... ms, context switches: ...
```

The context-switch count keeps going up even when you type nothing: while it waits for a key, the shell sleeps 10 ms at a time, and every sleep and wake-up is a switch to the null process and back.

## 7. Viva questions

**Q: Why did you load your own GDT?**\
The bootloader's GDT is at an unknown place and could be overwritten. The IDT needs a known code segment selector (`0x08`). We load a flat GDT with one code and one data segment covering all 4 GB.

**Q: Why remap the PIC?**\
By default IRQ 0–7 use vectors 8–15, which are also CPU exception numbers. A timer tick would look like a double fault. We move IRQs to vectors 32–47.

**Q: Why is the EOI sent before calling the scheduler?**\
The handler may switch to another process and not return for a long time. The PIC sends no new timer interrupts until it gets the EOI, so preemption would stop.

**Q: What does `ctxsw` save and why not all registers?**\
EFLAGS, EBP, EBX, ESI, EDI: the registers a C function must preserve, plus the flags. EAX, ECX, EDX can be changed by any function call anyway. When the switch happens in the timer interrupt, `pushal` has already saved every register on the process's stack.

**Q: Which instruction actually switches the process?**\
`movl 28(%esp), %esp`: loading the new process's stack pointer. Everything after it pops from the new stack, and `ret` continues the new process.

**Q: Why `irq_disable` / `irq_restore` instead of `cli` / `sti`?**\
Kernel functions call each other while interrupts are off. `sti` at the end of an inner function would turn interrupts on too early. `irq_restore` puts back the flag that was there before, so only the outermost call turns them on again.

**Q: How does the OS survive a crashing process?**\
Every CPU exception goes to `exception_handler`, which kills the current process with `proc_kill` and switches to another one. Only a fault in the null process halts the system.

**Q: The shell has priority 50. Why doesn't it block every other process?**\
It sleeps 10 ms whenever no key is waiting, and blocks in `msg_recv` while a demo runs. A process that is sleeping or waiting is not in the ready queue.

**Q: How does a timer interrupt turn into a context switch?**\
IRQ0 → `timer_isr` saves all registers → `timer_handler` sends EOI → `sched_tick` sees the slice is over → `schedule()` → `ctxsw`. The interrupted process stays frozen inside `ctxsw` until it is picked again, then returns all the way back and leaves the interrupt with `popal; iret`.
