/* One synchronous completion of async main per sample, matching dumlet_tick.
 * The DVM image stays loaded. A new task pool is prepared outside the timer. */
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "dvm_task.h"
#include <inttypes.h>
#include <time.h>

static dvm_ctx *vm;
static int outputs, answer;

static void capture(void) {
    const dvm_reg_u *regs = vm->mem->registers;
    if (strcmp(dvm_string_data(vm->mem, regs[EDI].i32), "%d")) outputs = -1;
    else {
        ++outputs;
        answer = regs[ESI].i32;
    }
}

static uint64_t now_ns(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static int measure(char *path, int warm, int count, int expected) {
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers, vm->mem->mem_space);
    if (dvm_interpret(vm, path) || !vm->tasks) return 4;
    ffi_converter_ptrs[0] = capture; /* printf("%d", value), no terminal I/O */
    for (int sample = -warm; sample < count; ++sample) {
        if (sample != -warm) {
            da_free(vm->tasks);
            vm->tasks = da_new((uint64_t)(sample + warm) + 1, NULL);
            if (!vm->tasks) return 5;
        }
        outputs = 0;
        uint64_t start = now_ns();
        if (!da_begin(vm->tasks, 0, 0)) return 6;
        vm->remaining = 10000000;
        dvm_run(vm);
        int status = da_end(vm->tasks);
        uint64_t elapsed = now_ns() - start;
        da_stats stats = da_inspect(vm->tasks);
        if (!vm->remaining || status != 1 || outputs != 1 || answer != expected ||
            stats.tasks || stats.frames || stats.bytes || stats.waiters || stats.pending) {
            fprintf(stderr, "sample %d status %d outputs %d result %d expected %d\n",
                    sample, status, outputs, answer, expected);
            return 7;
        }
        if (sample >= 0) printf("%" PRIu64 " %d\n", elapsed, answer);
    }
    return 0;
}

int main(int argc, char **argv) {
    const char *expected = getenv("DUMLET_BENCH_EXPECT");
    if (argc != 4 || !expected) return 2;
    vm = dvm_vm_create(0, 0);
    if (!vm) return 3;
    int status = measure(argv[1], atoi(argv[2]), atoi(argv[3]), atoi(expected));
    dvm_vm_destroy(vm);
    return status;
}
