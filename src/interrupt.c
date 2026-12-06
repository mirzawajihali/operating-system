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
