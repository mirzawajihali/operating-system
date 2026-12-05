/* ======================================================= memory test */

static void show_holes(const char* when) {
    struct mem_stats st;
    mem_get_stats(&st);
    kprintf("   %-26s holes=%u  free=%u B  heap used=%u B\n",
            when, st.holes, st.free, st.heap_used);
}

static void mem_test_proc(int arg) {
    (void)arg;
    kprintf("\n== Memory manager test (pid %d) ==\n", proc_getpid());

    struct pcb* me = &proc_table[proc_getpid()];
    kprintf("1) Stack allocation: my stack is %u bytes at %p - %p\n",
            me->stack_size, (uint32_t)me->stack_base,
            (uint32_t)me->stack_base + me->stack_size);

    kprintf("2) Heap allocation (best fit)\n");
    show_holes("before:");
    char* a = kmalloc(100);
    char* b = kmalloc(200);
    char* c = kmalloc(300);
    kprintf("   a=kmalloc(100) -> %p\n", (uint32_t)a);
    kprintf("   b=kmalloc(200) -> %p\n", (uint32_t)b);
    kprintf("   c=kmalloc(300) -> %p\n", (uint32_t)c);
    strcpy(a, "hello from the heap");
    kprintf("   wrote into a: \"%s\"\n", a);
    show_holes("after 3 allocations:");

    kprintf("3) Heap deallocation + coalescing\n");
    kfree(a);
    show_holes("kfree(a):");
    kfree(c);
    show_holes("kfree(c) merges with rest:");
    kfree(b);
    show_holes("kfree(b) merges a+b+c:");

    kprintf("4) Best fit picks the smallest hole that fits\n");
    char* big1 = kmalloc(400);
    char* sep1 = kmalloc(16);
    char* small = kmalloc(120);
    char* sep2 = kmalloc(16);
    kfree(big1);                     /* hole of ~400 bytes   */
    kfree(small);                    /* hole of ~120 bytes   */
    char* d = kmalloc(100);
    kprintf("   holes of 416 B (old big1 %p) and 136 B (old small %p)\n",
            (uint32_t)big1, (uint32_t)small);
    kprintf("   kmalloc(100) -> %p  %s\n", (uint32_t)d,
            d == small ? "(reused the SMALL hole: best fit)" : "");
    kfree(d); kfree(sep1); kfree(sep2);

    kprintf("5) Error checks\n");
    kprintf("   kfree(d) again   -> %s\n", kfree(d) == ERR ? "ERR (double free caught)" : "OK");
    kprintf("   kmalloc(64 MB)   -> %s\n", kmalloc(64 * 1024 * 1024) == NULL ? "NULL (not enough memory)" : "??");

    kprintf("6) Leaving 2 blocks allocated on purpose and exiting...\n");
    kmalloc(64);
    kmalloc(128);
    /* returning from this function terminates the process; the kernel
       must free the stack and both heap blocks */
}


static void test_mem(void) {
    int pid = proc_create(mem_test_proc, 0, "memtest", 30, DEFAULT_STACK);
    wait_for(&pid, 1);
    kprintf("After the process ended:\n");
    show_holes("");
}