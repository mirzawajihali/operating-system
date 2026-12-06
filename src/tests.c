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

static void test_fault(void) {
    kprintf("\n== Exception test: a process crashes, the OS keeps running ==\n");
    int pid = proc_create(fault_proc, 0, "faulty", 20, DEFAULT_STACK);
    wait_for(&pid, 1);
}

int run_test(const char* name) {
    if      (strcmp(name, "fault") == 0)  test_fault();
    else return ERR;
    kprintf("== test finished ==\n");
    return OK;
}
