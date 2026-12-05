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