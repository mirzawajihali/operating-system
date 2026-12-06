# Member 1: Memory Manager (Heap)

kacchiOS · CSE 3202 Operating Systems Sessional · RUET · [Team plan](README.md)

| | |
|---|---|
| **Name / Roll** | ______________________ / __________ |
| **Part** | Memory manager, heap side: the memory pool, the free list, `kmalloc`, `kfree`, merging of free blocks |
| **My branch** | `feature/memory-heap` (created from `develop`, merged back into `develop`) |
| **Also commits to** | `chore/interfaces` (the heap half of `memory.h`) |
| **Files** | `src/memory.h` (heap API), `src/memory.c` (pool, free list, heap), `src/tests.c` (steps 2–5 of `test mem`) |
| **I use from others** | `proc_getpid()` (Member 3), `irq_disable()` / `irq_restore()` and `kprintf()` (Member 6), `__kernel_end` (starter `link.ld`) |
| **Others use from me** | Member 2 builds stack allocation on my free list and my `release_region()`. Any process can call `kmalloc` / `kfree` |
| **Demo** | `test mem` (steps 2 to 5), `mem` |

---

## 1. The job

A process needs memory while it runs. The OS must hand out blocks of any size, take them back, and stop free memory from breaking into many small useless pieces (fragmentation). My part is the **heap**: `kmalloc(size)` gives a block, `kfree(ptr)` takes it back. Member 2 uses the same free list to give each process its stack.

## 2. Starting point

The starter repo (tag `v0.0-starter`) had **no memory manager at all**. The kernel only used the 16 KB boot stack from `boot.S` and local arrays. The only thing I took from the starter is the linker symbol `__kernel_end` from `link.ld`, which marks the first free byte after the kernel image. Every line of code in this guide is new.

## 3. Design

### 3.1 The pool

All RAM from `__kernel_end` up to 8 MB is one pool. QEMU gives the machine 64 MB, but 8 MB is plenty for this OS.

```
 1 MB          __kernel_end                                          8 MB
  | kernel code+data |  heap blocks grow up -->     <-- stacks grow down |
                     ^ pool_start                                pool_end ^
                       (my part: kmalloc)                (Member 2: stack_alloc)
```

### 3.2 Free memory is a sorted list of "holes"

Each free block (hole) stores its own header inside itself, so the list needs no extra memory. The list is kept **sorted by address**, which makes it easy to see whether two holes touch and can be merged.

```
hole_list
   |
   v
 +------+------+---------------+       +------+------+--------------------+
 | size | next |  free bytes   | ----> | size | next |    free bytes      | ----> NULL
 +------+------+---------------+       +------+------+--------------------+
 low address                                                       high address
```

### 3.3 Every heap block has a 16-byte header

```
 +--------+--------+--------+--------+----------------------------+
 |  size  | owner  | magic  |  next  |  memory the caller gets    |
 +--------+--------+--------+--------+----------------------------+
 ^ header                            ^ pointer returned by kmalloc
```

| Field | Why it is there |
|---|---|
| `size` | Whole block size including the header. `kfree` only gets a pointer, so it needs this to know how much to give back |
| `owner` | pid of the process that called `kmalloc`. Member 2 uses it to free everything a dead process forgot to free |
| `magic` | `0x4B414348` ("KACH") while the block is allocated, `0` after it is freed. Catches bad pointers and double frees |
| `next` | Links all live blocks into `used_list` |

### 3.4 Choices and reasons

| Choice | Reason |
|---|---|
| **Best fit** | Take the smallest hole that is big enough. The leftover is as small as possible and big holes stay big for big requests |
| Cut from the **front** (low end) of the hole | Heap blocks stay at the bottom of memory, stacks (Member 2) at the top, so they do not cut each other's free space into pieces |
| Do not split if fewer than 32 bytes (`MIN_HOLE`) would be left | A hole that small can never be used; give the whole hole instead |
| Round every size up to 8 bytes | Keeps blocks aligned, and a hole header (8 bytes) always fits in any leftover |
| **Merge (coalesce)** on free | A freed block joins the holes right before and after it, so free memory becomes one big block again |
| Interrupts off while the lists change | The timer could switch to another process in the middle of an update and leave the list broken |

---

## 4. From start to final: how the work was done

Each step below is one commit. Step 0 is on the shared `chore/interfaces` branch, steps 1 to 5 are on `feature/memory-heap`.

### Step 0: Agree on the interface first

**Branch:** `chore/interfaces` · **Commit:** `feat(memory): heap interface in memory.h`

Before writing any code, the team met and fixed every function name and argument. I wrote the top of `memory.h`: the description, the pool size, the alignment and the heap functions.

**File:** [`src/memory.h`, lines 1–21](../../src/memory.h#L1-L21)

```c
/* memory.h - Memory manager interface
 *
 * All free memory between the end of the kernel image and MEM_POOL_END
 * is one pool, managed with a free list ("holes") kept sorted by address.
 *
 *   low address                                        high address
 *   | kernel | heap blocks grow up -->   <-- process stacks grow down |
 *
 *  - Heap  (kmalloc/kfree)          : best-fit, taken from the low end
 *  - Stack (stack_alloc/stack_free) : taken from the highest hole
 *  - Freed memory is merged with neighbouring holes (coalescing)
 *  - Every heap block remembers its owner pid, so when a process
 *    terminates all of its heap memory is given back automatically.
 */
#ifndef MEMORY_H
#define MEMORY_H

#include "types.h"

#define MEM_POOL_END    0x00800000   /* manage RAM up to 8 MB            */
#define MEM_ALIGN       8            /* every block is a multiple of 8   */
```

**File:** [`src/memory.h`, lines 35–39](../../src/memory.h#L35-L39)

```c
void  mem_init(void);

/* Heap */
void* kmalloc(uint32_t size);
int   kfree(void* ptr);
```

The other lines of `memory.h` (stack functions, `mem_free_owner`, statistics) are Member 2's commit on the same branch.

### Step 1: The pool and the free list

**Branch:** `feature/memory-heap` · **Commit:** `feat(memory): pool setup and sorted hole list`

**File:** [`src/memory.c`, lines 1–67](../../src/memory.c#L1-L67)

```c
/* memory.c - Memory manager (heap + stack allocation)
 *
 * Free memory is kept as a singly linked list of "holes", sorted by
 * address. The header of each hole is stored inside the hole itself.
 *
 *   kmalloc     -> best fit (smallest hole that is big enough),
 *                  memory is cut from the FRONT (low end) of that hole
 *   stack_alloc -> highest hole that is big enough,
 *                  memory is cut from the BACK (high end) of that hole
 *   kfree / stack_free -> the block goes back into the list and is
 *                  merged with the hole before and after it if they touch
 *
 * Keeping stacks at the top and small heap blocks at the bottom stops
 * the two kinds of allocation from breaking each other into small pieces.
 */
#include "memory.h"
#include "process.h"
#include "kprintf.h"
#include "io.h"

extern char __kernel_end[];          /* defined in link.ld */

/* Header at the start of every free hole */
struct hole {
    uint32_t     size;               /* size of the hole in bytes       */
    struct hole* next;               /* next hole (higher address)      */
};

/* Header in front of every kmalloc() block */
struct heap_header {
    uint32_t            size;        /* whole block size incl. header   */
    int32_t             owner;       /* pid that allocated the block    */
    uint32_t            magic;       /* HEAP_MAGIC while allocated      */
    struct heap_header* next;        /* list of all allocated blocks    */
};

#define HEAP_MAGIC   0x4B414348      /* "KACH" */
#define MIN_HOLE     32              /* don't leave holes smaller than this */

static struct hole*        hole_list;    /* free holes, sorted by address */
static struct heap_header* used_list;    /* all live heap blocks          */
static uint32_t pool_start, pool_end;
static uint32_t heap_used, stack_used;

static uint32_t round_up(uint32_t n) {
    return (n + MEM_ALIGN - 1) & ~(MEM_ALIGN - 1);
}

static bool in_pool(uint32_t addr, uint32_t size) {
    return addr >= pool_start && size <= pool_end - addr;
}

void mem_init(void) {
    pool_start = round_up((uint32_t)__kernel_end);
    pool_end   = MEM_POOL_END;

    hole_list = (struct hole*)pool_start;
    hole_list->size = pool_end - pool_start;
    hole_list->next = NULL;

    used_list  = NULL;
    heap_used  = 0;
    stack_used = 0;

    kprintf("[mem] pool %p - %p (%u KB free)\n",
            pool_start, pool_end, (pool_end - pool_start) / 1024);
}
```

What this does:

- `struct hole` is the header written at the start of every free block: its size and the next hole.
- `struct heap_header` is the 16-byte header in front of every allocated block (section 3.3).
- `hole_list` is the free list, `used_list` is the list of live heap blocks.
- `round_up(n)` rounds up to a multiple of 8: `(n + 7) & ~7`. Example: 116 becomes 120.
- `in_pool(addr, size)` checks that a block lies fully inside the pool. It is written as `size <= pool_end - addr` instead of `addr + size <= pool_end` because `addr + size` could overflow 32 bits.
- `mem_init()` makes the whole pool one big hole. `kernel.c` calls it once at boot, before any process exists.

### Step 2: `kmalloc` with best fit

**Commit:** `feat(memory): best-fit kmalloc with block header`

**File:** [`src/memory.c`, lines 112–158](../../src/memory.c#L112-L158)

```c
/* ---------------------------------------------------------------- heap */

void* kmalloc(uint32_t size) {
    if (size == 0) return NULL;

    uint32_t need = round_up(size + sizeof(struct heap_header));
    uint32_t mask = irq_disable();

    /* Best fit: find the smallest hole that can hold 'need' bytes */
    struct hole *best = NULL, *best_prev = NULL;
    struct hole *prev = NULL, *cur;
    for (cur = hole_list; cur; prev = cur, cur = cur->next) {
        if (cur->size >= need && (!best || cur->size < best->size)) {
            best = cur;
            best_prev = prev;
            if (cur->size == need) break;      /* perfect fit, stop */
        }
    }
    if (!best) {
        irq_restore(mask);
        return NULL;                           /* out of memory */
    }

    if (best->size - need >= MIN_HOLE) {
        /* split: the rest of the hole stays free */
        struct hole* rest = (struct hole*)((uint32_t)best + need);
        rest->size = best->size - need;
        rest->next = best->next;
        if (best_prev) best_prev->next = rest;
        else           hole_list = rest;
    } else {
        /* leftover too small to be useful: give the whole hole */
        need = best->size;
        unlink_hole(best_prev, best);
    }

    struct heap_header* hdr = (struct heap_header*)best;
    hdr->size  = need;
    hdr->owner = proc_getpid();
    hdr->magic = HEAP_MAGIC;
    hdr->next  = used_list;
    used_list  = hdr;
    heap_used += need;

    irq_restore(mask);
    return (void*)(hdr + 1);                   /* memory right after header */
}
```

How it works, line by line:

1. `need = round_up(size + 16)`: the caller's bytes plus the header, rounded to 8.
2. **Best fit loop:** walk every hole and remember the smallest one with `size >= need`. If a hole fits exactly, stop early, nothing can beat it.
3. No hole found: return `NULL` (out of memory).
4. **Split or not:** if at least 32 bytes would be left, the remaining part becomes a new hole `rest` that starts right after our block and takes the old hole's place in the list (the list stays sorted). Otherwise the whole hole is given away so no tiny hole is created.
5. Fill the header: size, owner (`proc_getpid()`), magic. Put the block at the front of `used_list`.
6. Return `hdr + 1`: the address right after the 16-byte header.

Worked example (first three calls of `test mem`, pool starts at `0x0010b000`):

| Call | `need` | Header at | Returned |
|---|---|---|---|
| `kmalloc(100)` | round_up(116) = 120 | `0x0010b000` | `0x0010b010` |
| `kmalloc(200)` | round_up(216) = 216 | `0x0010b078` | `0x0010b088` |
| `kmalloc(300)` | round_up(316) = 320 | `0x0010b150` | `0x0010b160` |

### Step 3: Giving memory back, with merging

**Commit:** `feat(memory): release_region with hole merging`

`kfree` and Member 2's `stack_free` both need to put a block back into the free list, so I wrote one shared function for it.

**File:** [`src/memory.c`, lines 69–110](../../src/memory.c#L69-L110)

```c
/* Unlink 'h' from the hole list ('prev' is the hole before it or NULL) */
static void unlink_hole(struct hole* prev, struct hole* h) {
    if (prev) prev->next = h->next;
    else      hole_list  = h->next;
}

/*
 * Give a region back to the hole list, keeping the list sorted and
 * merging with neighbours. Returns ERR if the region overlaps a hole
 * (that would mean it was already free -> double free).
 */
static int release_region(uint32_t addr, uint32_t size) {
    struct hole* prev = NULL;
    struct hole* cur  = hole_list;

    while (cur && (uint32_t)cur < addr) {
        prev = cur;
        cur  = cur->next;
    }

    /* overlap checks */
    if (prev && (uint32_t)prev + prev->size > addr) return ERR;
    if (cur  && addr + size > (uint32_t)cur)        return ERR;

    struct hole* h = (struct hole*)addr;
    h->size = size;
    h->next = cur;
    if (prev) prev->next = h;
    else      hole_list  = h;

    /* merge with the hole after us */
    if (cur && addr + size == (uint32_t)cur) {
        h->size += cur->size;
        h->next  = cur->next;
    }
    /* merge with the hole before us */
    if (prev && (uint32_t)prev + prev->size == addr) {
        prev->size += h->size;
        prev->next  = h->next;
    }
    return OK;
}
```

How it works:

1. Walk the sorted list until `prev` is the last hole **below** `addr` and `cur` is the first hole **above** it.
2. **Overlap check:** if `prev` reaches past `addr`, or the block reaches past the start of `cur`, the memory is already free. Return `ERR` instead of breaking the list.
3. Write a hole header at `addr` and link it between `prev` and `cur`.
4. **Merge with the next hole** if the block ends exactly where `cur` starts.
5. **Merge with the previous hole** if `prev` ends exactly where the block starts.

The order of 4 and 5 matters. If a freed block sits between two holes, step 4 first joins it with `cur`, then step 5 joins `prev` with the result, so all three become one hole.

```
before:  [ hole A ][ block ][ hole B ]
step 4:  [ hole A ][ block + hole B   ]
step 5:  [ hole A + block + hole B    ]   one hole
```

`unlink_hole()` removes a hole from the list. `kmalloc` uses it when a whole hole is given away.

### Step 4: `kfree` with safety checks

**Commit:** `feat(memory): kfree with magic and double-free check`

**File:** [`src/memory.c`, lines 160–188](../../src/memory.c#L160-L188)

```c
int kfree(void* ptr) {
    if (ptr == NULL) return ERR;

    struct heap_header* hdr = (struct heap_header*)ptr - 1;
    if (!in_pool((uint32_t)hdr, sizeof(*hdr))) return ERR;

    uint32_t mask = irq_disable();

    if (hdr->magic != HEAP_MAGIC) {            /* not ours / freed twice */
        irq_restore(mask);
        return ERR;
    }

    /* remove from the used list */
    struct heap_header **link = &used_list;
    while (*link && *link != hdr) link = &(*link)->next;
    if (*link == NULL) {
        irq_restore(mask);
        return ERR;
    }
    *link = hdr->next;

    hdr->magic = 0;
    heap_used -= hdr->size;
    release_region((uint32_t)hdr, hdr->size);

    irq_restore(mask);
    return OK;
}
```

How it works:

1. `hdr = ptr - 1` steps back over the 16-byte header.
2. `in_pool` is checked **before** reading the header, so a random pointer cannot make us read outside our memory.
3. If `magic` is wrong, the pointer was never from `kmalloc` or was already freed: return `ERR`.
4. Find and unlink the block from `used_list` (a pointer-to-pointer walk, so the first element needs no special case). If it is not in the list, return `ERR`. This is a second safety check after the magic.
5. Set `magic = 0` so a second `kfree` of the same pointer fails, then give the memory back with `release_region`.

### Step 5: My part of the demo

**Commit:** `test(memory): heap steps of test mem`

After `feature/shell` (Member 6) was merged, `tests.c` existed. I rebased my branch on `develop` and wrote the memory demo: `show_holes`, the demo process `mem_test_proc` with steps 2 to 5, the runner `test_mem`, and the line `mem` in `run_test`. Member 2 later added step 1 (lines 60–63), step 6 (lines 103–107) and the final hole check (lines 197–198) in their branch. The code below is the final version.

**File:** [`src/tests.c`, lines 47–108](../../src/tests.c#L47-L108)

```c
/* ======================================================= memory test */

static void show_holes(const char* when) {
    struct mem_stats st;
    mem_get_stats(&st);
    kprintf("   %-26s holes=%u  free=%u B  heap used=%u B\n",
            when, st.holes, st.free, st.heap_used);
}

static void mem_test_proc(int arg) {
    (void)arg;
    kprintf("\n== Memory manager test (pid %d) ==\n", proc_getpid());

    struct pcb* me = &proc_table[proc_getpid()];
    kprintf("1) Stack allocation: my stack is %u bytes at %p - %p\n",
            me->stack_size, (uint32_t)me->stack_base,
            (uint32_t)me->stack_base + me->stack_size);

    kprintf("2) Heap allocation (best fit)\n");
    show_holes("before:");
    char* a = kmalloc(100);
    char* b = kmalloc(200);
    char* c = kmalloc(300);
    kprintf("   a=kmalloc(100) -> %p\n", (uint32_t)a);
    kprintf("   b=kmalloc(200) -> %p\n", (uint32_t)b);
    kprintf("   c=kmalloc(300) -> %p\n", (uint32_t)c);
    strcpy(a, "hello from the heap");
    kprintf("   wrote into a: \"%s\"\n", a);
    show_holes("after 3 allocations:");

    kprintf("3) Heap deallocation + coalescing\n");
    kfree(a);
    show_holes("kfree(a):");
    kfree(c);
    show_holes("kfree(c) merges with rest:");
    kfree(b);
    show_holes("kfree(b) merges a+b+c:");

    kprintf("4) Best fit picks the smallest hole that fits\n");
    char* big1 = kmalloc(400);
    char* sep1 = kmalloc(16);
    char* small = kmalloc(120);
    char* sep2 = kmalloc(16);
    kfree(big1);                     /* hole of ~400 bytes   */
    kfree(small);                    /* hole of ~120 bytes   */
    char* d = kmalloc(100);
    kprintf("   holes of 416 B (old big1 %p) and 136 B (old small %p)\n",
            (uint32_t)big1, (uint32_t)small);
    kprintf("   kmalloc(100) -> %p  %s\n", (uint32_t)d,
            d == small ? "(reused the SMALL hole: best fit)" : "");
    kfree(d); kfree(sep1); kfree(sep2);

    kprintf("5) Error checks\n");
    kprintf("   kfree(d) again   -> %s\n", kfree(d) == ERR ? "ERR (double free caught)" : "OK");
    kprintf("   kmalloc(64 MB)   -> %s\n", kmalloc(64 * 1024 * 1024) == NULL ? "NULL (not enough memory)" : "??");

    kprintf("6) Leaving 2 blocks allocated on purpose and exiting...\n");
    kmalloc(64);
    kmalloc(128);
    /* returning from this function terminates the process; the kernel
       must free the stack and both heap blocks */
}
```

**File:** [`src/tests.c`, lines 194–199](../../src/tests.c#L194-L199)

```c
static void test_mem(void) {
    int pid = proc_create(mem_test_proc, 0, "memtest", 30, DEFAULT_STACK);
    wait_for(&pid, 1);
    kprintf("After the process ended:\n");
    show_holes("");
}
```

The demo runs as its own process (`memtest`, priority 30), so every block it allocates has a real owner pid. What each step proves:

- **Step 2:** three allocations come out one after the other from the bottom of the pool, and the memory can be written and read.
- **Step 3:** freeing `a` makes a second hole. Freeing `c` merges it with the big hole after it (still 2 holes). Freeing `b` joins `a`, `b`, `c` and the big hole into **one** hole.
- **Step 4:** best fit. After freeing `big1` (416-byte hole) and `small` (136-byte hole), `kmalloc(100)` needs 120 bytes. Both holes fit; best fit picks the **136-byte** one. The leftover would be 16 bytes (< 32), so the whole hole is used and `d` gets exactly the old `small` address.
- **Step 5:** a double free returns `ERR`, and a 64 MB request returns `NULL` because the pool is smaller.

---

## 5. My branch from start to merge

```bash
git switch develop
```
```bash
git pull origin develop
```
```bash
git switch -c feature/memory-heap
```

After each step: `git add src/memory.c` (or `src/tests.c`), then `git commit -m "<message from the step>"`, then `git push`.

Check that my file compiles on its own (the full kernel only links when every part is merged):

```bash
cd src && make memory.o
```

Before the PR, rebase on the newest `develop` (it now has `tests.c` from `feature/shell`):

```bash
git fetch origin
```
```bash
git rebase origin/develop
```
```bash
git push --force-with-lease
```

Open the PR `feature/memory-heap` → `develop`. Reviewer: Member 2 (they build on this code).

Final history of my branch:

```
chore/interfaces     feat(memory): heap interface in memory.h
feature/memory-heap  feat(memory): pool setup and sorted hole list
                     feat(memory): best-fit kmalloc with block header
                     feat(memory): release_region with hole merging
                     feat(memory): kfree with magic and double-free check
                     test(memory): heap steps of test mem
```

## 6. Testing my part

In `src/`: `make && make run`, then type `test mem` as the first command. Real output of steps 2 to 5 (QEMU):

```
2) Heap allocation (best fit)
   before:                    holes=1  free=7270400 B  heap used=0 B
   a=kmalloc(100) -> 0x0010b010
   b=kmalloc(200) -> 0x0010b088
   c=kmalloc(300) -> 0x0010b160
   wrote into a: "hello from the heap"
   after 3 allocations:       holes=1  free=7269744 B  heap used=656 B
3) Heap deallocation + coalescing
   kfree(a):                  holes=2  free=7269864 B  heap used=536 B
   kfree(c) merges with rest: holes=2  free=7270184 B  heap used=216 B
   kfree(b) merges a+b+c:     holes=1  free=7270400 B  heap used=0 B
4) Best fit picks the smallest hole that fits
   holes of 416 B (old big1 0x0010b010) and 136 B (old small 0x0010b1d0)
   kmalloc(100) -> 0x0010b1d0  (reused the SMALL hole: best fit)
5) Error checks
   kfree(d) again   -> ERR (double free caught)
   kmalloc(64 MB)   -> NULL (not enough memory)
```

Check the numbers: heap used after 3 allocations = 120 + 216 + 320 = 656 bytes. After `kfree(a)` it is 656 − 120 = 536, after `kfree(c)` 536 − 320 = 216.

The addresses change if the kernel grows (the pool starts at `__kernel_end`). Then type `mem`: the pool is back to one free hole and no heap block from the test is left.

## 7. Viva questions

**Q: Why best fit and not first fit?**\
First fit is faster but often cuts a big hole when a small one would do. Best fit keeps the leftover as small as possible, so large holes stay available. Our list is short, so scanning the whole list costs very little.

**Q: Where is the information about a free block stored?**\
Inside the free block itself: the first 8 bytes hold `size` and `next`. Free memory is not used for anything else, so this costs nothing.

**Q: How does `kfree` know the size of the block?**\
`kmalloc` returns the address right after a 16-byte header. `kfree` steps back 16 bytes and reads `size` from the header.

**Q: How do you catch a double free?**\
Two checks. The magic value is set to 0 when a block is freed, so a second `kfree` sees a wrong magic. Also the block must still be in `used_list`. Finally `release_region` refuses a region that overlaps an existing hole.

**Q: What is coalescing and why do you need it?**\
When a block is freed, it is merged with the free holes directly before and after it. Without it, memory would become many small holes, and a big request could fail even though enough memory is free in total (external fragmentation).

**Q: Why not split a hole if less than 32 bytes would remain?**\
A tiny hole can hold almost nothing (the heap header alone is 16 bytes), it only makes the list longer. We give those few extra bytes to the caller instead. This is a little internal fragmentation to avoid external fragmentation.

**Q: Why are interrupts turned off inside `kmalloc`?**\
The timer interrupt can switch to another process at any instruction. If that process also calls `kmalloc` while the list is half updated, the list breaks. `irq_disable()` saves the old interrupt flag and `irq_restore()` puts it back, so nested calls also work.

**Q: Why is the heap at the bottom and stacks at the top?**\
Heap blocks are small and short-lived, stacks are big and live as long as the process. Keeping them at opposite ends stops small heap blocks from sitting between stacks and cutting free memory into pieces.
