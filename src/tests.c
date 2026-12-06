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

/* =================================================== round-robin test */

static void rr_worker(int letter) {
    for (int step = 1; step <= 4; step++) {
        cpu_work(30);
        kprintf("   [%c] step %d/4   t=%u ms\n", letter, step, sched_ticks());
    }
}

/* =================================================== priority test */

static void prio_worker(int letter) {
    kprintf("   [%c] started (priority %d)\n", letter, proc_getprio(proc_getpid()));
    for (int step = 1; step <= 3; step++) {
        cpu_work(20);
        kprintf("   [%c] step %d/3\n", letter, step);
    }
}

/* ====================================================== aging test */

static void hog_proc(int arg) {
    (void)arg;
    for (int i = 1; i <= 6; i++) {
        cpu_work(500);
        kprintf("   [HOG] worked %d ms\n", i * 500);
    }
}

static void low_proc(int arg) {
    (void)arg;
    for (int i = 1; i <= 4; i++) {
        cpu_work(10);
        kprintf("   [low] got the CPU! step %d/4  t=%u ms\n", i, sched_ticks());
    }
}

/* ======================================================== IPC test */

static void consumer_proc(int arg) {
    (void)arg;
    for (int i = 0; i < 4; i++) {
        int from;
        int value = msg_recv(&from);          /* blocks: state WAITING */
        kprintf("   [consumer] got %d from pid %d, replying %d\n", value, from, value * value);
        msg_send(from, value * value);
    }
}

static void producer_proc(int consumer) {
    for (int value = 2; value <= 5; value++) {
        kprintf("   [producer] sending %d\n", value);
        if (msg_send(consumer, value) == ERR) {
            kprintf("   [producer] send failed\n");
            return;
        }
        int reply = msg_recv(NULL);
        kprintf("   [producer] reply = %d\n", reply);
        proc_sleep(50);
    }
}

/* ==================================================== states test */

static void sleeper_proc(int arg) { (void)arg; for (;;) proc_sleep(1000); }
static void receiver_proc(int arg) { (void)arg; for (;;) msg_recv(NULL); }
static void spinner_proc(int arg)  { (void)arg; for (;;) cpu_work(10); }
static void short_proc(int arg)    { (void)arg; }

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

static void test_rr(void) {
    kprintf("\n== Round-robin test: A, B, C have the SAME priority (20) ==\n");
    kprintf("   Each needs 4 x 30 ms of CPU; quantum is %u ms.\n", sched_get_quantum());
    int pids[3];
    pids[0] = proc_create(rr_worker, 'A', "worker-A", 20, DEFAULT_STACK);
    pids[1] = proc_create(rr_worker, 'B', "worker-B", 20, DEFAULT_STACK);
    pids[2] = proc_create(rr_worker, 'C', "worker-C", 20, DEFAULT_STACK);
    wait_for(pids, 3);
}

static void test_prio(void) {
    kprintf("\n== Priority test: L=10, M=20, H=30 (created in that order) ==\n");
    int pids[3];
    pids[0] = proc_create(prio_worker, 'L', "low", 10, DEFAULT_STACK);
    pids[1] = proc_create(prio_worker, 'M', "medium", 20, DEFAULT_STACK);
    pids[2] = proc_create(prio_worker, 'H', "high", 30, DEFAULT_STACK);
    wait_for(pids, 3);
}

static void test_aging(void) {
    kprintf("\n== Aging test: HOG (prio 25) needs 3000 ms, low (prio 15) waits ==\n");
    kprintf("   Aging is %s (+%d priority every %d ms of waiting)\n",
            sched_get_aging() ? "ON" : "OFF", AGING_STEP, AGING_INTERVAL);
    int pids[2];
    pids[0] = proc_create(hog_proc, 0, "hog", 25, DEFAULT_STACK);
    pids[1] = proc_create(low_proc, 0, "low", 15, DEFAULT_STACK);
    wait_for(pids, 2);
}

static void test_ipc(void) {
    kprintf("\n== IPC test: producer sends numbers, consumer replies with square ==\n");
    int pids[2];
    pids[0] = proc_create(consumer_proc, 0, "consumer", 20, DEFAULT_STACK);
    pids[1] = proc_create(producer_proc, pids[0], "producer", 20, DEFAULT_STACK);
    wait_for(pids, 2);
}

static void test_states(void) {
    kprintf("\n== Process states test ==\n");
    int pids[5];
    pids[0] = proc_create(sleeper_proc,  0, "sleeper",  20, DEFAULT_STACK);
    pids[1] = proc_create(receiver_proc, 0, "receiver", 20, DEFAULT_STACK);
    pids[2] = proc_create(spinner_proc,  0, "spinner",  5,  DEFAULT_STACK);
    pids[3] = proc_create(spinner_proc,  0, "victim",   5,  DEFAULT_STACK);
    pids[4] = proc_create(short_proc,    0, "short",    20, DEFAULT_STACK);
    proc_suspend(pids[3]);
    proc_sleep(100);                /* let them all run once */

    proc_print_table();

    kprintf("\nKilling the test processes...\n");
    for (int i = 0; i < 4; i++) proc_kill(pids[i]);
    proc_print_table();
}

static void test_fault(void) {
    kprintf("\n== Exception test: a process crashes, the OS keeps running ==\n");
    int pid = proc_create(fault_proc, 0, "faulty", 20, DEFAULT_STACK);
    wait_for(&pid, 1);
}

int run_test(const char* name) {
    if      (strcmp(name, "mem") == 0)    test_mem();
    else if (strcmp(name, "rr") == 0)     test_rr();
    else if (strcmp(name, "prio") == 0)   test_prio();
    else if (strcmp(name, "aging") == 0)  test_aging();
    else if (strcmp(name, "ipc") == 0)    test_ipc();
    else if (strcmp(name, "states") == 0) test_states();
    else if (strcmp(name, "fault") == 0)  test_fault();
    else if (strcmp(name, "all") == 0) {
        test_mem(); test_states(); test_rr(); test_prio(); test_ipc(); test_aging();
    }
    else return ERR;
    kprintf("== test finished ==\n");
    return OK;
}
