/* tests.h - Demo programs that show each part of the OS working */
#ifndef TESTS_H
#define TESTS_H

/* name: mem | rr | prio | aging | ipc | states | fault | all
   Returns 0 on success, -1 if the name is unknown. */
int  run_test(const char* name);

/* Start a CPU-bound background process (for kill/suspend/resume demos) */
int  start_background(int prio);

#endif
