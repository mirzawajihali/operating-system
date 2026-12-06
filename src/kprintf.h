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
