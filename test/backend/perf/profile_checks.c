/* Untimed tests for profile_dispatch.py. The driver adds two counters to a
 * private build of the release loop. DVM_TEST_STEP has its own unfused path. */
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "dvm_task.h"
#include <math.h>

extern unsigned long long dispatches, pairs;
#define CHECK(test) do { if (!(test)) { \
    fprintf(stderr, "%s:%d: %s\n", argv[1], __LINE__, #test); return 1; \
} } while (0)

static int taken(int jump, int flags) {
    switch (jump) {
    case 0x19: return flags == 1;
    case 0x1a: return flags != 1;
    case 0x1b: return flags == 2;
    case 0x1c: return flags != 0;
    case 0x1d: return flags == 0;
    case 0x1e: return flags != 2;
    default: return -1;
    }
}

int main(int argc, char **argv) {
    if (argc != 4) return 2;
    const char *mode = argv[2];
    dvm_ctx *vm = dvm_vm_create(0, !strcmp(mode, "debug"));
    CHECK(vm);
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers, vm->mem->mem_space);
    CHECK(!dvm_interpret(vm, argv[1]));
    dvm_prog *p = vm->prog;
    dvm_reg_u *r = vm->mem->registers;
    if (!strcmp(mode, "count")) {
        dvm_run(vm);
        CHECK(r[EAX].i32 == atoi(argv[3]));
        CHECK(r[EIP].i32 == p->num_instr - 1);
        printf("%llu %llu %d\n", dispatches, pairs, p->num_instr);
    } else {
        /* The fixtures have a compare at PC 0 and a branch at PC 1. */
        const int jump = p->instr[1], fused = atoi(argv[3]);
        CHECK(!!p->operands[0][1].scale_or_dbgfid == fused);
        CHECK(!strcmp(mode, "budget") == !!vm->tasks);
        const int32_t integers[][2] = {
            {INT32_MIN, INT32_MAX}, {-1, -1}, {INT32_MAX, INT32_MIN}
        };
        const float floats[][2] = {
            {-INFINITY, INFINITY}, {0.f, -0.f}, {INFINITY, -1.f},
            {NAN, 1.f}, {1.f, NAN}, {NAN, NAN}
        };
        int fp = p->instr[0] == 0x2a;
        int n = fp ? sizeof floats / sizeof *floats : sizeof integers / sizeof *integers;
        for (int i = 0; i < n; ++i) {
            int flags;
            if (fp) {
                float left = r[XMM1].f32 = floats[i][0];
                float right = r[XMM0].f32 = floats[i][1];
                flags = left == right ? 1 : left > right ? 2 : 0;
            } else {
                int left = r[ESI].i32 = integers[i][0];
                int right = r[EDI].i32 = integers[i][1];
                flags = left == right ? 1 : left > right ? 2 : 0;
            }
            r[EAX].i32 = 99;
            vm->remaining = 2;
            p->start = 0;
            dispatches = pairs = 0;
            dvm_run(vm);
            CHECK(vm->mem->FLAGS == flags);
            CHECK(pairs == fused);
            if (vm->tasks) {
                CHECK(!da_error(vm->tasks) && !vm->remaining);
                CHECK(dispatches == 1 && r[EIP].i32 == 1 && r[EAX].i32 == 99);
            } else {
                CHECK(dispatches + pairs == 4 && r[EIP].i32 == p->num_instr - 1);
                CHECK(r[EAX].i32 == taken(jump, flags));
            }
            /* Starting on the second PC still executes the original jump. */
            vm->remaining = 10;
            r[EAX].i32 = 99;
            p->start = 1;
            dispatches = pairs = 0;
            dvm_run(vm);
            CHECK(!pairs && dispatches == 3 && r[EIP].i32 == p->num_instr - 1);
            CHECK(r[EAX].i32 == taken(jump, flags) && vm->mem->FLAGS == flags);
        }
    }
    dvm_vm_destroy(vm);
    return 0;
}
