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
#include "process.h"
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

/* Called when a process terminates: free everything it still holds */
int mem_free_owner(int pid, uint32_t* bytes_freed) {
    int count = 0;
    uint32_t bytes = 0;
    uint32_t mask = irq_disable();

    struct heap_header **link = &used_list;
    while (*link) {
        struct heap_header* hdr = *link;
        if (hdr->owner == pid) {
            *link = hdr->next;                 /* unlink, don't advance */
            hdr->magic = 0;
            heap_used -= hdr->size;
            bytes += hdr->size;
            count++;
            release_region((uint32_t)hdr, hdr->size);
        } else {
            link = &hdr->next;
        }
    }

    irq_restore(mask);
    if (bytes_freed) *bytes_freed = bytes;
    return count;
}

/* --------------------------------------------------------------- stack */

/* Returns the LOWEST address of the stack block. The stack pointer
   should start at base + size because the x86 stack grows down. */
void* stack_alloc(uint32_t size) {
    size = round_up(size < MIN_STACK ? MIN_STACK : size);
    uint32_t mask = irq_disable();

    /* find the hole with the highest address that is big enough */
    struct hole *pick = NULL, *pick_prev = NULL;
    struct hole *prev = NULL, *cur;
    for (cur = hole_list; cur; prev = cur, cur = cur->next) {
        if (cur->size >= size) {
            pick = cur;
            pick_prev = prev;
        }
    }
    if (!pick) {
        irq_restore(mask);
        return NULL;
    }

    uint32_t base;
    if (pick->size == size) {
        unlink_hole(pick_prev, pick);          /* exact fit */
        base = (uint32_t)pick;
    } else {
        pick->size -= size;                    /* cut from the top end */
        base = (uint32_t)pick + pick->size;
    }
    stack_used += size;

    irq_restore(mask);
    return (void*)base;
}

int stack_free(void* base, uint32_t size) {
    size = round_up(size < MIN_STACK ? MIN_STACK : size);
    if (base == NULL || !in_pool((uint32_t)base, size)) return ERR;

    uint32_t mask = irq_disable();
    int rc = release_region((uint32_t)base, size);
    if (rc == OK) stack_used -= size;
    irq_restore(mask);
    return rc;
}

/* --------------------------------------------------------------- info */

void mem_get_stats(struct mem_stats* st) {
    uint32_t mask = irq_disable();

    st->total        = pool_end - pool_start;
    st->free         = 0;
    st->holes        = 0;
    st->largest_hole = 0;
    for (struct hole* h = hole_list; h; h = h->next) {
        st->free += h->size;
        st->holes++;
        if (h->size > st->largest_hole) st->largest_hole = h->size;
    }
    st->heap_used   = heap_used;
    st->stack_used  = stack_used;
    st->heap_blocks = 0;
    for (struct heap_header* b = used_list; b; b = b->next) st->heap_blocks++;

    irq_restore(mask);
}

void mem_print(void) {
    struct mem_stats st;
    mem_get_stats(&st);

    kprintf("Memory pool : %u KB  (%p - %p)\n", st.total / 1024, pool_start, pool_end);
    kprintf("Free        : %u bytes in %u hole(s), largest %u bytes\n",
            st.free, st.holes, st.largest_hole);
    kprintf("Heap used   : %u bytes in %u block(s)\n", st.heap_used, st.heap_blocks);
    kprintf("Stack used  : %u bytes\n", st.stack_used);

    uint32_t mask = irq_disable();
    int n = 0;
    kprintf("Free holes  :\n");
    for (struct hole* h = hole_list; h && n < 8; h = h->next, n++) {
        kprintf("   %p  %u bytes\n", (uint32_t)h, h->size);
    }
    n = 0;
    if (used_list) kprintf("Heap blocks :\n");
    for (struct heap_header* b = used_list; b && n < 8; b = b->next, n++) {
        kprintf("   %p  %u bytes  owner pid %d\n", (uint32_t)(b + 1), b->size, b->owner);
    }
    irq_restore(mask);
}
