#ifndef DVM_JIT_BRIDGE_H
#define DVM_JIT_BRIDGE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
#ifndef DVM_H_
typedef struct dvm_ctx dvm_ctx;
#endif

/* Internal trusted compiler / DVM interface. All PCs are instruction indices,
 * not byte offsets. A table is bound to exactly one VM load. */
typedef struct {
    const char *name;
    int entry, end;                 /* half-open interval */
} dvm_jit_function;
typedef struct {
    int pc, target;
} dvm_jit_site;

enum {
    DVM_JIT_HIT = 1, DVM_JIT_MISS = 0,
    DVM_JIT_NUMERIC = -1, DVM_JIT_LIMIT = -2, DVM_JIT_MEMORY = -3,
    DVM_JIT_ERROR = -4, DVM_JIT_BIND = -5, DVM_JIT_LOAD = -6
};
typedef int (*dvm_jit_callback)(void *user, int pc, int target, uint32_t arg, uint32_t *result);
typedef struct {
    void *user;
    dvm_jit_callback invoke;        /* NULL to count without invoking native code */
    uint64_t calls, backedges;      /* zero disables that threshold */
    uint64_t budget;                /* zero for unlimited, reset on each run */
    uint32_t depth;                 /* max call depth excluding main */
    int fail_alloc;                 /* test-only native allocation failure */
} dvm_jit_config;
typedef struct {
    uint64_t entries, completed;    /* interpreted direct calls including recursion */
    uint64_t backedges;             /* saturated at configured threshold */
    uint64_t hits, misses;          /* outer direct calls */
    int hot;                        /* set only on return from outer call */
} dvm_jit_stats;

dvm_ctx *dvm_jit_create(int arc, int debug);
int dvm_jit_load(dvm_ctx *, const char *bytes, size_t len, const char *name);
int dvm_jit_configure(dvm_ctx *, const dvm_jit_config *);
int dvm_jit_async(const dvm_ctx *);
int dvm_jit_debug(const dvm_ctx *);
uint32_t dvm_jit_depth_remaining(const dvm_ctx *);
int dvm_jit_bind(dvm_ctx *, const dvm_jit_function *fn, size_t nf,
                 const dvm_jit_site *sites, size_t ns, const dvm_jit_config *config);
void dvm_jit_unbind(dvm_ctx *);
int dvm_jit_run(dvm_ctx *, uint32_t *out);
void dvm_jit_destroy(dvm_ctx *);
const dvm_jit_stats *dvm_jit_get(const dvm_ctx *, int entry);
int dvm_jit_error(const dvm_ctx *);
int dvm_jit_error_pc(const dvm_ctx *);
int dvm_jit_pc(const dvm_ctx *);
uint64_t dvm_jit_remaining(const dvm_ctx *);
void dvm_jit_set_remaining(dvm_ctx *, uint64_t value);

/* Called from a native entry with the current dvm_ctx as user. */
uint32_t dvm_jit_allocate(void *user, uint32_t bytes, uint32_t **host_out);
void dvm_jit_release(void *user, uint32_t address);
uint64_t dvm_jit_allocations(const dvm_ctx *);
uint64_t dvm_jit_frees(const dvm_ctx *);

#ifdef __cplusplus
}
#endif
#endif
