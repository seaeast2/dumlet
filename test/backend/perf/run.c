// Common monotonic clock and output format for the DVM, Native C and C++.
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#ifdef USE_DVM
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#elif defined(USE_NATIVE)
#include "dumlet_native.h"
static int value, outputs;
void dumlet_output(int32_t v) { value = v; ++outputs; }
void dumlet_trace(uint64_t f, uint64_t ms, uint32_t e, uint32_t t, uint32_t k, uint32_t pc) {}
#elif defined(USE_SYNC)
#include "native/dumlet_program.h"
#ifdef VARIABLE_INPUT
static int inputs;
static int bench_input(void *user, const dn_value *args, size_t count, dn_value *out) {
    if (count != 0) return -1;
    out->bits = *(int *)user;
    ++inputs;
    return 1;
}
#endif
#else
extern int calc(int n);
#endif

static unsigned long long now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return 1000000000ull * t.tv_sec + t.tv_nsec;
}

// ru_maxrss may include the parent's high-water mark immediately after fork.
static unsigned long peak_kib(void) {
    FILE *f = fopen("/proc/self/status", "r");
    char line[256];
    unsigned long value = 0;
    if (!f) return 0;
    while (fgets(line, sizeof(line), f))
        if (sscanf(line, "VmHWM: %lu", &value) == 1) break;
    fclose(f);
    return value;
}

int main(int argc, char **argv) {
    unsigned long long entry = now_ns(), init = 0, load = 0, output = 0, destroy = 0;
    if (argc != 4) return 2;
    int warm = atoi(argv[2]), count = atoi(argv[3]);
    const char *check = getenv("DUMLET_BENCH_EXPECT");
    int expect = check ? atoi(check) : 0;
    int instances = 0;
#ifdef USE_DVM
    dvm_ctx *vm = dvm_vm_create(0, 0);
    if (!vm) return 3;
    init_internal_ffi(vm);
    init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
    unsigned long long before = now_ns();
    init = before - entry;
    if (dvm_interpret(vm, argv[1]) || vm->tasks) return 4;
    load = now_ns() - before;
    instances = 1;
#elif defined(USE_SYNC)
    dn_instance *instance = NULL;
    dn_error error = {0};
    dn_config config = {0};
#ifdef VARIABLE_INPUT
    int n = atoi(argv[1]);
    dn_binding binding = {"bench_input", "i", bench_input};
    config.user = &n;
    config.bindings = &binding;
    config.binding_count = 1;
#endif
    if (dn_create(&config, &instance, &error) != 1) {
        fprintf(stderr, "dn_create failed: %s\n", error.message);
        return 5;
    }
    init = now_ns() - entry;
    instances = 1;
#elif !defined(USE_NATIVE)
    int n = atoi(argv[1]);
#endif
    for (int i = -warm; i < count; ++i) {
#ifdef USE_NATIVE
        unsigned long long before = now_ns();
        if (!dumlet_init()) return 5;
        init += now_ns() - before;
        ++instances;
        outputs = 0;
#ifdef VARIABLE_INPUT
        if (dumlet_tick(0, 0) != 0 || outputs) return 8;
        uint64_t token = dumlet_request(42);
        if (!token || dumlet_post_event(token, 1, atoi(argv[1])) != 1) return 8;
#endif
#endif
        unsigned long long start = now_ns();
#ifdef USE_DVM
        dvm_run(vm);
        int answer = vm->mem->registers[EAX].i32;
#elif defined(USE_NATIVE)
#ifdef VARIABLE_INPUT
        int status = dumlet_tick(1, 1);
#else
        int status = dumlet_tick(0, 0);
#endif
        int answer = value;
#elif defined(USE_SYNC)
        int32_t answer = 0;
        int status = dn_run(instance, &answer);
#else
        int answer = calc(n);
#endif
        unsigned long long elapsed = now_ns() - start;
#ifdef USE_NATIVE
        da_stats stats = dumlet_stats();
        if (status != 1 || outputs != 1 || stats.tasks || stats.frames || stats.bytes ||
            stats.waiters || stats.pending || stats.created != stats.completed) {
            fprintf(stderr, "status=%d outputs=%d tasks=%u error=%s\n",
                    status, outputs, stats.tasks, dumlet_error());
            dumlet_destroy();
            return 6;
        }
        before = now_ns();
        dumlet_destroy();
        destroy += now_ns() - before;
#elif defined(USE_SYNC)
        dn_stats stats = dn_inspect(instance);
        if (status != 1 || stats.live_blocks || stats.live_bytes || stats.allocations != stats.frees) {
            dn_last_error(instance, &error);
            fprintf(stderr, "dn_run status=%d live=%u allocations=%u frees=%u error=%s\n",
                    status, stats.live_bytes, stats.allocations, stats.frees, error.message);
            dn_destroy(instance);
            return 6;
        }
#ifdef VARIABLE_INPUT
        if (inputs != i + warm + 1) return 8;
#endif
        if (i == count - 1)
            fprintf(stderr, "DN_STATS %u %u %u %u %u %u\n", stats.blocks, stats.peak_depth,
                    stats.peak_frame_bytes, stats.peak_bytes, stats.allocations, stats.frees);
#endif
        if (check && answer != expect) {
            fprintf(stderr, "sample %d expected %d got %d\n", i, expect, answer);
            return 7;
        }
        if (i >= 0) {
            start = now_ns();
            printf("%llu %d\n", elapsed, answer);
            output += now_ns() - start;
        }
    }
#if defined(USE_DVM) || defined(USE_SYNC)
    unsigned long long destroy_start = now_ns();
#ifdef USE_DVM
    dvm_vm_destroy(vm);
#else
    dn_destroy(instance);
#endif
    destroy = now_ns() - destroy_start;
#endif
    unsigned long long flush_start = now_ns();
    fflush(stdout);
    output += now_ns() - flush_start;
    fprintf(stderr, "BENCH_NS %llu %llu %llu %llu\n", entry, init, load, output);
    fprintf(stderr, "BENCH_LIFETIME %llu %d %lu\n", destroy, instances, peak_kib());
    return 0;
}
