/* scheduler.h - Scheduler interface: priority + round-robin + aging */
#ifndef SCHEDULER_H
#define SCHEDULER_H

#include "types.h"

#define TIMER_HZ          1000      /* timer interrupts per second (1 tick = 1 ms) */
#define DEFAULT_QUANTUM   20        /* time slice in ms                             */
#define MAX_QUANTUM       5000
#define AGING_INTERVAL    100       /* ms between two aging steps                   */
#define AGING_STEP        1         /* priority added at each aging step            */

extern int current_pid;             /* pid of the running process */

void     sched_init(void);
void     schedule(void);            /* pick the next process (interrupts must be off) */
void     sched_tick(void);          /* called from the timer interrupt */

void     sched_ready(int pid);      /* put a process in the ready queue          */
void     sched_wakeup(int pid);     /* make ready, preempt if it is more important */
void     sched_remove(int pid);     /* take a process out of the ready queue     */

void     sched_set_quantum(uint32_t ms);
uint32_t sched_get_quantum(void);
void     sched_set_aging(bool on);
bool     sched_get_aging(void);
uint32_t sched_ticks(void);         /* ms since boot */
uint32_t sched_switches(void);      /* number of context switches */
void     sched_print_queue(void);

/* ctxsw.S */
void ctxsw(uint32_t** save_sp, uint32_t* load_sp);

#endif
