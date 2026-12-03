/* process.c - Process manager
 *
 * Owns the process table and every function that creates, stops or
 * removes a process. The rule used everywhere (same idea as in class):
 * to move the CURRENT process into another state, set its new state
 * first and then call schedule(). schedule() only puts the old process
 * back in the ready queue if its state is still P_CURRENT.
 */
#include "process.h"
#include "scheduler.h"
#include "memory.h"

#include "kprintf.h"
#include "string.h"
#include "io.h"

struct pcb proc_table[NPROC];

static bool pid_in_range(int pid) {
    return pid >= 0 && pid < NPROC;
}



