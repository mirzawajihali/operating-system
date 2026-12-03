/* process.h - Process manager interface */
#ifndef PROCESS_H
#define PROCESS_H

#include "types.h"

#define NPROC        16             /* size of the process table          */
#define NAME_LEN     16             /* max process name length            */
#define NULL_PID     0              /* the null (idle) process            */
#define MIN_PRIO     1              /* lowest priority for user processes */
#define MAX_PRIO     100            /* highest priority                   */
#define MBOX_SIZE    8              /* messages a mailbox can hold        */
#define STACK_MAGIC  0xC0FFEE11     /* written at the bottom of a stack   */

/* Process states */
enum proc_state {
    P_FREE = 0,      /* table slot is unused                         */
    P_CURRENT,       /* running on the CPU right now                 */
    P_READY,         /* waiting in the ready queue for the CPU       */
    P_SUSPENDED,     /* stopped by proc_suspend(), needs proc_resume */
    P_SLEEPING,      /* waiting for a timer (proc_sleep)             */
    P_WAITING,       /* blocked in msg_recv() until a message comes  */
    P_TERMINATED     /* finished; slot can be reused                 */
};

struct message {
    int from;                       /* pid of the sender */
    int value;                      /* the data          */
};

/* Process Control Block - one entry of the process table */
struct pcb {
    int        pid;
    int        state;               /* one of enum proc_state             */
    char       name[NAME_LEN];
    int        parent;              /* pid of the creator                 */

    int        base_prio;           /* priority chosen by the user        */
    int        prio;                /* effective priority (base + aging)  */

    uint32_t*  saved_sp;            /* stack pointer saved by ctxsw       */
    void*      stack_base;          /* lowest address of the stack        */
    uint32_t   stack_size;

    void     (*entry)(int);         /* function the process runs          */
    int        arg;                 /* argument given to that function    */

    uint32_t   slice_left;          /* unused time slice if preempted early */
    uint32_t   wake_tick;           /* SLEEPING: tick at which to wake up */
    uint32_t   cpu_ticks;           /* how long it has used the CPU (ms)  */
    uint32_t   start_tick;          /* when it was created                */
    int        next;                /* next pid in the ready queue        */

    struct message mbox[MBOX_SIZE]; /* IPC mailbox (circular buffer)      */
    int        mbox_head;
    int        mbox_count;
};

extern struct pcb proc_table[NPROC];

/* Life cycle */
void proc_init(void);
int  proc_create(void (*entry)(int), int arg, const char* name,
                 int prio, uint32_t stack_size);
int  proc_kill(int pid);
void proc_exit(void);
void proc_reap(void);

/* State transitions */
int  proc_suspend(int pid);
int  proc_resume(int pid);
int  proc_sleep(uint32_t ms);
void proc_yield(void);
bool proc_wakeup_sleepers(uint32_t now);

/* Utility functions */
int         proc_getpid(void);
int         proc_getprio(int pid);
int         proc_setprio(int pid, int prio);
int         proc_getstate(int pid);
const char* proc_getname(int pid);
const char* proc_state_name(int state);
bool        proc_exists(int pid);
int         proc_count(void);
void        proc_print_table(void);

#endif