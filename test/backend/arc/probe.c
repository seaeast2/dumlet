/* Test-only build of the normal DVM. Account for guest heap blocks, not the
 * host allocation that stores the entire VM address space. No guest data
 * or reference counts are written by the monitor. */
#include <stdio.h>
#include <stdlib.h>

#define dvm_mem_vmalloc arc_original_allocate
#define dvm_mem_vmfree arc_original_free
#include "../../../dvm/dvm_memory.c"
#undef dvm_mem_vmalloc
#undef dvm_mem_vmfree

/* Offsets may be reused. Only a simultaneously live duplicate is invalid. */
static int offsets[MAX_32_BLOCKS + MAX_128_BLOCKS];
static unsigned live, allocated, released, peak, invalid;

static void report(void)
{
    fprintf(stderr, "ARC_HEAP {\"alloc\":%u,\"free\":%u,\"live\":%u,"
                    "\"peak\":%u,\"invalid\":%u}\n",
            allocated, released, live, peak, invalid);
}

static void reject(const char* reason, int offset)
{
    ++invalid;
    fprintf(stderr, "ARC_HEAP_ERROR %s offset=%d\n", reason, offset);
    report();
    exit(70);
}

int dvm_mem_vmalloc(dvm_ctx* vm, int size, int vt_num)
{
    int offset = arc_original_allocate(vm, size, vt_num);
    unsigned i;
    if (offset <= 0 || live == sizeof offsets / sizeof *offsets)
        reject("invalid allocation", offset);
    for (i = 0; i < live; ++i)
        if (offsets[i] == offset)
            reject("already live", offset);
    offsets[live++] = offset;
    ++allocated;
    if (peak < live)
        peak = live;
    return offset;
}

void dvm_mem_vmfree(dvm_ctx* vm, int offset)
{
    unsigned i;
    for (i = 0; i < live; ++i) {
        if (offsets[i] == offset) {
            arc_original_free(vm, offset);
            offsets[i] = offsets[--live];
            ++released;
            return;
        }
    }
    reject("free of untracked block", offset);
}

#define main arc_original_main
#include "../../../dvm/dvmi.c"
#undef main

int main(int argc, char** argv)
{
    int code = arc_original_main(argc, argv);
    report();
    return code;
}
