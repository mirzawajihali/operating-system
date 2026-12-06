static void spinner_proc(int arg)  { (void)arg; for (;;) cpu_work(10); }

int start_background(int prio) {
    return proc_create(spinner_proc, 0, "busy", prio, DEFAULT_STACK);
}