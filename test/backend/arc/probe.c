/* Test-only build of the normal DVM. Account for guest heap blocks, not the
 * host allocation that stores the entire VM address space. No guest data
 * or reference counts are written by the monitor. */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <string.h>

static int tracing;
static void trace_event(const char* event, int offset, int before, int after);
#define DVM_ARC_TRACE(event, offset, before, after) \
    trace_event(event, offset, before, after)

/* Only the two boundary tests intercept the expected VM errors. Let the
 * actual DVM handle every other error, including all bytecode runs. */
static jmp_buf boundary_error;
static const char* expected_error;
static void check_error(const char* format, ...)
{
    if (strstr(format, expected_error))
        longjmp(boundary_error, 1);
    fprintf(stderr, "ARC_VM_ERROR expected %s, got %s\n", expected_error, format);
    exit(1);
}

#define dvm_mem_vmalloc arc_original_allocate
#define dvm_mem_vmfree arc_original_free
#include "dvm.h"
#define dvm_die_(file, ...) \
    (expected_error ? check_error(__VA_ARGS__) : dvm_die_(file, __VA_ARGS__))
#include "../../../dvm/dvm_memory.c"
#undef dvm_die_
#undef dvm_mem_vmalloc
#undef dvm_mem_vmfree

/* Keep the last serial after free so a second free can identify its owner.
 * Guest offsets are byte addresses and need not be word-aligned. */
static struct { unsigned id; int live; } blocks[MAX_MEMORY_SIZE];
static unsigned live, allocated, released, peak, invalid;

static unsigned serial(int offset)
{
    return offset > 0 && offset < MAX_MEMORY_SIZE ? blocks[offset].id : 0;
}

static void trace_event(const char* event, int offset, int before, int after)
{
    if (tracing)
        fprintf(stderr, "ARC_TRACE id=%u offset=%d event=%s before=%d after=%d\n",
                serial(offset), offset, event, before, after);
}

static void report(void)
{
    fprintf(stderr, "ARC_HEAP {\"alloc\":%u,\"free\":%u,\"live\":%u,"
                    "\"peak\":%u,\"invalid\":%u}\n",
            allocated, released, live, peak, invalid);
}

static void reject(const char* reason, int offset)
{
    ++invalid;
    fprintf(stderr, "ARC_HEAP_ERROR %s offset=%d id=%u\n", reason, offset, serial(offset));
    report();
    exit(70);
}

int dvm_mem_vmalloc(dvm_ctx* vm, int size, int vt_num)
{
    int offset = arc_original_allocate(vm, size, vt_num);
    if (offset <= 0 || offset >= MAX_MEMORY_SIZE)
        reject("invalid allocation", offset);
    if (blocks[offset].live)
        reject("already live", offset);
    blocks[offset].id = ++allocated;
    blocks[offset].live = 1;
    trace_event("alloc", offset, 0, 0);
    ++live;
    if (peak < live)
        peak = live;
    return offset;
}

void dvm_mem_vmfree(dvm_ctx* vm, int offset)
{
    if (!offset) {
        arc_original_free(vm, offset);
        return;
    }
    if (offset < 0 || offset >= MAX_MEMORY_SIZE || !blocks[offset].live)
        reject("free of untracked block", offset);
    arc_original_free(vm, offset);
    trace_event("free", offset, 0, 0);
    blocks[offset].live = 0;
    --live;
    ++released;
}

#define main arc_original_main
#include "../../../dvm/dvmi.c"
#undef main

#include "vm_tests.h"

int main(int argc, char** argv)
{
    int code;
    if (argc > 1 && strcmp(argv[1], "--trace") == 0) {
        tracing = 1;
        --argc;
        ++argv;
    }
    if (argc == 2 && strcmp(argv[1], "--self-test") == 0)
        return vm_tests();
    code = arc_original_main(argc, argv);
    report();
    return code;
}
