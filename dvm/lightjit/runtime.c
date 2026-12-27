#define DVM_GUARD_IMPLEMENTATION
#include "internal.h"
#include <inttypes.h>
#include <unistd.h>

lj_options lj_defaults(void) {
    return (lj_options){ LJ_OFF, 32, 4096, 256, 2048, 0 };
}

void lj_reset(dvm_ctx *vm) {
    lj_state *j = vm->lj;
    lj_options opt = j->opt;
    uint64_t gen = j->stats.generation + 1;
    for (int i = 0; i < j->count; ++i) lj_drop(j, &j->sites[i]);
    memset(j, 0, sizeof *j);
    j->stats.generation = gen;
    j->stats.peak_bytes = sizeof *j + 4096;
    j->opt = opt;
    j->page_size = sysconf(_SC_PAGESIZE);
}

void lj_dispose(dvm_ctx *vm) {
    if (!vm->lj) return;
    lj_reset(vm);
    free(vm->lj);
    vm->lj = NULL;
}

int lj_configure(dvm_ctx *vm, const lj_options *o) {
    if (!vm || !o || o->mode > LJ_AUTO || o->code_kib > 4096 ||
        vm->prog->num_instr) return 0;
    lj_dispose(vm);
    vm->lj_disabled = NULL;
    if (o->mode == LJ_OFF) return 1;
    if ((uint64_t)o->memory_kib * 1024 < sizeof(lj_state) + 4096)
        vm->lj_disabled = "memory-limit";
    else if (!(vm->lj = calloc(1, sizeof(lj_state))))
        vm->lj_disabled = "allocation";
    else vm->lj->opt = *o;
    return 1;
}

lj_stats lj_read(const dvm_ctx *vm) {
    if (vm->lj) return vm->lj->stats;
    return (lj_stats){.disabled = vm->lj_disabled};
}

void lj_report(const dvm_ctx *vm, FILE *f) {
    lj_stats t = lj_read(vm);
    fprintf(f, "{\"generation\":%" PRIu64 ",\"hits\":%" PRIu64
            ",\"evictions\":%" PRIu64 ",\"peak_bytes\":%" PRIu64
            ",\"code_bytes\":%" PRIu64 ",\"live_pages\":%" PRIu64
            ",\"disabled\":\"%s\",\"regions\":[", t.generation, t.hits,
            t.evictions, t.peak_bytes, t.code_bytes, t.live_pages, t.disabled ? t.disabled : "");
    for (int i = 0; vm->lj && i < vm->lj->count; ++i) {
        const lj_site *s = &vm->lj->sites[i];
        fprintf(f, "%s{\"entry_pc\":%d,\"kind\":\"%s\",\"calls\":%u,\"backedges\":%u,"
                "\"attempts\":%u,\"compiled\":%u,\"hits\":%" PRIu64
                ",\"guard_exits\":%u,\"fallback_reason\":\"%s\",\"bad_pc\":%d,"
                "\"compile_ns\":%" PRIu64 ",\"code_bytes\":%u}",
                i ? "," : "", s->pc, s->function ? "function" : "loop", s->calls,
                s->backedges, s->attempts, s->compiled, s->hits, s->guard_exits,
                s->reason ? s->reason : "", s->bad_pc, s->compile_ns, s->bytes);
    }
    fputs("]}", f);
}

static void compile(dvm_ctx *vm, lj_site *s, int check_only) {
    lj_state *j = vm->lj;
    uint64_t start = lj_now();
    uint64_t need = sizeof *j + sizeof(lj_region) + 4096 + j->stats.code_bytes;
    s->queued = 0;
    if (need > (uint64_t)j->opt.memory_kib * 1024) {
        s->reason = "memory-limit";
        return;
    }
    lj_region *r = calloc(1, sizeof *r);
    if (!r) { s->reason = "allocation"; return; }
    if (need > j->stats.peak_bytes) j->stats.peak_bytes = need;
    s->reason = lj_verify(vm, s, r);
    s->verified = !s->reason;
    if (!check_only && !s->reason) {
        ++s->attempts;
        s->locals = r->locals;
        s->reserve = r->reserve;
        s->reason = lj_emit(r);
        /* A larger inlined body may exceed the encoder or page budget.
           Retry with the original recursive entry before publishing. */
        uint64_t mapped = j->page_size ?
            ((uint64_t)r->length + j->page_size-1) / j->page_size * j->page_size : 0;
        if (r->leaf && (r->error || mapped > (uint64_t)j->opt.code_kib*1024 ||
            mapped + sizeof *j + sizeof *r + 4096 > (uint64_t)j->opt.memory_kib*1024)) {
            r->leaf = r->error = 0;
            s->reason = lj_emit(r);
        }
        if (!s->reason && j->opt.deferred && lj_now() - start > 1000000)
            s->reason = "compile-budget";
        if (!s->reason) s->reason = lj_publish(j, s, r);
    }
    free(r);
    s->compile_ns += lj_now() - start;
}

void lj_profile_finish(dvm_ctx *vm) {
    lj_state *j = vm->lj;
    for (int i = 0; i < j->count; ++i)
        if (j->sites[i].function) j->sites[i].backedges = 0;
    for (int i = 0; i < j->count; ++i) {
        lj_site *s = &j->sites[i];
        if (!s->function && j->owners[s->pc]) {
            lj_site *fn = &j->sites[j->owners[s->pc]-1];
            uint64_t total = (uint64_t)fn->backedges + s->backedges;
            fn->backedges = total > UINT32_MAX ? UINT32_MAX : total;
        }
        if ((s->calls || s->backedges) && !s->reason && !s->verified)
            compile(vm,s,1);
    }
}

int lj_poll(dvm_ctx *vm) {
    lj_state *j = vm->lj;
    for (int i = 0; j && i < j->count; ++i) {
        lj_site *s = j->sites + i;
        if (s->queued) { compile(vm, s, 0); return 1; }
    }
    return 0;
}

static int ready(dvm_ctx *vm, lj_site *s) {
    lj_state *j = vm->lj;
    if (s->reason || s->queued) return 0;
    if (!s->page) {
        if (j->opt.deferred) { s->queued = 1; return 0; }
        compile(vm, s, 0);
    }
    return s->page != NULL;
}

static int enter(dvm_ctx *vm, lj_site *s) {
    dvm_mem *m = vm->mem;
    dvm_reg_u *regs = m->registers;
    if (m->mem_space_size != MAX_MEMORY_SIZE) return 0;
    unsigned fuel = UINT32_MAX;
#ifdef DVM_EMBEDDED
    fuel = lj_available();
    if (!fuel) return 0;
#endif
    /* Frame-relative DVM operands add a byte displacement directly to
       EBP. Push/pop use a separate word-indexed convention. */
    int floor = m->heap_offset + dvm_mem_get_fheap_size(HEAP_KIND_32)
                               + dvm_mem_get_fheap_size(HEAP_KIND_128);
    if (!s->function && s->locals) {
        int bp = regs[EBP].i32, sp = regs[ESP].i32;
        if ((unsigned)bp > MAX_MEMORY_SIZE/4 || sp < floor || bp - s->locals < sp)
            return 0;
    }
    if (s->function) {
        /* The call PC is already on the stack. Execute the verified two
           prologue instructions once, with DVM word-indexed stack semantics. */
        int sp = regs[ESP].i32;
        if (sp <= floor + s->reserve || (unsigned)sp > m->mem_space_size / 4u) return 0;
        ((int32_t *)m->mem_space)[--sp] = regs[EBP].i32;
        regs[ESP].i32 = regs[EBP].i32 = sp;
    }
    lj_frame frame = {regs, m->mem_space, m->FLAGS, m->remainder,
                      m->mem_space_size, 0, fuel, regs[EBP].i32, vm->lj->span, floor + s->reserve};
#ifdef LJ_REC_AUDIT
    frame.depth=frame.deepest=1;
    frame.stop_pc=vm->lj->stop_pc;
    frame.stop_depth=vm->lj->stop_depth;
#endif
    ++s->active;
    uint32_t exit = ((lj_entry)s->page)(&frame);
#ifdef LJ_REC_AUDIT
    if (exit==LJ_GUARD && frame.stop_pc && frame.next_pc==(unsigned)frame.stop_pc)
        vm->lj->stop_pc=0;
#endif
    --s->active;
    ++s->hits;
    ++vm->lj->stats.hits;
    s->stamp = ++vm->lj->clock;
#ifdef DVM_EMBEDDED
    /* Fuel is decremented before executing each instruction. A failed
       guard leaves that instruction for dvm_check_pc to charge on retry. */
    lj_charge(fuel - frame.fuel - (exit == LJ_GUARD));
#endif
    m->FLAGS = frame.flags;
    m->remainder = frame.remainder;
    regs[EIP].i32 = (int)frame.next_pc - 1;
    if (exit == LJ_GUARD) {
        ++s->guard_exits;
#ifdef LJ_TRACE_EXPERIMENT
        if (!s->function) {
            /* Re-sample a changed hot path after 32 interpreted backedges.
               Bound the number of recordings even for alternating input. */
            if (++s->misses == 8) {
                lj_drop(vm->lj,s);
                if (s->attempts >= 3) s->reason = "repeated-guard";
                else { s->cooldown = 32; s->misses = 0; }
            }
            return 1;
        }
#endif
        if (s->guard_exits >= 8) {
            s->reason = "repeated-guard";
            lj_drop(vm->lj, s);
        }
    }
    return 1;
}

static void count(uint32_t *n) { if (*n != UINT32_MAX) ++*n; }

int lj_call(dvm_ctx *vm, int pc, int target) {
    lj_state *j = vm->lj;
    if (!j->info[pc].direct || !j->info[target].function) return 0;
    lj_site *s = &j->sites[j->owners[target]-1];
    uint32_t prev = s->calls;
    count(&s->calls);
    if (s->reason) return 0;
    if ((j->opt.calls && prev >= j->opt.calls) ||
        (j->opt.backedges && s->backedges >= j->opt.backedges))
        return ready(vm, s) && enter(vm, s);
    return 0;
}

#ifdef LJ_TRACE_EXPERIMENT
/* Record exactly one header-to-header path without executing generated
   code or recording through a call. Only one trace may be pending. */
static void trace_edge(dvm_ctx *vm, int pc) {
    lj_state *j = vm->lj;
    int prev = j->previous;
    if (prev >= 0 && lj_branch(vm->prog->instr[prev]) && vm->prog->instr[prev] != 22)
        j->path[prev-j->recording->pc] = pc == prev+1 ? 2 : 3;
}

void lj_record(dvm_ctx *vm, int pc) {
    lj_state *j = vm->lj;
    lj_site *s = j->recording;
    int op = vm->prog->instr[pc];
    if (pc < s->pc || pc >= s->end || j->path[pc-s->pc] ||
        (op & 255) == 23 || op == 24 || op == 31) {
        s->reason = "trace-boundary";
        j->recording = NULL;
    } else {
        trace_edge(vm,pc);
        j->previous = pc;
        j->path[pc-s->pc] = 1;
    }
}
#endif

void lj_edge(dvm_ctx *vm, int pc, int target) {
    lj_state *j = vm->lj;
    if (!j->info[pc].direct || !j->loops[target]) return;
    lj_site *s = &j->sites[j->loops[target]-1];
    lj_site *fn = j->owners[pc] ? &j->sites[j->owners[pc]-1] : NULL;
    if (fn) count(&fn->backedges);
    count(&s->backedges);
    if (!j->opt.backedges || s->backedges <= j->opt.backedges || s->reason) return;
#ifdef LJ_TRACE_EXPERIMENT
    if (s->cooldown) { --s->cooldown; return; }
    if (j->recording && j->recording != s) return;
#endif
    /* Give eligible whole functions priority on their next direct call. */
    if (fn && fn->calls && !fn->reason && !j->opt.deferred) {
        if (!fn->verified) compile(vm, fn, 1);
        if (fn->verified) { s->reason = "function-priority"; return; }
    }
#ifdef LJ_TRACE_EXPERIMENT
    if (!s->page) {
        if (s->end-s->pc > LJ_INS || j->opt.deferred) {
            s->reason = "trace-limit";
            return;
        }
        if (!j->recording) {
            memset(j->path,0,sizeof j->path);
            j->previous = -1;
            j->recording = s;
            return;
        }
        trace_edge(vm,target);
        compile(vm,s,0);
        j->recording = NULL;
    }
#endif
    if (ready(vm, s)) enter(vm, s);
}
