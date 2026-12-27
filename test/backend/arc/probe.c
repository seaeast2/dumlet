/* Test-only build of the normal DVM. Account for guest heap blocks, not the
 * host allocation that stores the entire VM address space. No guest data
 * or reference counts are written by the monitor. */
#include <stdio.h>
#include <stdlib.h>
#include <setjmp.h>
#include <stdarg.h>
#include <string.h>

static int tracing;
static int counting;
static int profiling;
static struct {
    unsigned long long instructions, direct, indirect, external, branches, backedges;
    unsigned long long incref, decref, pin, unpin;
} counts;
static void trace_event(const char* event, int offset, int before, int after);
#define DVM_ARC_TRACE(event, offset, before, after) \
    trace_event(event, offset, before, after)

/* Intercept only deliberate boundary failures. Ordinary bytecode always
 * uses the actual DVM error handler. */
static jmp_buf boundary_error;
static const char* expected_error;
static char error_message[512];
static void check_error(const char* format, ...)
{
    va_list ap;
    va_start(ap, format);
    vsnprintf(error_message, sizeof error_message, format, ap);
    va_end(ap);
    if (strstr(error_message, expected_error))
        longjmp(boundary_error, 1);
    fprintf(stderr, "ARC_VM_ERROR expected %s, got %s\n", expected_error, error_message);
    exit(1);
}

#define dvm_mem_vmalloc arc_original_allocate
#define dvm_mem_vmfree arc_original_free
#include "dvm.h"
#define dvm_die_(file, ...) \
    (expected_error ? check_error(__VA_ARGS__) : dvm_die_(file, __VA_ARGS__))
static void text_report(dvm_string_stats s)
{
    fprintf(stderr, "STRING_HEAP {\"alloc\":%llu,\"free\":%llu,\"liveBytes\":%llu,"
                    "\"peakBytes\":%llu,\"copiedBytes\":%llu,\"invalid\":%llu}\n",
            s.alloc, s.released, s.live, s.peak, s.copied, s.invalid);
}
#define DVM_TEXT_REPORT(stats) text_report(stats)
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
    /* Count actual mutations, including releases from reference arrays. */
    if (counting) {
        if (!strcmp(event, "incref")) ++counts.incref;
        else if (!strcmp(event, "decref")) ++counts.decref;
        else if (!strcmp(event, "pin")) ++counts.pin;
        else if (!strcmp(event, "unpin")) ++counts.unpin;
    }
    if (tracing)
        fprintf(stderr, "ARC_TRACE id=%u offset=%d event=%s before=%d after=%d\n",
                serial(offset), offset, event, before, after);
}

/* Optional, per-PC counters keep profiling storage linear in the static
 * program size. The offline report resolves names and aggregates pairs. */
typedef struct {
    int opcode;
    unsigned long long hits, sequential;
} pc_count;
static pc_count *profile;
static int profile_size;
static unsigned long long reg_moves, constant_moves, loads, stores, memory_copies;

static void record_step(const dvm_ctx *vm, int opcode, int pc, int next)
{
    static int previous = -1, expected = -1;
    if (!profile) {
        profile_size = vm->prog->num_instr;
        profile = (pc_count *)calloc(profile_size, sizeof(*profile));
        if (!profile) {
            fprintf(stderr, "cannot allocate instruction profile\n");
            exit(1);
        }
    }
    if (previous >= 0 && previous + 1 == pc && expected == pc)
        ++profile[previous].sequential;
    previous = pc;
    expected = next;
    profile[pc].opcode = opcode;
    ++profile[pc].hits;
    switch (opcode) {
    case 0x2: case 0x24: {
        /* Immediates and registers share an opcode. Check the parsed
         * source operand rather than counting every movi as a copy. */
        uintptr_t source = (uintptr_t)vm->prog->operands[pc][0].base;
        if (source - (uintptr_t)vm->mem->registers < sizeof(dvm_reg_u) * NReg)
            ++reg_moves;
        else
            ++constant_moves;
        break;
    }
    case 0x102: case 0x124: ++stores; break;
    case 0x202: case 0x224: ++loads; break;
    case 0x402: case 0x424: ++memory_copies; break;
    }
}

/* DVM branches write the destination minus one to EIP. The hook supplies
 * the actual next instruction, so untaken conditional edges never count
 * as backedges. Calls and returns are not loop branches. */
static void count_instruction(int opcode, int pc, int next)
{
    int op = opcode & 0xff;
    if (!counting)
        return;
    ++counts.instructions;
    if (opcode == 0x17) ++counts.direct;
    else if (opcode == 0x217) ++counts.indirect;
    else if (opcode == 0x417) ++counts.external;
    else if (op == 0x16 || (op >= 0x19 && op <= 0x1e) || op == 0x22 ||
             op == 0x23 || (op >= 0x2b && op <= 0x2e)) {
        ++counts.branches;
        if (next <= pc)
            ++counts.backedges;
    }
}

/* The LightJIT audit counts allocation events only. Per-instruction
 * tracing would deliberately disable the native execution path. */
#ifndef LJ_ARC_PROBE
#define DVM_TEST_STEP(op, pc, next) do { \
    count_instruction(op, pc, next); \
    if (profiling) record_step(vm, op, pc, next); \
} while (0)
#endif
#include "../../../dvm/dvm.c"
#undef DVM_TEST_STEP

static void report(void)
{
    if (profiling) {
        int comma = 0;
        fprintf(stderr, "DVM_PROFILE {\"pc\":[");
        for (int i = 0; i < profile_size; ++i) {
            if (!profile[i].hits) continue;
            fprintf(stderr, "%s[%d,%d,%llu,%llu]", comma ? "," : "", i,
                    profile[i].opcode, profile[i].hits, profile[i].sequential);
            comma = 1;
        }
        fprintf(stderr, "],\"moves\":{\"register\":%llu,\"constant\":%llu,"
                        "\"load\":%llu,\"store\":%llu,\"memoryCopy\":%llu}}\n",
                reg_moves, constant_moves, loads, stores, memory_copies);
        free(profile);
        profile = NULL;
        profile_size = 0;
    }
    if (counting)
        fprintf(stderr, "DVM_COUNTS {\"instructions\":%llu,\"calls\":%llu,"
                        "\"directCalls\":%llu,\"indirectCalls\":%llu,\"externalCalls\":%llu,"
                        "\"branches\":%llu,\"backedges\":%llu,\"incref\":%llu,"
                        "\"decref\":%llu,\"pin\":%llu,\"unpin\":%llu}\n",
                counts.instructions, counts.direct + counts.indirect + counts.external,
                counts.direct, counts.indirect, counts.external, counts.branches,
                counts.backedges, counts.incref, counts.decref, counts.pin, counts.unpin);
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
    while (argc > 1 && (!strcmp(argv[1], "--trace") || !strcmp(argv[1], "--counts") ||
                        !strcmp(argv[1], "--profile"))) {
        if (!strcmp(argv[1], "--trace"))
            tracing = 1;
        else {
            counting = 1;
            if (!strcmp(argv[1], "--profile")) profiling = 1;
        }
        --argc;
        ++argv;
    }
    if (argc == 2 && strcmp(argv[1], "--self-test") == 0)
        return vm_tests();
    if (argc >= 4 && !strcmp(argv[1], "--expect-error") && *argv[2]) {
        expected_error = argv[2];
        argc -= 2;
        argv += 2;
        if (setjmp(boundary_error)) {
            fprintf(stderr, "DVM_EXPECTED_ERROR %s\n", error_message);
            report();
            return 71;
        }
    }
    code = arc_original_main(argc, argv);
    report();
    if (expected_error) {
        fprintf(stderr, "ARC_VM_ERROR missing %s\n", expected_error);
        return 1;
    }
    return code;
}

/* ALLOC_NewBlock raises a Debug CRT assertion before returning NULL on
 * exhaustion. Only in the intentional exhaustion fixture let that exact
 * failed request reach falloc's regular "VM heap exhausted" diagnostic.
 * Preserve every ASSERT_TRUE check and the normal fault handler otherwise.
 * This translation unit is linked only into probe.exe. */
#include "Fault.h"
#undef ASSERT
#define ASSERT() do { \
    if (!expected_error || strcmp(expected_error, "VM heap exhausted") || \
        pBlock || self->poolIndex != self->maxBlocks) \
        FaultHandler(__FILE__, (unsigned short)__LINE__); \
} while (0)
#include "../../../dvm/allocator/fb_allocator.c"
