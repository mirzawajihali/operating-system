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

/* Free stacks of terminated processes (never the running one) */
void proc_reap(void) {
    uint32_t mask = irq_disable();
    for (int pid = 1; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_TERMINATED && p->stack_base && pid != current_pid) {
            stack_free(p->stack_base, p->stack_size);
            p->stack_base = NULL;
        }
    }
    irq_restore(mask);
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

