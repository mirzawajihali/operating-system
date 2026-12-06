/* ipc.h - Inter-process communication with mailboxes
 *
 * Every process has a small mailbox (MBOX_SIZE messages, FIFO).
 *  - msg_send     never blocks; it fails if the mailbox is full.
 *  - msg_recv     blocks (state WAITING) until a message arrives.
 *  - msg_try_recv never blocks; returns ERR if the mailbox is empty.
 *
 * The kernel also uses mailboxes: when a process terminates, its parent
 * gets a message whose value is the pid of the finished child.
 */
#ifndef IPC_H
#define IPC_H

#include "types.h"

int msg_send(int to_pid, int value);
int msg_recv(int* from_pid);
int msg_try_recv(int* value, int* from_pid);

/* Kernel internal: deliver a message but never switch process.
   Interrupts must already be disabled. */
int msg_post(int to_pid, int from_pid, int value);

#endif