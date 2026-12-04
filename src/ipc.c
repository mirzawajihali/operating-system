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

int msg_send(int to_pid, int value) {
    uint32_t mask = irq_disable();

    int rc = msg_post(to_pid, current_pid, value);

    /* if the receiver woke up and is more important, let it run now */
    if (rc == OK && proc_table[to_pid].state == P_READY &&
        proc_table[to_pid].prio > proc_table[current_pid].prio) {
        schedule();
    }

    irq_restore(mask);
    return rc;
}

int msg_recv(int* from_pid) {
    uint32_t mask = irq_disable();
    struct pcb* p = &proc_table[current_pid];

    /* CURRENT -> WAITING until somebody sends us something */
    while (p->mbox_count == 0) {
        if (current_pid == NULL_PID) {      /* null process may not block */
            irq_restore(mask);
            return ERR;
        }
        p->state = P_WAITING;
        schedule();
    }

    struct message m = mbox_take(p);
    irq_restore(mask);

    if (from_pid) *from_pid = m.from;
    return m.value;
}

int msg_try_recv(int* value, int* from_pid) {
    uint32_t mask = irq_disable();
    struct pcb* p = &proc_table[current_pid];

    if (p->mbox_count == 0) {
        irq_restore(mask);
        return ERR;
    }
    struct message m = mbox_take(p);
    irq_restore(mask);

    if (value)    *value = m.value;
    if (from_pid) *from_pid = m.from;
    return OK;
}
