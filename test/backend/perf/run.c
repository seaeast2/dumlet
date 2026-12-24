// Common monotonic clock and output format for the DVM, native C and C++.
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
#else
extern int calc(int n);
#endif

static unsigned long long now_ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return 1000000000ull * t.tv_sec + t.tv_nsec;
}

int main(int argc, char **argv) {
    unsigned long long entry = now_ns(), init = 0, load = 0, output = 0;
    if (argc != 4) return 2;
    int warm = atoi(argv[2]), count = atoi(argv[3]);
    const char *check = getenv("DUMLET_BENCH_EXPECT");
    int expect = check ? atoi(check) : 0;
#ifdef USE_DVM
    dvm_ctx *vm = dvm_vm_create(0, 0);
    if (!vm) return 3;
    init_internal_ffi(vm);
    init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
    unsigned long long before = now_ns();
    init = before - entry;
    if (dvm_interpret(vm, argv[1]) || vm->tasks) return 4;
    load = now_ns() - before;
#elif !defined(USE_NATIVE)
    int n = atoi(argv[1]);
#endif
    for (int i = -warm; i < count; ++i) {
#ifdef USE_NATIVE
        unsigned long long before = now_ns();
        if (!dumlet_init()) return 5;
        init += now_ns() - before;
        outputs = 0;
#endif
        unsigned long long start = now_ns();
#ifdef USE_DVM
        dvm_run(vm);
        int answer = vm->mem->registers[EAX].i32;
#elif defined(USE_NATIVE)
        int status = dumlet_tick(0, 0);
        int answer = value;
#else
        int answer = calc(n);
#endif
        unsigned long long elapsed = now_ns() - start;
#ifdef USE_NATIVE
        if (status != 1 || outputs != 1) {
            fprintf(stderr, "status=%d outputs=%d\n", status, outputs);
            return 6;
        }
        dumlet_destroy();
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
#ifdef USE_DVM
    dvm_vm_destroy(vm);
#endif
    unsigned long long flush_start = now_ns();
    fflush(stdout);
    output += now_ns() - flush_start;
    fprintf(stderr, "BENCH_NS %llu %llu %llu %llu\n", entry, init, load, output);
    return 0;
}
