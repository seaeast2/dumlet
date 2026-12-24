/* Link just the C VM and fake native entries. No LLVM, compiler or filesystem. */
#include "dvm.h"
#include "dvm/jit/bridge.h"
#include <limits.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); exit(1); } } while (0)
#define ENTER "\tpush %ebp\n\tmovi %esp, %ebp\n"
#define RET "\tleave\n\tret\n"
#define MAIN ".text\n.globl main.i\nmain.i:\n" ENTER
#define END ".section .end\n"
#define CALC ".text\n.globl calc.ii\ncalc.ii:\n" ENTER

static const char counting[] =
    CALC "\tmovi $0, %eax\n.loop:\n\taddi $1, %eax\n\tcmpi %edi, %eax\n\tjl .loop\n" RET
    MAIN "\tsubi $16, %esp\n\tmovi $51, -4(%ebp)\n\tmovi $5, %edi\n"
    "\tcall calc.ii\n\taddi -4(%ebp), %eax\n" RET END;
static const dvm_jit_function ranges[] = {{"calc.ii", 0, 8}, {"main.i", 8, 17}};
static const dvm_jit_site call = {13, 0};

static dvm_ctx *load(const char *source, int debug) {
    dvm_ctx *vm = dvm_jit_create(0, debug);
    CHECK(vm && dvm_jit_load(vm, source, strlen(source), "fixture"));
    return vm;
}

typedef struct {
    dvm_ctx *vm;
    int called, status;
} stub;

static int invoke(void *user, int pc, int target, uint32_t arg, uint32_t *out) {
    stub *s = user;
    dvm_ctx *vm = s->vm;
    ++s->called;
    CHECK(pc == call.pc && target == 0 && arg == 5 && dvm_jit_pc(vm) == pc);
    CHECK(vm->mem->registers[EBP].i32 - vm->mem->registers[ESP].i32 == 16);
    CHECK(dvm_jit_depth_remaining(vm) == 7);
    if (!dvm_jit_get(vm, target)->hot) return DVM_JIT_MISS;
    uint32_t *words = NULL;
    uint32_t address = dvm_jit_allocate(vm, 64, &words);
    if (!address) return DVM_JIT_MEMORY;
    CHECK(words && !words[15]);
    words[15] = arg;
    *out = words[15];
    if (s->status == DVM_JIT_HIT) dvm_jit_release(vm, address);
    return s->status; /* outstanding allocation must be reclaimed on error */
}

static void verify_map(void) {
    dvm_ctx *vm = load(counting, 0);
    dvm_jit_config config = {0};
    CHECK(!dvm_jit_bind(vm, ranges, 2, NULL, 0, &config));
    CHECK(dvm_jit_error(vm) == DVM_JIT_BIND && dvm_jit_error_pc(vm) == call.pc);
    dvm_jit_site sites[] = {{call.pc, 0}, {call.pc, 0}};
    CHECK(!dvm_jit_bind(vm, ranges, 2, sites, 2, &config));
    sites[0].target = 8;
    CHECK(!dvm_jit_bind(vm, ranges, 2, sites, 1, &config));
    sites[0] = (dvm_jit_site){12, 0};
    CHECK(!dvm_jit_bind(vm, ranges, 2, sites, 1, &config));
    dvm_jit_function bad[] = {ranges[0], ranges[1]};
    bad[0].end = 7;
    CHECK(!dvm_jit_bind(vm, bad, 2, &call, 1, &config));
    bad[0].end = 8;
    bad[0].name = "other.ii";
    CHECK(!dvm_jit_bind(vm, bad, 2, &call, 1, &config));
    int other_zero = 0;
    int *old = vm->prog->operands[call.pc][0].base;
    vm->prog->operands[call.pc][0].base = &other_zero;
    CHECK(!dvm_jit_bind(vm, ranges, 2, &call, 1, &config));
    vm->prog->operands[call.pc][0].base = old;
    CHECK(dvm_jit_bind(vm, ranges, 2, &call, 1, &config));
    dvm_jit_unbind(vm);
    CHECK(!dvm_jit_get(vm, 0));
    dvm_jit_destroy(vm);

    vm = load(counting, 1);
    CHECK(!dvm_jit_bind(vm, ranges, 2, &call, 1, &config));
    CHECK(dvm_jit_configure(vm, &config));
    uint32_t result;
    CHECK(dvm_jit_run(vm, &result) && result == 56);
    dvm_jit_destroy(vm);
}

static void promotion(int status, int fail_alloc) {
    dvm_ctx *vm = load(counting, 0);
    stub s = {vm, 0, status};
    dvm_jit_config config = {&s, invoke, 32, 4, 0, 7, fail_alloc};
    CHECK(dvm_jit_bind(vm, ranges, 2, &call, 1, &config));
    const dvm_jit_stats *stats = dvm_jit_get(vm, 0);
    CHECK(stats && !stats->hot);
    uint32_t out = 0;
    vm->mem->registers[EBX].i32 = 139;
    vm->mem->registers[R15].i32 = -30;
    CHECK(dvm_jit_run(vm, &out) && out == 56 && s.called == 1);
    CHECK(stats->entries == 1 && stats->completed == 1 && stats->hot);
    CHECK(stats->backedges == 4 && !stats->hits && stats->misses == 1);
    int sp = vm->mem->registers[ESP].i32, bp = vm->mem->registers[EBP].i32;
    CHECK(dvm_jit_pc(vm) == 17);
    out = 194;
    if (status == DVM_JIT_HIT && !fail_alloc) {
        CHECK(dvm_jit_run(vm, &out) && out == 56 && s.called == 2);
        CHECK(stats->entries == 1 && stats->completed == 1 && stats->hits == 1);
        CHECK(dvm_jit_pc(vm) == 17 && vm->mem->registers[ESP].i32 == sp);
        CHECK(vm->mem->registers[EBP].i32 == bp);
        CHECK(vm->mem->registers[EBX].i32 == 139 && vm->mem->registers[R15].i32 == -30);
    } else {
        CHECK(!dvm_jit_run(vm, &out) && out == 194 && s.called == 2);
        CHECK(dvm_jit_error(vm) == (fail_alloc ? DVM_JIT_MEMORY : status));
        CHECK(dvm_jit_error_pc(vm) == call.pc && stats->entries == 1);
    }
    CHECK(dvm_jit_allocations(vm) == (uint64_t)!fail_alloc);
    CHECK(dvm_jit_frees(vm) == dvm_jit_allocations(vm));
    dvm_jit_destroy(vm);
}

static void recursive(void) {
    const char source[] = CALC "\tmovi $0, %eax\n\tcmpi $0, %edi\n\tje .done\n"
        "\tsubi $1, %edi\n\tcall calc.ii\n\taddi $1, %eax\n.done:\n" RET
        MAIN "\tmovi $5, %edi\n\tcall calc.ii\n" RET END;
    const dvm_jit_function f[] = {{"calc.ii", 0, 10}, {"main.i", 10, 16}};
    const dvm_jit_site calls[] = {{6, 0}, {13, 0}};
    dvm_ctx *vm = load(source, 0);
    dvm_jit_config config = {.calls = 4, .depth = 6, .budget = 7};
    CHECK(dvm_jit_bind(vm, f, 2, calls, 2, &config));
    uint32_t result = 123;
    CHECK(dvm_jit_run(vm, &result) && result == 5);
    const dvm_jit_stats *s = dvm_jit_get(vm, 0);
    CHECK(s->entries == 6 && s->completed == 6 && s->hot && !s->backedges);
    CHECK(dvm_jit_remaining(vm) == 0);
    config.depth = 5;
    CHECK(dvm_jit_configure(vm, &config));
    CHECK(!dvm_jit_run(vm, &result) && result == 5 && dvm_jit_error(vm) == DVM_JIT_LIMIT);
    dvm_jit_destroy(vm);
}

static void negative(const char *source, int expected) {
    dvm_ctx *vm = load(source, 0);
    dvm_jit_config config = {.budget = 5};
    CHECK(dvm_jit_configure(vm, &config));
    uint32_t result = 77;
    CHECK(!dvm_jit_run(vm, &result) && result == 77 && dvm_jit_error(vm) == expected);
    CHECK(dvm_jit_error_pc(vm) >= 0);
    dvm_jit_destroy(vm);
}

int main(void) {
    verify_map();
    promotion(DVM_JIT_HIT, 0);
    promotion(DVM_JIT_NUMERIC, 0);
    promotion(DVM_JIT_HIT, 1);
    recursive();
    negative(counting, DVM_JIT_LIMIT);
    negative(MAIN ".loop:\n\tjmp .loop\n" RET END, DVM_JIT_LIMIT);
    negative(MAIN "\tdivi $0, %eax\n" RET END, DVM_JIT_NUMERIC);
    negative(MAIN "\tmovi $-2147483648, %eax\n\tmodi $-1, %eax\n" RET END, DVM_JIT_NUMERIC);
    negative(MAIN "\tshl $32, %eax\n" RET END, DVM_JIT_NUMERIC);
    negative(MAIN "\tshr $-1, %eax\n" RET END, DVM_JIT_NUMERIC);
    negative(MAIN "\tmovi $2143289344, %xmm0\n\tf2i %xmm0, %eax\n" RET END, DVM_JIT_NUMERIC);
    puts("DVM JIT mapping, promotion, ABI, errors, limits, recursion and memory passed");
    return 0;
}
