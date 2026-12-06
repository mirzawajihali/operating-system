/* memory.h - Memory manager interface (heap + stack from one pool) */
#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define MEM_POOL_END    0x00800000   /* manage RAM up to 8 MB            */
#define MEM_ALIGN       8            /* every block is a multiple of 8   */
#define MIN_STACK       1024         /* smallest stack we hand out       */
#define DEFAULT_STACK   8192         /* default stack for a new process  */

struct mem_stats {
    uint32_t total;          /* size of the whole pool               */
    uint32_t free;           /* bytes in holes                       */
    uint32_t heap_used;      /* bytes given out by kmalloc           */
    uint32_t stack_used;     /* bytes given out by stack_alloc       */
    uint32_t holes;          /* number of free blocks                */
    uint32_t largest_hole;   /* biggest single free block            */
    uint32_t heap_blocks;    /* number of live kmalloc blocks        */
};


void  mem_init(void);

/* Heap */
void* kmalloc(uint32_t size);
int   kfree(void* ptr);
/* Stack */
void* stack_alloc(uint32_t size);
int   stack_free(void* base, uint32_t size);

/* Free every heap block owned by 'pid'. Returns number of blocks freed. */
int   mem_free_owner(int pid, uint32_t* bytes_freed);

/* Information */
void  mem_get_stats(struct mem_stats* st);
void  mem_print(void);
#endif