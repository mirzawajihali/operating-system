/* interrupt.h - GDT, IDT, PIC and timer (PIT) setup */
#ifndef INTERRUPT_H
#define INTERRUPT_H

#include "types.h"

void gdt_init(void);              /* our own flat code/data segments      */
void idt_init(void);              /* exception + IRQ table, PIC remapping */
void timer_init(uint32_t hz);     /* program the PIT to tick 'hz' times/s */

#endif
