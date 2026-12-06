/* shell.c - A small command shell to drive and demonstrate the OS */
#include "shell.h"
#include "process.h"
#include "scheduler.h"
#include "memory.h"
#include "ipc.h"
#include "tests.h"
#include "serial.h"
#include "kprintf.h"
#include "string.h"

#define LINE_MAX  128
#define MAX_ARGS  4

/* Read one line. While no key is pressed the shell SLEEPS, so other
   processes can use the CPU (instead of busy-waiting in serial_getc). */
static void read_line(char* line) {
    int pos = 0;
    for (;;) {
        if (!serial_can_read()) {
            proc_sleep(10);
            continue;
        }
        char c = serial_getc();
        if (c == '\r' || c == '\n') {
            line[pos] = '\0';
            kprintf("\n");
            return;
        } else if ((c == '\b' || c == 0x7F) && pos > 0) {
            pos--;
            kprintf("\b \b");
        } else if (c >= 32 && c < 127 && pos < LINE_MAX - 1) {
            line[pos++] = c;
            kprintf("%c", c);
        }
    }
}

/* Split the line into words. Returns the number of words. */
static int split(char* line, char* argv[]) {
    int argc = 0;
    while (*line && argc < MAX_ARGS) {
        while (*line == ' ') *line++ = '\0';
        if (*line == '\0') break;
        argv[argc++] = line;
        while (*line && *line != ' ') line++;
    }
    while (*line == ' ') *line++ = '\0';
    return argc;
}

static void help(void) {
    kprintf("Commands:\n");
    kprintf("  help                 show this list\n");
    kprintf("  ps                   show the process table\n");
    kprintf("  sched                show ready queue and scheduler settings\n");
    kprintf("  mem                  show memory usage and free holes\n");
    kprintf("  quantum [ms]         show or set the time quantum\n");
    kprintf("  aging on|off         turn aging on or off\n");
    kprintf("  bg [prio]            start a CPU-bound background process\n");
    kprintf("  prio <pid> <prio>    change the priority of a process\n");
    kprintf("  suspend <pid>        suspend a process\n");
    kprintf("  resume <pid>         resume a suspended process\n");
    kprintf("  kill <pid>           terminate a process\n");
    kprintf("  send <pid> <number>  send a message to a process\n");
    kprintf("  test <name>          run a demo: mem rr prio aging ipc states fault all\n");
}

/* Parse a pid argument and print an error if it is wrong */
static int get_pid(int argc, char* argv[]) {
    if (argc < 2) {
        kprintf("usage: %s <pid>\n", argv[0]);
        return ERR;
    }
    int pid = atoi(argv[1]);
    if (!proc_exists(pid)) {
        kprintf("no such process: %s\n", argv[1]);
        return ERR;
    }
    return pid;
}

static void report(int rc, const char* what, int pid) {
    if (rc == ERR) kprintf("%s %d failed\n", what, pid);
    else           kprintf("%s %d: ok\n", what, pid);
}

static void run_command(int argc, char* argv[]) {
    const char* cmd = argv[0];
    int pid;

    if (strcmp(cmd, "help") == 0) {
        help();
    } else if (strcmp(cmd, "ps") == 0) {
        proc_print_table();
    } else if (strcmp(cmd, "sched") == 0) {
        sched_print_queue();
    } else if (strcmp(cmd, "mem") == 0) {
        mem_print();
    } else if (strcmp(cmd, "quantum") == 0) {
        if (argc > 1) {
            int ms = atoi(argv[1]);
            if (ms <= 0 || ms > MAX_QUANTUM) {
                kprintf("quantum must be 1..%d ms\n", MAX_QUANTUM);
                return;
            }
            sched_set_quantum(ms);
        }
        kprintf("time quantum = %u ms\n", sched_get_quantum());
    } else if (strcmp(cmd, "aging") == 0) {
        if (argc > 1 && strcmp(argv[1], "on") == 0)  sched_set_aging(TRUE);
        if (argc > 1 && strcmp(argv[1], "off") == 0) sched_set_aging(FALSE);
        kprintf("aging is %s\n", sched_get_aging() ? "ON" : "OFF");
    } else if (strcmp(cmd, "bg") == 0) {
        int prio = (argc > 1) ? atoi(argv[1]) : 5;
        pid = start_background(prio);
        if (pid == ERR) kprintf("could not create process (prio must be %d..%d)\n", MIN_PRIO, MAX_PRIO);
        else            kprintf("started 'busy' as pid %d with priority %d\n", pid, prio);
    } else if (strcmp(cmd, "prio") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        int prio = (argc > 2) ? atoi(argv[2]) : -1;
        int old = proc_setprio(pid, prio);
        if (old == ERR) kprintf("priority must be %d..%d\n", MIN_PRIO, MAX_PRIO);
        else            kprintf("pid %d priority %d -> %d\n", pid, old, prio);
    } else if (strcmp(cmd, "suspend") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        if (pid == proc_getpid()) { kprintf("the shell can't suspend itself\n"); return; }
        report(proc_suspend(pid), "suspend", pid);
    } else if (strcmp(cmd, "resume") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        report(proc_resume(pid), "resume", pid);
    } else if (strcmp(cmd, "kill") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        if (pid == proc_getpid()) { kprintf("the shell can't kill itself\n"); return; }
        if (pid == NULL_PID)      { kprintf("the null process can't be killed\n"); return; }
        report(proc_kill(pid), "kill", pid);
    } else if (strcmp(cmd, "send") == 0) {
        if ((pid = get_pid(argc, argv)) == ERR) return;
        int value = (argc > 2) ? atoi(argv[2]) : 0;
        report(msg_send(pid, value), "send to", pid);
    } else if (strcmp(cmd, "test") == 0) {
        if (argc < 2 || run_test(argv[1]) == ERR) {
            kprintf("usage: test mem|rr|prio|aging|ipc|states|fault|all\n");
        }
    } else {
        kprintf("unknown command '%s' (type 'help')\n", cmd);
    }
}

void shell_main(int arg) {
    (void)arg;
    char line[LINE_MAX];
    char* argv[MAX_ARGS];

    kprintf("Shell started as pid %d. Type 'help' for commands.\n\n", proc_getpid());
    for (;;) {
        kprintf("kacchiOS> ");
        read_line(line);
        int argc = split(line, argv);
        if (argc > 0) {
            run_command(argc, argv);
        }
    }
}
