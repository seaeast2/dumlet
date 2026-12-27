#ifndef LJ_INTERNAL_H
#define LJ_INTERNAL_H
#include "dvm.h"
#include "lightjit.h"
#include <stddef.h>

enum { LJ_PCS = 32768, LJ_LABELS = 8192, LJ_SITES = 512,
       LJ_INS = 256, LJ_BLOCKS = 32, LJ_EXITS = 16, LJ_BYTES = 65536 };
/* A byte entry is nonzero only at the start of a complete live word.
   Larger programs can still run, with uncovered accesses interpreted. */
enum { LJ_WINDOW = 128 * 1024, LJ_GLOBALS = 1024 };
enum { NONE, REG, IMM, SYMBOL, EXTERNAL };
enum { LJ_EXIT, LJ_GUARD, LJ_YIELD };
enum { LJ_FLAGS = NReg, LJ_REM, LJ_SLOTS };

typedef struct {
    dvm_reg_u *regs;
    unsigned char *memory;
    int32_t flags, remainder;
    uint32_t size, next_pc, fuel, root_bp;
    const unsigned char *span;
    uint32_t stack_floor;
#ifdef LJ_REC_AUDIT
    unsigned calls[4], returns[4], depth, deepest, shortcuts, leaves;
    int stop_pc, stop_depth;
#endif
} lj_frame;
typedef uint32_t (*lj_entry)(lj_frame *);

typedef struct {
    int32_t base, index, scale, disp, value;
    unsigned immediate, memory, global, prechecked;
} lj_arg;
typedef struct {
    int op, target, direction, address_math;
    lj_arg a, b;
} lj_ins;
typedef struct {
    int start, end, recursive, locals, reserve;
    struct { int pc, next; } call[4];
    /* Fixed-size frames. A leaf saves registers, tests a copied argument,
       returns a register and restores exactly the incoming registers. */
    int fixed, saves, leaf, arg, copy, result, value, condition, limit;
    lj_ins ins[LJ_INS];
    uint64_t used, written;
    int pos[LJ_INS + 1], pass, length, error;
    unsigned char code[LJ_BYTES];
} lj_region;

typedef struct {
    int pc, end, locals, bad_pc, reserve;
    uint32_t calls, backedges, attempts, compiled, guard_exits;
    uint64_t hits, compile_ns, stamp;
    int function, queued, verified, active;
#ifdef LJ_TRACE_EXPERIMENT
    unsigned cooldown, misses;
#endif
    const char *reason;
    void *page;
    unsigned bytes, mapped;
} lj_site;

typedef struct lj_state {
#ifdef LJ_REC_AUDIT
    int stop_pc, stop_depth;
#endif
    lj_options opt;
    lj_stats stats;
    struct { unsigned char kind[2], direct, function; } info[LJ_PCS];
    int *labels[LJ_LABELS];
    char pending[NString];
    int declared, count, explicit_pc;
    lj_site sites[LJ_SITES];
    uint16_t owners[LJ_PCS];
    uint16_t loops[LJ_PCS];
    uint64_t clock;
    unsigned page_size;
    unsigned char span[LJ_WINDOW];
    unsigned global_count;
    struct { const int *symbol; int offset; } globals[LJ_GLOBALS];
#ifdef DVM_EMBEDDED
    const int *image_nullreg;
#endif
#ifdef LJ_TRACE_EXPERIMENT
    lj_site *recording;
    int previous;
    unsigned char path[LJ_INS];
#endif
} lj_state;
static inline int lj_branch(int op) {
    return op == 22 || (op >= 25 && op <= 30) || op == 34 || op == 35 ||
           (op >= 43 && op <= 46);
}
#ifdef DVM_EMBEDDED
/* The embedded loader creates a fresh image for every program. */
static inline void lj_clear_memory(dvm_ctx *vm) { (void)vm; }
#else
void lj_clear_memory(dvm_ctx *);
#endif
static inline void lj_profile_call(lj_state *j, int pc, int target) {
    if (!j->info[pc].direct || !j->info[target].function) return;
    lj_site *s = j->sites + (j->owners[target]-1);
    if (s->calls != UINT32_MAX) ++s->calls;
}
static inline void lj_profile_edge(lj_state *j, int pc, int target) {
    if (!j->info[pc].direct) return;
    int id = j->loops[target];
    if (id && j->sites[id-1].backedges != UINT32_MAX) ++j->sites[id-1].backedges;
}
void lj_profile_finish(dvm_ctx *);
void lj_reset(dvm_ctx *);
void lj_dispose(dvm_ctx *);
void lj_declare(dvm_ctx *, const char *);
void lj_label(dvm_ctx *, const char *);
void lj_origin(dvm_ctx *, int, int);
void lj_finish(dvm_ctx *);
int lj_call(dvm_ctx *, int, int);
void lj_edge(dvm_ctx *, int, int);
#ifdef LJ_TRACE_EXPERIMENT
#if !defined(DVM_DISABLE_PAIRS) || !defined(__x86_64__) || defined(DVM_EMBEDDED)
#error Trace experiment requires an unpaired x86-64 standalone build
#endif
void lj_record(dvm_ctx *, int);
#endif
const char *lj_verify(dvm_ctx *, lj_site *, lj_region *);
const char *lj_emit(lj_region *);
const char *lj_publish(lj_state *, lj_site *, lj_region *);
void lj_drop(lj_state *, lj_site *);
uint64_t lj_now(void);
#ifdef DVM_EMBEDDED
unsigned lj_available(void);
void lj_charge(unsigned);
#endif
#endif
