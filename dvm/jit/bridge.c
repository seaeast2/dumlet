/* This file is linked into the optional host only. It never owns native code. */
#include "internal.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
#include "../dvm_task.h"
#include <limits.h>

static void increment(uint64_t *v) {
    if (*v != UINT64_MAX) ++*v;
}

int dvm_jit_fail(dvm_ctx *vm, int code, int pc) {
    if (vm && vm->jit && !vm->jit->error) {
        vm->jit->error = code;
        vm->jit->error_pc = pc;
    }
    return 0;
}

dvm_ctx *dvm_jit_create(int arc, int debug) {
    dvm_ctx *vm = dvm_vm_create(arc, debug);
    if (!vm) return NULL;
    vm->jit = calloc(1, sizeof(*vm->jit));
    if (!vm->jit) {
        dvm_vm_destroy(vm);
        return NULL;
    }
    vm->jit->error_pc = -1;
    init_internal_ffi(vm);
    init_external_ffi((reg_u *)vm->mem->registers, vm->mem->mem_space);
    return vm;
}

void dvm_jit_declare(dvm_ctx *vm, const char *name) {
    dvm_jit_runtime *j = vm->jit;
    if (j->pending || strlen(name) >= NString) j->malformed = 1;
    if (j->malformed) return;
    if (j->count == j->capacity) {
        size_t cap = j->capacity ? 2 * j->capacity : 16;
        if (cap <= j->capacity || cap > SIZE_MAX / sizeof(jit_symbol)) {
            j->malformed = 1;
            return;
        }
        jit_symbol *symbols = realloc(j->symbols, cap * sizeof(*symbols));
        if (!symbols) {
            j->malformed = 1;
            return;
        }
        j->symbols = symbols;
        j->capacity = cap;
    }
    jit_symbol *s = &j->symbols[j->count];
    memset(s, 0, sizeof(*s));
    strcpy(s->name, name);
    j->pending = 1;
}

void dvm_jit_label(dvm_ctx *vm, const char *name, int pc) {
    dvm_jit_runtime *j = vm->jit;
    if (j->malformed || !j->pending) return;
    jit_symbol *s = &j->symbols[j->count];
    if (strcmp(s->name, name) || (!j->count && pc != 0) ||
        (j->count && pc <= j->symbols[j->count - 1].entry))
        j->malformed = 1;
    s->entry = pc;
    ++j->count;
    j->pending = 0;
}

int dvm_jit_load(dvm_ctx *vm, const char *bytes, size_t len, const char *name) {
    if (!vm || !vm->jit || vm->jit->loaded || vm->jit->running) return 0;
    if (!bytes || !len || len >= INT_MAX || memchr(bytes, 0, len))
        return dvm_jit_fail(vm, DVM_JIT_LOAD, -1);
    /* Only the compiler's own output is accepted, never a user-supplied
     * program or sidecar. The file loader includes the trailing NUL in len. */
    char *source = malloc(len + 1);
    if (!source) return dvm_jit_fail(vm, DVM_JIT_MEMORY, -1);
    memcpy(source, bytes, len);
    source[len] = 0;
    vm->jit->loaded = -1;
    if (dvm_load_owned(vm, source, (int)len + 1, (char *)(name ? name : "jit")) ||
        vm->prog->num_instr < 2 || (unsigned)vm->prog->start >= (unsigned)(vm->prog->num_instr - 1))
        return dvm_jit_fail(vm, DVM_JIT_LOAD, -1);
    vm->jit->loaded = 1;
    return 1;
}

void dvm_jit_unbind(dvm_ctx *vm) {
    if (!vm || !vm->jit || vm->jit->running) return;
    dvm_jit_runtime *j = vm->jit;
    free(j->map);
    j->map = NULL;
    memset(&j->options, 0, sizeof(j->options));
}

int dvm_jit_configure(dvm_ctx *vm, const dvm_jit_config *config) {
    if (!vm || !vm->jit || !config || vm->jit->running || vm->jit->loaded != 1) return 0;
    dvm_jit_unbind(vm);
    vm->jit->options = *config;
    vm->jit->options.invoke = NULL;
    vm->jit->error = 0;
    vm->jit->error_pc = -1;
    return 1;
}

int dvm_jit_bind(dvm_ctx *vm, const dvm_jit_function *fn, size_t nf,
                 const dvm_jit_site *sites, size_t ns, const dvm_jit_config *config) {
    if (!dvm_jit_configure(vm, config)) return 0;
    dvm_jit_runtime *j = vm->jit;
    dvm_prog *p = vm->prog;
    int n = p->num_instr - 1; /* halt has no operand array */
    if (vm->tasks || vm->debug || vm->mem->arc || j->malformed || j->pending ||
        !fn || !nf || nf != j->count || (ns && !sites) || ns > (size_t)n)
        return dvm_jit_fail(vm, DVM_JIT_BIND, -1);
    jit_instruction *map = calloc((size_t)n, sizeof(*map));
    if (!map) return dvm_jit_fail(vm, DVM_JIT_MEMORY, -1);
    int bad = -1;
    for (size_t i = 0; i < nf; ++i) {
        jit_symbol *s = &j->symbols[i];
        const int end = i + 1 < nf ? j->symbols[i + 1].entry : n;
        bad = s->entry;
        s->label = dvm_htab_find_ptr(p->data_htab, s->name);
        if (!s->label || *s->label != s->entry || s->entry >= end ||
            !fn[i].name || strcmp(fn[i].name, s->name) ||
            fn[i].entry != s->entry || fn[i].end != end) goto reject;
        memset(&s->stats, 0, sizeof(s->stats));
        s->active = 0;
        for (int pc = s->entry; pc < end; ++pc) map[pc].owner = s;
    }
    for (size_t i = 0; i < ns; ++i) {
        int pc = sites[i].pc, target = sites[i].target;
        bad = pc;
        if ((unsigned)pc >= (unsigned)n || (unsigned)target >= (unsigned)n ||
            map[pc].callee || p->instr[pc] != 0x17) goto reject;
        jit_symbol *callee = map[target].owner;
        if (callee->entry != target || p->operands[pc][0].base != callee->label ||
            p->operands[pc][0].is_memref_or_dbgcol) goto reject;
        map[pc].callee = callee;
    }
    for (int pc = 0; pc < n; ++pc) {
        bad = pc;
        if (p->instr[pc] == 0x31 || (p->instr[pc] == 0x17 && !map[pc].callee)) goto reject;
    }
    j->map = map;
    j->options = *config;
    return 1;
reject:
    free(map);
    return dvm_jit_fail(vm, DVM_JIT_BIND, bad);
}

const dvm_jit_stats *dvm_jit_get(const dvm_ctx *vm, int entry) {
    if (!vm || !vm->jit || !vm->jit->map ||
        (unsigned)entry >= (unsigned)(vm->prog->num_instr - 1)) return NULL;
    const jit_symbol *s = vm->jit->map[entry].owner;
    return s->entry == entry ? &s->stats : NULL;
}

int dvm_jit_pc(const dvm_ctx *vm) {
    return vm ? vm->mem->registers[EIP].i32 : -1;
}

int dvm_jit_error(const dvm_ctx *vm) {
    return vm && vm->jit ? vm->jit->error : DVM_JIT_ERROR;
}

int dvm_jit_error_pc(const dvm_ctx *vm) {
    return vm && vm->jit ? vm->jit->error_pc : -1;
}

int dvm_jit_async(const dvm_ctx *vm) { return vm && vm->tasks; }
int dvm_jit_debug(const dvm_ctx *vm) { return vm && vm->debug; }
uint64_t dvm_jit_remaining(const dvm_ctx *vm) { return vm->jit->remaining; }
void dvm_jit_set_remaining(dvm_ctx *vm, uint64_t value) { vm->jit->remaining = value; }
uint32_t dvm_jit_depth_remaining(const dvm_ctx *vm) {
    const dvm_jit_runtime *j = vm->jit;
    if (!j->options.depth) return UINT32_MAX;
    return j->depth < j->options.depth ? j->options.depth - j->depth : 0;
}

/* No VM stack changes precede this decision. In particular a MISS executes
 * the original push/jump pair once. The callback owns native budget charges. */
int dvm_jit_call(dvm_ctx *vm, int pc, int target, int direct) {
    dvm_jit_runtime *j = vm->jit;
    jit_symbol *callee = NULL;
    if (!dvm_jit_depth_remaining(vm)) {
        dvm_jit_fail(vm, DVM_JIT_LIMIT, pc);
        return DVM_JIT_LIMIT;
    }
    if (j->map && direct && !vm->tasks && !vm->debug && !vm->mem->arc) {
        callee = j->map[pc].callee;
        if (!callee || callee->entry != target || callee->label != vm->prog->operands[pc][0].base) {
            dvm_jit_fail(vm, DVM_JIT_BIND, pc);
            return DVM_JIT_BIND;
        }
        if (!callee->active && j->options.invoke) {
            uint32_t result = 0;
            int status = j->options.invoke(j->options.user, pc, target,
                (uint32_t)vm->mem->registers[EDI].i32, &result);
            if (j->allocation) {
                dvm_jit_release(vm, j->allocation);
                if (status >= 0) status = DVM_JIT_MEMORY;
            }
            if (status < 0) dvm_jit_fail(vm, status, pc);
            if (j->error) return j->error;
            if (status == DVM_JIT_HIT) {
                increment(&callee->stats.hits);
                vm->mem->registers[EAX].i32 = (int32_t)result;
                return DVM_JIT_HIT;
            }
            increment(&callee->stats.misses);
        }
    }
    if (j->remaining != UINT64_MAX) {
        if (!j->remaining) {
            dvm_jit_fail(vm, DVM_JIT_LIMIT, pc);
            return DVM_JIT_LIMIT;
        }
        --j->remaining;
    }
    ++j->depth;
    if (callee) {
        ++callee->active;
        increment(&callee->stats.entries);
    }
    return DVM_JIT_MISS;
}

void dvm_jit_return(dvm_ctx *vm, int pc, int caller) {
    dvm_jit_runtime *j = vm->jit;
    if (!j->depth) return; /* main returns to the synthetic halt */
    --j->depth;
    if (!j->map || (unsigned)caller >= (unsigned)(vm->prog->num_instr - 1)) return;
    jit_symbol *s = j->map[caller].callee;
    if (!s || s != j->map[pc].owner || !s->active) return;
    increment(&s->stats.completed);
    /* Defer replacing a directly-recursive tree until its root has returned. */
    if (!--s->active && ((j->options.calls && s->stats.completed >= j->options.calls) ||
                         (j->options.backedges && s->stats.backedges >= j->options.backedges)))
        s->stats.hot = 1;
}

uint64_t dvm_jit_allocations(const dvm_ctx *vm) { return vm->jit->allocations; }
uint64_t dvm_jit_frees(const dvm_ctx *vm) { return vm->jit->frees; }

uint32_t dvm_jit_allocate(void *user, uint32_t bytes, uint32_t **host_out) {
    dvm_ctx *vm = user;
    dvm_jit_runtime *j = vm->jit;
    *host_out = NULL;
    if (j->options.fail_alloc || j->allocation || !dvm_jit_can_allocate(vm->mem, bytes))
        return 0;
    uint32_t offset = (uint32_t)dvm_mem_vmalloc(vm, (int)bytes, 0);
    j->allocation = offset;
    increment(&j->allocations);
    *host_out = (uint32_t *)((uint8_t *)vm->mem->mem_space + offset);
    return offset;
}

void dvm_jit_release(void *user, uint32_t address) {
    dvm_ctx *vm = user;
    dvm_jit_runtime *j = vm->jit;
    if (!address || address != j->allocation) {
        dvm_jit_fail(vm, DVM_JIT_MEMORY, dvm_jit_pc(vm));
        return;
    }
    dvm_mem_vmfree(vm, (int)address);
    j->allocation = 0;
    increment(&j->frees);
}

static int play(dvm_ctx *vm) {
    dvm_jit_runtime *j = vm->jit;
    if (j->runs) {
        da_free(vm->tasks);
        vm->tasks = da_new(j->runs + 1, NULL);
        if (!vm->tasks) return dvm_jit_fail(vm, DVM_JIT_MEMORY, -1);
    }
    for (uint64_t frame = 0; frame < 100000; ++frame) {
        if (!da_begin(vm->tasks, frame, 16 * frame))
            return dvm_jit_fail(vm, DVM_JIT_ERROR, dvm_jit_pc(vm));
        vm->remaining = 10000000;
        dvm_run(vm);
        if (j->error) return 0;
        if (!vm->remaining) return dvm_jit_fail(vm, DVM_JIT_LIMIT, dvm_jit_pc(vm));
        int done = da_end(vm->tasks);
        if (done < 0 || da_has_events(vm->tasks))
            return dvm_jit_fail(vm, DVM_JIT_ERROR, dvm_jit_pc(vm));
        if (done) return 1;
    }
    return dvm_jit_fail(vm, DVM_JIT_LIMIT, dvm_jit_pc(vm));
}

int dvm_jit_run(dvm_ctx *vm, uint32_t *out) {
    if (!vm || !vm->jit || !out) return 0;
    dvm_jit_runtime *j = vm->jit;
    if (j->running || j->loaded != 1 || j->error) return 0;
    j->running = 1;
    j->depth = 0;
    j->remaining = j->options.budget ? j->options.budget - 1 : UINT64_MAX; /* main */
    if (vm->debug) istack_init(vm->debug->call_stack);
    if (vm->tasks) play(vm);
    else dvm_run(vm);
    j->running = 0;
    increment(&j->runs);
    if (j->error) return 0;
    *out = (uint32_t)vm->mem->registers[EAX].i32;
    return 1;
}

void dvm_jit_dispose(dvm_ctx *vm) {
    dvm_jit_runtime *j = vm->jit;
    if (!j) return;
    if (j->allocation) dvm_jit_release(vm, j->allocation);
    dvm_jit_unbind(vm);
    free(j->symbols);
    free(j);
    vm->jit = NULL;
}

void dvm_jit_destroy(dvm_ctx *vm) {
    if (vm && vm->jit && !vm->jit->running) dvm_vm_destroy(vm);
}
