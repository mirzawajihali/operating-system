/* memory.c - Memory manager (heap + stack allocation)
 *
 * Free memory is kept as a singly linked list of "holes", sorted by
 * address. The header of each hole is stored inside the hole itself.
 *
 *   kmalloc     -> best fit (smallest hole that is big enough),
 *                  memory is cut from the FRONT (low end) of that hole
 *   stack_alloc -> highest hole that is big enough,
 *                  memory is cut from the BACK (high end) of that hole
 *   kfree / stack_free -> the block goes back into the list and is
 *                  merged with the hole before and after it if they touch
 *
 * Keeping stacks at the top and small heap blocks at the bottom stops
 * the two kinds of allocation from breaking each other into small pieces.
 */
#include "memory.h"
#include "kprintf.h"
#include "io.h"

extern char __kernel_end[];          /* defined in link.ld */

/* Header at the start of every free hole */
struct hole {
    uint32_t     size;               /* size of the hole in bytes       */
    struct hole* next;               /* next hole (higher address)      */
};

/* Header in front of every kmalloc() block */
struct heap_header {
    uint32_t            size;        /* whole block size incl. header   */
    int32_t             owner;       /* pid that allocated the block    */
    uint32_t            magic;       /* HEAP_MAGIC while allocated      */
    struct heap_header* next;        /* list of all allocated blocks    */
};

#define HEAP_MAGIC   0x4B414348      /* "KACH" */
#define MIN_HOLE     32              /* don't leave holes smaller than this */

static struct hole*        hole_list;    /* free holes, sorted by address */
static struct heap_header* used_list;    /* all live heap blocks          */
static uint32_t pool_start, pool_end;
static uint32_t heap_used, stack_used;

static uint32_t round_up(uint32_t n) {
    return (n + MEM_ALIGN - 1) & ~(MEM_ALIGN - 1);
}

static bool in_pool(uint32_t addr, uint32_t size) {
    return addr >= pool_start && size <= pool_end - addr;
}

void mem_init(void) {
    pool_start = round_up((uint32_t)__kernel_end);
    pool_end   = MEM_POOL_END;

    hole_list = (struct hole*)pool_start;
    hole_list->size = pool_end - pool_start;
    hole_list->next = NULL;

    used_list  = NULL;
    heap_used  = 0;
    stack_used = 0;

    kprintf("[mem] pool %p - %p (%u KB free)\n",
            pool_start, pool_end, (pool_end - pool_start) / 1024);
}

/* Unlink 'h' from the hole list ('prev' is the hole before it or NULL) */
static void unlink_hole(struct hole* prev, struct hole* h) {
    if (prev) prev->next = h->next;
    else      hole_list  = h->next;
}

/*
 * Give a region back to the hole list, keeping the list sorted and
 * merging with neighbours. Returns ERR if the region overlaps a hole
 * (that would mean it was already free -> double free).
 */
static int release_region(uint32_t addr, uint32_t size) {
    struct hole* prev = NULL;
    struct hole* cur  = hole_list;

    while (cur && (uint32_t)cur < addr) {
        prev = cur;
        cur  = cur->next;
    }

    /* overlap checks */
    if (prev && (uint32_t)prev + prev->size > addr) return ERR;
    if (cur  && addr + size > (uint32_t)cur)        return ERR;

    struct hole* h = (struct hole*)addr;
    h->size = size;
    h->next = cur;
    if (prev) prev->next = h;
    else      hole_list  = h;

    /* merge with the hole after us */
    if (cur && addr + size == (uint32_t)cur) {
        h->size += cur->size;
        h->next  = cur->next;
    }
    /* merge with the hole before us */
    if (prev && (uint32_t)prev + prev->size == addr) {
        prev->size += h->size;
        prev->next  = h->next;
    }
    return OK;
}

/* ---------------------------------------------------------------- heap */

void* kmalloc(uint32_t size) {
    if (size == 0) return NULL;

    uint32_t need = round_up(size + sizeof(struct heap_header));
    uint32_t mask = irq_disable();

    /* Best fit: find the smallest hole that can hold 'need' bytes */
    struct hole *best = NULL, *best_prev = NULL;
    struct hole *prev = NULL, *cur;
    for (cur = hole_list; cur; prev = cur, cur = cur->next) {
        if (cur->size >= need && (!best || cur->size < best->size)) {
            best = cur;
            best_prev = prev;
            if (cur->size == need) break;      /* perfect fit, stop */
        }
    }
    if (!best) {
        irq_restore(mask);
        return NULL;                           /* out of memory */
    }

    if (best->size - need >= MIN_HOLE) {
        /* split: the rest of the hole stays free */
        struct hole* rest = (struct hole*)((uint32_t)best + need);
        rest->size = best->size - need;
        rest->next = best->next;
        if (best_prev) best_prev->next = rest;
        else           hole_list = rest;
    } else {
        /* leftover too small to be useful: give the whole hole */
        need = best->size;
        unlink_hole(best_prev, best);
    }

    struct heap_header* hdr = (struct heap_header*)best;
    hdr->size  = need;
    hdr->owner = proc_getpid();
    hdr->magic = HEAP_MAGIC;
    hdr->next  = used_list;
    used_list  = hdr;
    heap_used += need;

    irq_restore(mask);
    return (void*)(hdr + 1);                   /* memory right after header */
}


int kfree(void* ptr) {
    if (ptr == NULL) return ERR;

    struct heap_header* hdr = (struct heap_header*)ptr - 1;
    if (!in_pool((uint32_t)hdr, sizeof(*hdr))) return ERR;

    uint32_t mask = irq_disable();

    if (hdr->magic != HEAP_MAGIC) {            /* not ours / freed twice */
        irq_restore(mask);
        return ERR;
    }

    /* remove from the used list */
    struct heap_header **link = &used_list;
    while (*link && *link != hdr) link = &(*link)->next;
    if (*link == NULL) {
        irq_restore(mask);
        return ERR;
    }
    *link = hdr->next;

    hdr->magic = 0;
    heap_used -= hdr->size;
    release_region((uint32_t)hdr, hdr->size);

    irq_restore(mask);
    return OK;
}