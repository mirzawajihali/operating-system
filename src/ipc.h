/* ipc.h - Mailbox message passing (msg_recv blocks, msg_send does not) */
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