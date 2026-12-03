/* io.h - Low-level I/O port and CPU helpers */
#ifndef IO_H
#define IO_H

#include "types.h"

static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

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

#endif
