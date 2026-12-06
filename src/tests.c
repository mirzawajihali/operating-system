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

static void test_fault(void) {
    kprintf("\n== Exception test: a process crashes, the OS keeps running ==\n");
    int pid = proc_create(fault_proc, 0, "faulty", 20, DEFAULT_STACK);
    wait_for(&pid, 1);
}

int run_test(const char* name) {
    if      (strcmp(name, "rr") == 0)     test_rr();
    else if (strcmp(name, "prio") == 0)   test_prio();
    else if (strcmp(name, "aging") == 0)  test_aging();
    else if (strcmp(name, "fault") == 0)  test_fault();
    else return ERR;
    kprintf("== test finished ==\n");
    return OK;
}
