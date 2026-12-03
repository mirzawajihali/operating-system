/* memory.h - Memory manager interface
 *
 * All free memory between the end of the kernel image and MEM_POOL_END
 * is one pool, managed with a free list ("holes") kept sorted by address.
 *
 *   low address                                        high address
 *   | kernel | heap blocks grow up -->   <-- process stacks grow down |
 *
 *  - Heap  (kmalloc/kfree)          : best-fit, taken from the low end
 *  - Stack (stack_alloc/stack_free) : taken from the highest hole
 *  - Freed memory is merged with neighbouring holes (coalescing)
 *  - Every heap block remembers its owner pid, so when a process
 *    terminates all of its heap memory is given back automatically.
 */
#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define MEM_POOL_END    0x00800000   /* manage RAM up to 8 MB            */
#define MEM_ALIGN       8            /* every block is a multiple of 8   */


void  mem_init(void);

/* Heap */
void* kmalloc(uint32_t size);
int   kfree(void* ptr);

#endif