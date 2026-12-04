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