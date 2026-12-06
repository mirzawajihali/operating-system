/* tests.c - Demo programs for the memory manager, process manager,
 *           scheduler and IPC. Started from the shell with "test <name>".
 *
 * The shell runs at priority 50, so the demo processes only start when
 * the shell goes to sleep inside wait_for().
 */
#include "tests.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "ipc.h"
#include "kprintf.h"
#include "string.h"

/* Use the CPU for 'ms' milliseconds of this process's own CPU time.
   Unlike proc_sleep, this keeps the CPU busy, so only the timer
   (preemption) can take the CPU away. */
static void cpu_work(uint32_t ms) {
    volatile uint32_t* used = &proc_table[proc_getpid()].cpu_ticks;
    uint32_t start = *used;
    while (*used - start < ms) {
        /* busy */
    }
}

/* The shell waits until all given processes are finished.
   Every child sends its parent a message when it terminates, so the
   shell simply blocks in msg_recv() (state WAITING) between checks and
   does not disturb the scheduling of the demo processes. */
static void wait_for(int* pids, int n) {
    while (msg_try_recv(NULL, NULL) == OK) {
        /* throw away old messages */
    }
    for (;;) {
        bool alive = FALSE;
        for (int i = 0; i < n; i++) {
            if (pids[i] >= 0 && proc_exists(pids[i])) alive = TRUE;
        }
        if (!alive) {
            proc_reap();                /* give back their stacks now */
            return;
        }
        msg_recv(NULL);
    }
}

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

/* ========================================== background process */

static void spinner_proc(int arg)  { (void)arg; for (;;) cpu_work(10); }

/* Executes an invalid instruction: the CPU raises exception 6 and the
   kernel kills only this process */
static void fault_proc(int arg) {
    (void)arg;
    kprintf("   [faulty] about to execute an invalid instruction...\n");
    __asm__ volatile ("ud2");
    kprintf("   [faulty] this line is never printed\n");
}

int start_background(int prio) {
    return proc_create(spinner_proc, 0, "busy", prio, DEFAULT_STACK);
}

/* ============================================================ runner */

static void test_mem(void) {
    int pid = proc_create(mem_test_proc, 0, "memtest", 30, DEFAULT_STACK);
    wait_for(&pid, 1);
    kprintf("After the process ended:\n");
    show_holes("");
}

static void test_fault(void) {
    kprintf("\n== Exception test: a process crashes, the OS keeps running ==\n");
    int pid = proc_create(fault_proc, 0, "faulty", 20, DEFAULT_STACK);
    wait_for(&pid, 1);
}

int run_test(const char* name) {
    if      (strcmp(name, "mem") == 0)    test_mem();
    else if (strcmp(name, "fault") == 0)  test_fault();
    else return ERR;
    kprintf("== test finished ==\n");
    return OK;
}
