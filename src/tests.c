struct pcb* me = &proc_table[proc_getpid()];
kprintf("1) Stack allocation: my stack is %u bytes at %p - %p\n",
        me->stack_size, (uint32_t)me->stack_base,
        (uint32_t)me->stack_base + me->stack_size);
kprintf("6) Leaving 2 blocks allocated on purpose and exiting...\n");
kmalloc(64);
kmalloc(128);
kprintf("After the process ended:\n");
show_holes("");