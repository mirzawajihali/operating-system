# Member 2: Memory Manager (Stacks and Cleanup)

kacchiOS · CSE 3202 Operating Systems Sessional · RUET · [Team plan](README.md)

| | |
|---|---|
| **Name / Roll** | ______________________ / __________ |
| **Part** | Memory manager, stack side: stack allocation and deallocation, freeing everything a dead process still holds, memory statistics |
| **My branch** | `feature/memory-stack` (created from `develop` **after** `feature/memory-heap` and `feature/process-table` were merged) |
| **Also commits to** | `chore/interfaces` (the stack and statistics half of `memory.h`) |
| **Files** | `src/memory.h`, `src/memory.c` (stack, cleanup, statistics), `src/process.c` (`proc_reap`), `src/tests.c` (steps 1 and 6 of `test mem`) |
| **I use from others** | Free list, `release_region()`, `round_up()`, `in_pool()` (Member 1), process table (Member 3), `irq_disable()` / `irq_restore()` and `kprintf()` (Member 6) |
| **Others use from me** | `proc_create` calls `stack_alloc`, `proc_kill` calls `mem_free_owner` and `stack_free` (Member 3). `schedule()` calls `proc_reap` (Member 5). The shell's `mem` command calls `mem_print` |
| **Demo** | `test mem` (steps 1 and 6), `kill <pid>` then `mem` |

---

## 1. The job

Every process needs its own stack. When a process ends, its stack and every heap block it forgot to free must go back to the free list, or the memory is lost forever (a memory leak). My part is:

- **Stack allocation and deallocation** (`stack_alloc`, `stack_free`)
- **Cleanup when a process terminates** (`mem_free_owner`, `proc_reap`)
- **Memory statistics** for the `mem` command and the demos (`mem_get_stats`, `mem_print`)

## 2. Starting point

The starter repo (tag `v0.0-starter`) had **no memory manager** and only one stack: the 16 KB boot stack in `boot.S`, used by `kmain`. There was no way to give a second process its own stack. Every line of code in this guide is new. I built on Member 1's free list, so my branch started after `feature/memory-heap` was merged.

## 3. Design

### 3.1 Stacks come from the top of memory

`kmalloc` (Member 1) takes memory from the **lowest** hole that fits best. `stack_alloc` takes memory from the **highest** hole that fits, and cuts the stack from the **top end** of that hole.

```
 pool_start                                                         pool_end
  | heap | heap | heap |        free hole          | stack C | stack B | stack A |
   ---- kmalloc grows up -->              <-- stack_alloc grows down ----
```

Why: stacks are big (8 KB or more) and live as long as their process. Heap blocks are small and short-lived. If they were mixed, small heap blocks would sit between stacks and cut the free space into pieces. Kept apart, the free space in the middle stays one large hole.

### 3.2 x86 stacks grow down

`stack_alloc` returns the **lowest** address of the block (`base`). The stack pointer of the new process starts at `base + size` and moves down. Member 3 writes `STACK_MAGIC` at `base`. If a process ever uses more stack than it was given, it overwrites the magic and Member 5's scheduler prints a warning.

```
base + size  <- first stack pointer (top)
     |
     v  stack grows down
     ...
base         <- STACK_MAGIC (0xC0FFEE11), overflow detector
```

### 3.3 Nothing leaks when a process ends

| What the process held | Who frees it | When |
|---|---|---|
| Heap blocks it forgot to `kfree` | `mem_free_owner(pid)` | Inside `proc_kill`, right away |
| Stack of a process killed by another process | `stack_free` | Inside `proc_kill`, right away |
| Stack of a process that ends itself | `proc_reap()` | At the next scheduling point, once it no longer runs on that stack |

A process cannot free the stack it is running on: the moment the stack is in the free list, the next allocation could hand it to someone else while we are still pushing onto it. So a process that exits only marks itself `TERMINATED`; `proc_reap()` frees the stack after the switch to another process.

---

## 4. From start to final: how the work was done

Step 0 is on `chore/interfaces`, steps 1 to 6 are on `feature/memory-stack`.

### Step 0: Agree on the interface

**Branch:** `chore/interfaces` · **Commit:** `feat(memory): stack, cleanup and stats interface in memory.h`

**File:** [`src/memory.h`, lines 22–33](../../src/memory.h#L22-L33)

```c
#define MIN_STACK       1024         /* smallest stack we hand out       */
#define DEFAULT_STACK   8192         /* default stack for a new process  */

struct mem_stats {
    uint32_t total;          /* size of the whole pool               */
    uint32_t free;           /* bytes in holes                       */
    uint32_t heap_used;      /* bytes given out by kmalloc           */
    uint32_t stack_used;     /* bytes given out by stack_alloc       */
    uint32_t holes;          /* number of free blocks                */
    uint32_t largest_hole;   /* biggest single free block            */
    uint32_t heap_blocks;    /* number of live kmalloc blocks        */
};
```

**File:** [`src/memory.h`, lines 41–50](../../src/memory.h#L41-L50)

```c
/* Stack */
void* stack_alloc(uint32_t size);
int   stack_free(void* base, uint32_t size);

/* Free every heap block owned by 'pid'. Returns number of blocks freed. */
int   mem_free_owner(int pid, uint32_t* bytes_freed);

/* Information */
void  mem_get_stats(struct mem_stats* st);
void  mem_print(void);
```

- `MIN_STACK` (1 KB) and `DEFAULT_STACK` (8 KB) are the smallest and the usual stack size.
- `struct mem_stats` is filled by `mem_get_stats()` and used by the `mem` command and by the demo.

### Step 1: `stack_alloc`

**Branch:** `feature/memory-stack` · **Commit:** `feat(memory): stack_alloc from the top of the pool`

**File:** [`src/memory.c`, lines 216–250](../../src/memory.c#L216-L250)

```c
/* --------------------------------------------------------------- stack */

/* Returns the LOWEST address of the stack block. The stack pointer
   should start at base + size because the x86 stack grows down. */
void* stack_alloc(uint32_t size) {
    size = round_up(size < MIN_STACK ? MIN_STACK : size);
    uint32_t mask = irq_disable();

    /* find the hole with the highest address that is big enough */
    struct hole *pick = NULL, *pick_prev = NULL;
    struct hole *prev = NULL, *cur;
    for (cur = hole_list; cur; prev = cur, cur = cur->next) {
        if (cur->size >= size) {
            pick = cur;
            pick_prev = prev;
        }
    }
    if (!pick) {
        irq_restore(mask);
        return NULL;
    }

    uint32_t base;
    if (pick->size == size) {
        unlink_hole(pick_prev, pick);          /* exact fit */
        base = (uint32_t)pick;
    } else {
        pick->size -= size;                    /* cut from the top end */
        base = (uint32_t)pick + pick->size;
    }
    stack_used += size;

    irq_restore(mask);
    return (void*)base;
}
```

How it works:

1. Round the size up to a multiple of 8, and to at least 1 KB.
2. Walk the whole sorted hole list and keep the **last** hole that is big enough. Because the list is sorted by address, the last one is the highest.
3. If the hole is exactly the right size, unlink it and use all of it.
4. Otherwise make the hole smaller (`pick->size -= size`) and use the memory **after** it: `base = pick + new size`. The hole keeps its header at the same place, so the list does not change shape. This is why stacks cost almost nothing to allocate.
5. Add to `stack_used` and return `base`.

### Step 2: `stack_free`

**Commit:** `feat(memory): stack_free`

**File:** [`src/memory.c`, lines 252–261](../../src/memory.c#L252-L261)

```c
int stack_free(void* base, uint32_t size) {
    size = round_up(size < MIN_STACK ? MIN_STACK : size);
    if (base == NULL || !in_pool((uint32_t)base, size)) return ERR;

    uint32_t mask = irq_disable();
    int rc = release_region((uint32_t)base, size);
    if (rc == OK) stack_used -= size;
    irq_restore(mask);
    return rc;
}
```

- The size is rounded exactly like in `stack_alloc`, so the same number of bytes goes back.
- `in_pool` rejects a pointer outside the pool.
- The work is done by Member 1's `release_region`, which inserts the block in order and merges it with its neighbours. A stack freed next to the big free hole simply makes that hole bigger again.
- `stack_used` only goes down if the free really succeeded (no double free).

### Step 3: Free all heap blocks of a dead process

**Commit:** `feat(memory): mem_free_owner frees a dead process's heap blocks`

**File:** [`src/memory.c`, lines 190–214](../../src/memory.c#L190-L214)

```c
/* Called when a process terminates: free everything it still holds */
int mem_free_owner(int pid, uint32_t* bytes_freed) {
    int count = 0;
    uint32_t bytes = 0;
    uint32_t mask = irq_disable();

    struct heap_header **link = &used_list;
    while (*link) {
        struct heap_header* hdr = *link;
        if (hdr->owner == pid) {
            *link = hdr->next;                 /* unlink, don't advance */
            hdr->magic = 0;
            heap_used -= hdr->size;
            bytes += hdr->size;
            count++;
            release_region((uint32_t)hdr, hdr->size);
        } else {
            link = &hdr->next;
        }
    }

    irq_restore(mask);
    if (bytes_freed) *bytes_freed = bytes;
    return count;
}
```

How it works:

- Every heap block has an `owner` field (Member 1 sets it to `proc_getpid()` in `kmalloc`).
- Walk `used_list` with a pointer to the link (`**link`). When a block belongs to `pid`, unlink it **without** moving forward (the next block is now at `*link`), clear its magic and give it back with `release_region`.
- Return how many blocks and bytes were freed. `proc_kill` prints these numbers.

### Step 4: `proc_reap`, freeing stacks after the switch

**Commit:** `feat(process): proc_reap frees stacks of terminated processes`

This function lives in `process.c` because it walks the process table, but it is part of memory cleanup, so it is my work. My branch started after `feature/process-table` was merged so the table already existed.

**File:** [`src/process.c`, lines 196–207](../../src/process.c#L196-L207)

```c
/* Free stacks of terminated processes (never the running one) */
void proc_reap(void) {
    uint32_t mask = irq_disable();
    for (int pid = 1; pid < NPROC; pid++) {
        struct pcb* p = &proc_table[pid];
        if (p->state == P_TERMINATED && p->stack_base && pid != current_pid) {
            stack_free(p->stack_base, p->stack_size);
            p->stack_base = NULL;
        }
    }
    irq_restore(mask);
}
```

- Look at every slot except pid 0. If the process is `TERMINATED`, still has a stack, and is **not** the running process, free its stack and set `stack_base = NULL`.
- `stack_base = NULL` means "this slot is clean". Member 3's `find_free_slot()` only reuses a `TERMINATED` slot after that, so a slot is never reused while its stack is still allocated.
- It is called from three places: `schedule()` at every scheduling point (Member 5, `src/scheduler.c` line 113), `proc_create()` before looking for a free slot (Member 3, `src/process.c` line 81), and `wait_for()` in the demos (Member 6, `src/tests.c` line 40).

Example of a process that exits by itself:

```
proc_exit() -> proc_kill(self) -> mem_free_owner(self)     heap freed now
                               -> state = TERMINATED
                               -> schedule() -> switch to another process
                                                ...
next schedule() -> proc_reap() -> stack_free(old stack)    stack freed now
```

### Step 5: Memory statistics and the `mem` command

**Commit:** `feat(memory): mem_get_stats and mem_print`

**File:** [`src/memory.c`, lines 263–307](../../src/memory.c#L263-L307)

```c
/* --------------------------------------------------------------- info */

void mem_get_stats(struct mem_stats* st) {
    uint32_t mask = irq_disable();

    st->total        = pool_end - pool_start;
    st->free         = 0;
    st->holes        = 0;
    st->largest_hole = 0;
    for (struct hole* h = hole_list; h; h = h->next) {
        st->free += h->size;
        st->holes++;
        if (h->size > st->largest_hole) st->largest_hole = h->size;
    }
    st->heap_used   = heap_used;
    st->stack_used  = stack_used;
    st->heap_blocks = 0;
    for (struct heap_header* b = used_list; b; b = b->next) st->heap_blocks++;

    irq_restore(mask);
}

void mem_print(void) {
    struct mem_stats st;
    mem_get_stats(&st);

    kprintf("Memory pool : %u KB  (%p - %p)\n", st.total / 1024, pool_start, pool_end);
    kprintf("Free        : %u bytes in %u hole(s), largest %u bytes\n",
            st.free, st.holes, st.largest_hole);
    kprintf("Heap used   : %u bytes in %u block(s)\n", st.heap_used, st.heap_blocks);
    kprintf("Stack used  : %u bytes\n", st.stack_used);

    uint32_t mask = irq_disable();
    int n = 0;
    kprintf("Free holes  :\n");
    for (struct hole* h = hole_list; h && n < 8; h = h->next, n++) {
        kprintf("   %p  %u bytes\n", (uint32_t)h, h->size);
    }
    n = 0;
    if (used_list) kprintf("Heap blocks :\n");
    for (struct heap_header* b = used_list; b && n < 8; b = b->next, n++) {
        kprintf("   %p  %u bytes  owner pid %d\n", (uint32_t)(b + 1), b->size, b->owner);
    }
    irq_restore(mask);
}
```

- `mem_get_stats()` walks the hole list (free bytes, number of holes, largest hole) and the used list (number of heap blocks). Interrupts are off so the numbers are consistent.
- **Number of holes** and **largest hole** are the two numbers that show fragmentation: many holes with a small largest hole means memory is broken into pieces.
- `mem_print()` is what the shell command `mem` shows: totals, then up to 8 holes and 8 heap blocks with their owner pid.

### Step 6: My part of the demo

**Commit:** `test(memory): stack and auto-cleanup steps of test mem`

Member 1 had already written the memory demo (`mem_test_proc` and `test_mem`) with the heap steps. I added three pieces to it:

**File:** [`src/tests.c`, lines 60–63](../../src/tests.c#L60-L63)

```c
    struct pcb* me = &proc_table[proc_getpid()];
    kprintf("1) Stack allocation: my stack is %u bytes at %p - %p\n",
            me->stack_size, (uint32_t)me->stack_base,
            (uint32_t)me->stack_base + me->stack_size);
```

**File:** [`src/tests.c`, lines 103–107](../../src/tests.c#L103-L107)

```c
    kprintf("6) Leaving 2 blocks allocated on purpose and exiting...\n");
    kmalloc(64);
    kmalloc(128);
    /* returning from this function terminates the process; the kernel
       must free the stack and both heap blocks */
```

**File:** [`src/tests.c`, lines 197–198](../../src/tests.c#L197-L198)

```c
    kprintf("After the process ended:\n");
    show_holes("");
```

- **Step 1** (start of `mem_test_proc`) prints the stack that `stack_alloc` gave to the `memtest` process. It sits near the top of the pool, just below 8 MB.
- **Step 6** (end of `mem_test_proc`) allocates two blocks and returns **without freeing them**. Returning from the process function ends the process (Member 3's `proc_start`), so `proc_kill` must free the stack and both blocks.
- **Final check** (in `test_mem`, after the process has ended): prints the holes again to prove that everything came back.

---

## 5. My branch from start to merge

My branch must start after `feature/memory-heap` and `feature/process-table` are in `develop`:

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c feature/memory-stack
```

After each step: `git add src/memory.c` (step 4: `src/process.c`, step 6: `src/tests.c`), `git commit -m "<message>"`, `git push`.

Compile my files on their own:

```bash
cd src && make memory.o process.o
```

Before the PR:

```bash
git fetch origin
```
```bash
git rebase origin/develop
```
```bash
git push --force-with-lease
```

Open the PR `feature/memory-stack` → `develop`. Reviewers: Member 1 (same file) and Member 3 (`proc_reap` is in `process.c`).

Final history of my branch:

```
chore/interfaces      feat(memory): stack, cleanup and stats interface in memory.h
feature/memory-stack  feat(memory): stack_alloc from the top of the pool
                      feat(memory): stack_free
                      feat(memory): mem_free_owner frees a dead process's heap blocks
                      feat(process): proc_reap frees stacks of terminated processes
                      feat(memory): mem_get_stats and mem_print
                      test(memory): stack and auto-cleanup steps of test mem
```

## 6. Testing my part

In `src/`: `make && make run`.

**`test mem`** as the first command (real QEMU output, steps 1 and 6):

```
== Memory manager test (pid 2) ==
1) Stack allocation: my stack is 8192 bytes at 0x007fa000 - 0x007fc000
...
6) Leaving 2 blocks allocated on purpose and exiting...
[kernel] pid 2 (memtest) terminated: stack 8192 B + 2 heap block(s) 224 B released
After the process ended:
                              holes=1  free=7278592 B  heap used=0 B
```

- The shell's 16 KB stack took `0x007fc000 - 0x00800000` (the very top), so the `memtest` stack is just below it.
- 224 bytes = `kmalloc(64)` (64 + 16 = 80) + `kmalloc(128)` (128 + 16 = 144).
- After the test the free memory is 7278592 B in one hole: the whole pool minus only the shell's stack.

**Kill and check** (real output of the last command):

```
kacchiOS> bg
kacchiOS> kill 2
[kernel] pid 2 (busy) terminated: stack 8192 B + 0 heap block(s) 0 B released
kill 2: ok
kacchiOS> mem
Memory pool : 7124 KB  (0x0010b000 - 0x00800000)
Free        : 7278592 bytes in 1 hole(s), largest 7278592 bytes
Heap used   : 0 bytes in 0 block(s)
Stack used  : 16384 bytes
Free holes  :
   0x0010b000  7278592 bytes
```

Only the shell's 16384-byte stack is still in use, and the freed stack has merged back into the single hole.

## 7. Viva questions

**Q: Why are stacks taken from the top of memory?**\
Stacks are large and live long, heap blocks are small and short-lived. Putting them at opposite ends keeps the free space in the middle as one big hole and reduces external fragmentation.

**Q: `stack_alloc` returns the lowest address. Where does the stack pointer start?**\
At `base + size`. The x86 stack grows down, so the first push writes just below the top.

**Q: Why can't a process free its own stack when it exits?**\
It is still running on that stack. Once the stack is in the free list, another allocation could reuse that memory while we are still using it (for example `ctxsw` pushes registers on it). So the stack is freed by `proc_reap()` after the switch to another process.

**Q: How do you know which heap blocks belong to a dead process?**\
Every heap header stores the owner pid. `mem_free_owner(pid)` walks the list of live blocks and frees the ones with that owner.

**Q: How is stack overflow detected?**\
`proc_create` writes `STACK_MAGIC` at the lowest word of the stack. If the stack grows past its limit, that word is overwritten. `schedule()` checks it every time it switches away from a process and prints a warning.

**Q: Is it possible to leak memory in kacchiOS?**\
Not across process lifetimes. A process can forget to free blocks while it runs, but when it ends, `mem_free_owner` frees all its heap blocks and its stack is freed by `proc_kill` or `proc_reap`.

**Q: Why does `stack_alloc` not need to change the list when it splits a hole?**\
It keeps the bottom part as the hole (same address, smaller size) and gives away the top part. The hole header does not move, so its links stay correct.
