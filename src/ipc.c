/* ipc.c - Mailbox message passing between processes */
#include "ipc.h"
#include "process.h"
#include "scheduler.h"
#include "io.h"

/* Take the oldest message out of process p's mailbox */
static struct message mbox_take(struct pcb* p) {
    struct message m = p->mbox[p->mbox_head];
    p->mbox_head = (p->mbox_head + 1) % MBOX_SIZE;
    p->mbox_count--;
    return m;
}

/* Put a message in the mailbox of 'to_pid' without switching process */
int msg_post(int to_pid, int from_pid, int value) {
    if (!proc_exists(to_pid)) {
        return ERR;
    }
    struct pcb* p = &proc_table[to_pid];
    if (p->mbox_count == MBOX_SIZE) {
        return ERR;                         /* mailbox full */
    }

    int slot = (p->mbox_head + p->mbox_count) % MBOX_SIZE;
    p->mbox[slot].from  = from_pid;
    p->mbox[slot].value = value;
    p->mbox_count++;

    /* receiver was blocked waiting for this: WAITING -> READY */
    if (p->state == P_WAITING) {
        sched_ready(to_pid);
    }
    return OK;
}
