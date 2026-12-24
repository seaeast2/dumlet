#ifndef DVM_JIT_INTERNAL_H
#define DVM_JIT_INTERNAL_H

#include "dvm.h"
#include "bridge.h"

/* Parser-owned ranges are independent of the compiler's proposed ranges.
 * The parsed pointer must belong to the live VM, including at PC zero. */
typedef struct {
    char name[NString];
    int entry;
    int *label;
    uint32_t active;
    dvm_jit_stats stats;
} jit_symbol;

typedef struct {
    jit_symbol *owner;
    jit_symbol *callee;
} jit_instruction;

typedef struct dvm_jit_runtime {
    dvm_jit_config options;
    jit_symbol *symbols;
    size_t count, capacity;
    jit_instruction *map;
    int pending, malformed, loaded, running;
    int error, error_pc;
    uint32_t depth;
    uint64_t remaining, runs;
    uint32_t allocation;
    uint64_t allocations, frees;
} dvm_jit_runtime;

int dvm_load_owned(dvm_ctx *vm, char *source, int length, char *name);
void dvm_jit_declare(dvm_ctx *vm, const char *name);
void dvm_jit_label(dvm_ctx *vm, const char *name, int pc);
void dvm_jit_dispose(dvm_ctx *vm);
int dvm_jit_call(dvm_ctx *vm, int pc, int target, int direct);
void dvm_jit_return(dvm_ctx *vm, int pc, int caller);
int dvm_jit_fail(dvm_ctx *vm, int code, int pc);
int dvm_jit_can_allocate(dvm_mem *mem, uint32_t bytes);

/* Called only for taken backedges, including fused compare/jump pairs. */
static inline int dvm_jit_edge(dvm_ctx *vm, int pc, int target)
{
    dvm_jit_runtime *j = vm->jit;
    if (j->remaining != UINT64_MAX) {
        if (!j->remaining) return dvm_jit_fail(vm, DVM_JIT_LIMIT, pc);
        --j->remaining;
    }
    if (j->map && (unsigned)target < (unsigned)(vm->prog->num_instr - 1)) {
        jit_symbol *owner = j->map[pc].owner;
        if (owner == j->map[target].owner) {
            uint64_t cap = j->options.backedges ? j->options.backedges : UINT64_MAX;
            if (!owner->stats.hot && owner->stats.backedges < cap)
                ++owner->stats.backedges;
        }
    }
    return 1;
}

#endif
