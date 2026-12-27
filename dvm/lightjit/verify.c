#include "internal.h"

/* The loader owns symbol nodes. Their addresses, unlike their values, are
   stable across forward references and hash table expansion. */
static int **label_slot(lj_state *j, int *key) {
    unsigned h = ((uintptr_t)key >> 3) % LJ_LABELS;
    for (int i = 0; i < LJ_LABELS; ++i, h = (h+1) % LJ_LABELS)
        if (!j->labels[h] || j->labels[h] == key) return &j->labels[h];
    return NULL;
}

void lj_declare(dvm_ctx *vm, const char *name) {
    lj_state *j = vm->lj;
    if (*j->pending || strlen(name) >= sizeof j->pending) {
        j->stats.disabled = "declaration";
        return;
    }
    strcpy(j->pending, name);
    j->declared = vm->prog->num_instr;
}

void lj_label(dvm_ctx *vm, const char *name) {
    lj_state *j = vm->lj;
    int pc = vm->prog->num_instr;
    int *key = dvm_htab_find_ptr(vm->prog->data_htab, name);
    int **slot = label_slot(j, key);
    if (!key || !slot || *slot || pc >= LJ_PCS) {
        j->stats.disabled = "invalid-label";
        return;
    }
    *slot = key;
    if (*j->pending) {
        if (j->declared != pc || strcmp(j->pending, name) || j->info[pc].function)
            j->stats.disabled = "function-boundary";
        j->info[pc].function = !strncmp(name, "__global_var_init.", 18) ? 2 : 1;
        *j->pending = 0;
    }
}

void lj_origin(dvm_ctx *vm, int arg, int kind) {
    int pc = vm->prog->num_instr - 1;
    if ((unsigned)pc < LJ_PCS) vm->lj->info[pc].kind[arg] = kind;
}

static int site(lj_state *j, int pc, int function) {
    if (j->count == LJ_SITES) { j->stats.disabled = "site-limit"; return 0; }
    lj_site *s = &j->sites[j->count++];
    s->pc = pc;
    s->function = function;
    s->bad_pc = -1;
    return j->count;
}

void lj_finish(dvm_ctx *vm) {
    lj_state *j = vm->lj;
    dvm_prog *p = vm->prog;
    int owner = 0, n = p->num_instr - 1;
#ifdef DVM_EMBEDDED
    /* Operands in a shared program refer to the loader's zero register. */
    j->image_nullreg = &vm->mem->nullreg.i32;
#endif
#if !defined(__linux__) || !(defined(__x86_64__) || defined(__arm__) || defined(__aarch64__))
    if (j->opt.mode == LJ_AUTO) j->stats.disabled = "unsupported-cpu";
#endif
    if (n >= LJ_PCS || *j->pending) j->stats.disabled = "program-layout";
    if (vm->async_program
#ifndef DVM_EMBEDDED
        || vm->debug
#endif
    ) j->stats.disabled = "async-or-debug";
    if (j->stats.disabled) return;
    for (int pc = 0; pc < n; ++pc) {
        int op = p->instr[pc];
        for (int k = 0; k < MAX_ARGS; ++k) {
            dvm_operand *a = &p->operands[pc][k];
            if (a->base == &vm->mem->registers[EIP].i32 ||
                a->index == &vm->mem->registers[EIP].i32) j->explicit_pc = 1;
        }
        if (op == 49) { j->stats.disabled = "location"; return; }
        if (j->info[pc].function) {
            owner = site(j, pc, 1);
            if (!owner) return;
            lj_site *fn = &j->sites[owner-1];
            if (pc == p->start || j->info[pc].function == 2) fn->reason = "entry";
#ifdef DVM_EMBEDDED
            fn->reason = "embedded-loop-only";
#endif
        }
        j->owners[pc] = owner;
        if (owner) j->sites[owner-1].end = pc+1;
        if ((!lj_branch(op) && op != 23) || j->info[pc].kind[0] != SYMBOL) continue;
        int *key = p->operands[pc][0].base;
        int **slot = label_slot(j, key);
        if (!slot || *slot != key || (unsigned)*key >= (unsigned)n) {
            j->stats.disabled = "unresolved-branch";
            return;
        }
        j->info[pc].direct = 1;
        if (op != 23 && *key <= pc) {
            int id = j->loops[*key];
            if (!id) j->loops[*key] = id = site(j, *key, 0);
            if (!id) return;
            j->sites[id-1].end = pc+1;
        }
    }
}

static int reg_id(dvm_ctx *vm, int *key) {
    for (int i = 0; i < NReg; i++)
        if (key == &vm->mem->registers[i].i32) return i;
    return -1;
}

static int decode(dvm_ctx *vm, lj_region *r, int pc, int arg, lj_arg *a, int write) {
    dvm_operand *o = &vm->prog->operands[pc][arg];
    int origin = vm->lj->info[pc].kind[arg];
    a->memory = o->is_memref_or_dbgcol;
    a->base = a->index = -1;
    if (origin == REG) {
        a->base = reg_id(vm, o->base);
        if (a->base < 0 || a->base == EIP) return 0;
        r->used |= UINT64_C(1) << a->base;
    } else if (origin == IMM || (origin == SYMBOL && a->memory)) {
        a->immediate = 1;
        a->value = *o->base;
    } else return 0;
    if (a->memory) {
        a->disp = o->disp_or_dbgline;
#ifdef DVM_EMBEDDED
        const int *zero = vm->lj->image_nullreg;
#else
        const int *zero = &vm->mem->nullreg.i32;
#endif
        if (o->index != zero) {
            a->index = reg_id(vm, o->index);
            if (a->index < 0 || a->index == EIP) return 0;
            a->scale = o->scale_or_dbgfid;
            r->used |= UINT64_C(1) << a->index;
        }
        if (origin == SYMBOL) {
            unsigned off = (unsigned)a->value;
            if (a->disp || a->index >= 0 || (off & 3) || off >= MAX_MEMORY_SIZE) return 0;
            /* Unresolved symbols and the first global may both have value 0. */
            for (unsigned k=0; k<vm->lj->global_count; ++k)
                if (vm->lj->globals[k].symbol == o->base &&
                    vm->lj->globals[k].offset == a->value) { a->global = 1; break; }
            if (!a->global) return 0;
        } else if (a->base == EBP) {
            if (a->index >= 0 || a->disp > -4 || a->disp < -MAX_MEMORY_SIZE/4 ||
                (a->disp & 3)) return 0;
            if (-a->disp > r->locals) r->locals = -a->disp;
        } else if (a->immediate || a->base == ESP || a->disp < 0 || a->disp > 248 ||
                   (a->disp & 3) || (a->index >= 0 && (a->scale != 4 || a->disp)))
            return 0;
    } else if (write) {
        if (a->immediate || a->base == EBP || a->base == ESP) return 0;
        r->written |= UINT64_C(1) << a->base;
    }
    return 1;
}

static int prologue(dvm_ctx *vm, int pc) {
    dvm_prog *p = vm->prog;
    return p->instr[pc] == 3 && p->instr[pc+1] == 2 &&
        reg_id(vm, p->operands[pc][0].base) == EBP &&
        reg_id(vm, p->operands[pc+1][0].base) == ESP &&
        reg_id(vm, p->operands[pc+1][1].base) == EBP;
}

static int inside(lj_region *r, int pc) { return pc >= r->start && pc < r->end; }

/* Find the loop by walking predecessors from the latch. Linear layout can
   place an entire return path (including calls) between header and body. */
static void mark_loop(lj_region *r, unsigned char *live) {
    live[r->end-1-r->start] = 1;
    int changed;
    do {
        changed = 0;
        for (int i = r->end-r->start-2; i >= 0; --i) {
            lj_ins *x = r->ins+i;
            if (live[i] || x->op == 24 || x->op == 31) continue;
            if ((x->op != 22 && live[i+1]) ||
                (lj_branch(x->op) && inside(r,x->target) && live[x->target-r->start])) {
                live[i] = 1;
                changed = 1;
            }
        }
    } while (changed);
}

/* Dumlet also forms array addresses as mul 4, add base, load/store.
   The final byte offset alone cannot detect wrapping into a different
   allocation. Guard the arithmetic while the original operands are live.
   Stop at block boundaries and never propagate a proof through a join. */
static void check_offsets(lj_region *r) {
    unsigned char entry[LJ_INS] = {1};
    for (int i=0; i<r->end-r->start; ++i) {
        lj_ins *x = r->ins+i;
        if (lj_branch(x->op) && inside(r,x->target)) entry[x->target-r->start] = 1;
    }
    for (int i=1; i<r->end-r->start; ++i) {
        lj_ins *x = r->ins+i;
        lj_arg *mem = x->a.memory ? &x->a : &x->b;
        if (!mem->memory || mem->global || mem->base == EBP || mem->index >= 0 ||
            mem->disp || entry[i]) continue;
        int reg = mem->base;
        for (int k=i-1; k>=0; --k) {
            lj_ins *p = r->ins+k;
            if (p->op <= 0 || p->op == 23 || p->op == 31 || lj_branch(p->op) ||
                p->op == 7 || p->op == 8 || p->op == 14 || p->op == 15 || p->op == 41)
                break;
            if (!p->b.memory && p->b.base == reg) {
                if (p->op != 9 || p->a.memory) break;
                p->address_math = 1;
                mem->prechecked = 1;
                if (!p->a.immediate && k && !entry[k]) {
                    lj_ins *mul = p-1;
                    if (mul->op == 11 && mul->a.immediate && !mul->a.memory &&
                        mul->a.value == 4 && !mul->b.memory && mul->b.base == p->a.base)
                        mul->address_math = 1;
                }
                break;
            }
            if (entry[k]) break;
        }
    }
}

static int plain(lj_arg a) {
    return !a.immediate && !a.memory && a.base >= 0 && a.base != EBP && a.base != ESP;
}

/* A single entry, no alternate stack adjustment and no writes through
   unknown addresses. In particular a branch cannot repeat the reserve. */
static void analyze_frame(lj_region *r) {
    int n = r->end-r->start;
    lj_ins *ins = r->ins;
    if (!r->reserve || ins->op != 10 || ins->b.base != ESP) return;
    for (int k=1;k<n;k++) {
        lj_ins *i = ins+k;
        if ((lj_branch(i->op) && i->target == r->start) ||
            (i->b.memory && i->b.base != EBP) ||
            (i->a.memory && i->a.base != EBP)) return;
    }
    r->fixed = 1;
    int k = 1;
    unsigned long long saved = 0;
    for (;k<n && ins[k].op == 2 && ins[k].b.memory;k++) {
        lj_ins *s = ins+k;
        if (!plain(s->a) || k > 4) return;
        for (int h=1;h<k;h++)
            if (s->b.disp==ins[h].b.disp || s->a.base==ins[h].a.base) return;
        saved |= UINT64_C(1) << s->a.base;
    }
    if (k == 1 || k+3 >= n) return;
    lj_ins *mv = ins+k, *cmp = mv+1, *br = mv+2;
    if (mv->op!=2 || !plain(mv->a) || !plain(mv->b) ||
        !(saved & (UINT64_C(1)<<mv->b.base)) || mv->a.base==mv->b.base ||
        cmp->op!=21 || !cmp->a.immediate || cmp->a.memory || !plain(cmp->b) ||
        cmp->b.base!=mv->b.base || br->op<25 || br->op>30) return;
    int path = br->target-r->start;
    if (path<=k+3 || path+k+1>=n || ins[path].op!=2 ||
        !plain(ins[path].a) || !plain(ins[path].b) ||
        (saved & (UINT64_C(1)<<ins[path].b.base))) return;
    /* No jump can bypass a save, or enter the short return midway. */
    for (int j=0;j<n;j++) {
        if (!lj_branch(ins[j].op) || j==k+2) continue;
        int t=ins[j].target-r->start;
        if (t<=k+2 || (t>=path && t<=path+k+1)) return;
    }
    for (int h=1;h<k;h++) {
        lj_ins *load = ins+path+h, *store = ins+k-h;
        if (load->op!=2 || !load->a.memory || !plain(load->b) ||
            load->a.disp!=store->b.disp || load->b.base!=store->a.base) return;
    }
    if (ins[path+k].op!=31 || ins[path+k+1].op!=-1) return;
    r->saves = k-1;
    r->arg = mv->a.base;
    r->copy = mv->b.base;
    r->result = ins[path].b.base;
    r->value = ins[path].a.base == r->copy ? r->arg : ins[path].a.base;
    r->limit = cmp->a.value;
    r->condition = br->op;
    r->leaf = path;
}

const char *lj_verify(dvm_ctx *vm, lj_site *s, lj_region *r) {
    lj_state *j = vm->lj;
    dvm_prog *p = vm->prog;
    int n = p->num_instr-1, blocks = 1, exits = 0;
    unsigned char live[LJ_INS] = {0};
    s->bad_pc = s->pc;
    if (s->pc < 0 || s->end > n || s->end <= s->pc || s->end-s->pc > LJ_INS)
        return "region-size";
    r->start = s->pc;
    r->end = s->end;
    if (s->function) {
        if (s->end-s->pc < 4 || !prologue(vm,s->pc)) return "prologue";
        r->start += 2;
    }
    for (int pc = r->start; pc < r->end; ++pc) {
        if (j->owners[pc] != j->owners[s->pc]) return "cross-function";
        lj_ins *x = r->ins + (pc-r->start);
        x->op = p->instr[pc];
        x->target = j->info[pc].direct ? *p->operands[pc][0].base : -1;
    }
    if (s->function) memset(live, 1, sizeof live);
#ifdef LJ_TRACE_EXPERIMENT
    else if (j->recording == s) {
        /* Distinguish paths that can return to the header from ordinary
           loop completion. An expected exit must not retire the trace. */
        unsigned char loop[LJ_INS] = {0};
        mark_loop(r,loop);
        for (int i = 0; i < r->end-r->start; ++i) {
            live[i] = j->path[i];
            if (!live[i] && loop[i]) r->ins[i].op = -2;
        }
    }
#endif
    else mark_loop(r, live);
    if (!live[0]) return "no-backedge";
    for (int pc = 0; pc < n; ++pc) {
        if (!j->info[pc].direct) continue;
        int dest = *p->operands[pc][0].base;
        if (s->function && dest >= s->pc && dest < r->start &&
            (dest != s->pc || p->instr[pc] != 23)) return "prologue-target";
#ifdef LJ_TRACE_EXPERIMENT
        if (s == j->recording) continue;
#endif
        if (inside(r,dest) && live[dest-r->start] && (s->function || dest != r->start) &&
            (!inside(r,pc) || !live[pc-r->start])) return "multiple-entries";
    }
    for (int pc = r->start; pc < r->end; ++pc) {
        lj_ins *x = &r->ins[pc-r->start];
        s->bad_pc = pc;
        if (!live[pc-r->start]) {
            if (x->op != -2) x->op = -1;
            continue;
        }
        int full = x->op, op = full & 255;
        if (lj_branch(full)) {
            if (x->target < 0) return "indirect-branch";
#ifdef LJ_TRACE_EXPERIMENT
            if (j->recording == s && full != 22) {
                int edge = j->path[pc-r->start];
                if (edge < 2) return "trace-edge";
                x->direction = edge == 3 ? 1 : -1;
            }
#endif
            if (!inside(r,x->target) || !live[x->target-r->start]) {
                if (s->function) return "branch-range";
                ++exits;
            }
            blocks += 2;
            if (full != 22) r->used |= UINT64_C(1) << LJ_FLAGS;
#if !defined(DVM_EMBEDDED) && (defined(__x86_64__) || defined(__aarch64__) || defined(__arm__))
        } else if (full == 23 && s->function && x->target == s->pc) {
            /* A pure direct self-call is a backedge with a DVM stack
               transition. Other calls, including mutual recursion, exit. */
            if (r->recursive == 4) return "call-limit";
            r->call[r->recursive].pc = pc;
            r->call[r->recursive++].next = pc+1;
            r->written |= (UINT64_C(1)<<ESP) | (UINT64_C(1)<<EBP);
            ++blocks;
#endif
        } else if (full == 31 && s->function && pc+1 < r->end && p->instr[pc+1] == 24) {
            ++exits;
            x->op = 31;
        } else if (full == 24 && pc > r->start && p->instr[pc-1] == 31) {
            x->op = -1;
        } else if (full == 0) {
            continue;
        } else if (op == 2 || (op >= 7 && op <= 21) || (op >= 36 && op <= 42) ||
                   op == 47 || op == 48) {
            int unary = op == 7 || op == 8 || op == 14 || op == 15 || op == 41;
            int compare = op == 21 || op == 42;
            int store = !compare && op != 13;
            int reserve = s->function && pc == r->start && full == 10 &&
                j->info[pc].kind[0] == IMM && reg_id(vm,p->operands[pc][1].base) == ESP;
            if (!decode(vm,r,pc,0,&x->a,unary) ||
                (!unary && !decode(vm,r,pc,1,&x->b,store && !reserve))) return "operand";
            if (reserve) {
                if ((unsigned)x->a.value > MAX_MEMORY_SIZE/4) return "stack-size";
                r->reserve = x->a.value;
                r->written |= UINT64_C(1) << ESP;
            }
            if (!unary && x->b.immediate && !x->b.memory) return "constant-destination";
            int mode = x->a.memory ? (x->b.memory ? 4 : 2) : x->b.memory;
            if (full != op + mode*256) return "address-mode";
            if (compare) r->written |= UINT64_C(1) << LJ_FLAGS;
            if (op == 13) r->written |= UINT64_C(1) << LJ_REM;
            if (op == 14) r->used |= UINT64_C(1) << LJ_REM;
            x->op = op;
        } else return op == 23 ? "call" : "opcode";
        if (blocks > LJ_BLOCKS || exits > LJ_EXITS) return "cfg-limit";
    }
    if (s->function && r->locals > r->reserve) return "stack-frame";
    if (s->function && !exits) return "missing-return";
    check_offsets(r);
    if (r->recursive) analyze_frame(r);
    r->used |= r->written;
    s->bad_pc = -1;
    return NULL;
}
