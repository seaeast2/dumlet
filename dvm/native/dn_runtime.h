#ifndef DUMLET_DN_RUNTIME_H
#define DUMLET_DN_RUNTIME_H
/* Private implementation included once by the generated C11 translation unit.
 * The host includes only dumlet_program.h. */
#include "dumlet_program.h"
#include "dn_memory.h"
#include <float.h>
#include <stdio.h>

_Static_assert(DN_ABI_VERSION == 2, "incompatible Dumlet runtime");
_Static_assert(sizeof(float) == 4 && FLT_RADIX == 2 && FLT_MANT_DIG == 24 && FLT_MAX_EXP == 128,
               "Dumlet requires binary32 float");
#if DN_ASYNC && !defined(DUMLET_NATIVE_CONTEXT_ONLY)
#include "../dumlet_native.h"
#define DN_COMPAT 1
static dn_instance *dn_default;
#else
#define DN_COMPAT 0
#endif

struct dn_instance {
    dn_config cfg;
    dn_error error;
    dn_stats stats;
    dn_memory mem;
    uint32_t data[DN_DATA_COUNT + 1];
    dn_callback calls[DN_BINDINGS + 1];
    uint32_t remaining, depth, bytes;
    int running, finished, destroy;
#if DN_ASYNC
    da_pool *pool;
#endif
};
static uint32_t dn_entry(dn_instance *);
static int dn_setup(dn_instance *);

static void dn_copy_message(char *out, size_t size, const char *text) {
    size_t n = strlen(text);
    if (n >= size) n = size - 1;
    memcpy(out, text, n);
    out[n] = 0;
}

static uint32_t dn_fail(dn_instance *c, int code, const char *text) {
    if (!c->error.code) {
        c->error.code = code;
        dn_copy_message(c->error.message, sizeof c->error.message, text);
    }
    return 0;
}
static inline int dn_failed(const dn_instance *c) {
    return c->error.code || c->mem.error;
}
static void dn_site(dn_instance *c, const char *file, uint32_t line, uint32_t column) {
    if (c->mem.error) dn_fail(c, DN_MEMORY, c->mem.error);
    if (!c->error.line) {
        c->error.line = line;
        c->error.column = column;
        dn_copy_message(c->error.file, sizeof c->error.file, file);
    }
}

/* The optimized call convention passes frame counters by value. Siblings
 * inherit the same parent counters, even when one exits through a trap. */
static inline int dn_frame(dn_instance *c, uint32_t depth, uint32_t used, uint32_t frame) {
    if (depth >= c->cfg.max_depth) return dn_fail(c, DN_DEPTH, "call depth limit");
    if (frame > c->cfg.frame_bytes - used) return dn_fail(c, DN_FRAME, "frame byte limit");
    ++depth;
    used += frame;
    if (c->stats.peak_depth < depth) c->stats.peak_depth = depth;
    if (c->stats.peak_frame_bytes < used) c->stats.peak_frame_bytes = used;
    return 1;
}
static inline int dn_enter(dn_instance *c, uint32_t frame) {
    if (!dn_frame(c,c->depth,c->bytes,frame)) return 0;
    ++c->depth;
    c->bytes += frame;
    return 1;
}

/* Fused array access. The direct path requires a live, writable, unshaped
 * array base with a complete four-byte word. Keep the full shape checks for
 * row views, nulls, negative indices and all other cases. */
static inline unsigned char *dn_element(dn_memory *m, uint32_t p, uint32_t index,
                                        uint32_t stride, uint32_t dimension) {
    dn_block *b = m->last;
    if (b && b->base == p && b->kind == DN_M_HEAP && !b->tables && !b->shape &&
        !b->readonly && !dimension && stride == 4 && index < b->size / 4)
        return b->data + (p - b->start) + index * 4;
    uint32_t delta = dn_array_index(m,p,(int32_t)index,(int32_t)stride,dimension);
    if (m->error) return NULL;
    uint32_t q = dn_ptr(m,p,(int32_t)delta);
    return m->error ? NULL : dn_bytes(m,q,4,1);
}
static inline uint32_t dn_word(float f) { uint32_t u; memcpy(&u,&f,4); return u; }
static inline float dn_float(uint32_t u) { float f; memcpy(&f,&u,4); return f; }
static inline uint32_t dn_to_int(dn_instance *c, float f) {
    if (!(f >= -2147483648.0f && f < 2147483648.0f))
        return dn_fail(c, DN_NUMBER, "invalid scalar operation: float to int");
    return (uint32_t)(int32_t)f;
}
static inline uint32_t dn_div(dn_instance *c, int32_t a, int32_t b, int mod) {
    if (!b || (a == INT32_MIN && b == -1))
        return dn_fail(c, DN_NUMBER, "invalid scalar operation: integer division");
    return (uint32_t)(mod ? a % b : a / b);
}
static inline uint32_t dn_shift(dn_instance *c, uint32_t a, uint32_t n, int right) {
    if (n >= 32) return dn_fail(c, DN_NUMBER, "invalid scalar operation: shift count");
    if (!right) return a << n;
    return a >> 31 ? ~(~a >> n) : a >> n;
}
static inline void dn_init_word(dn_memory *m, uint32_t p, uint32_t value) {
    unsigned char *dst = dn_bytes(m, p, 4, 2);
    if (dst) dn_write32(dst, value);
}
static inline void dn_init_literal(dn_memory *m, uint32_t p, const unsigned char *bytes, uint32_t n) {
    unsigned char *dst = dn_bytes(m, p, n + 1, 2);
    if (dst) {
        memcpy(dst, bytes, n + 1);
        dn_literal(m, p, n);
    }
}

#if DN_BINDINGS
/* Resolve by name and exact type before any guest code runs. Keep only the
 * callback pointer. The binding array and names may be freed after create. */
static int dn_bind(dn_instance *c, unsigned index, const char *name, const char *sig) {
    for (size_t i = 0; i < c->cfg.binding_count; ++i) {
        const dn_binding *b = c->cfg.bindings+i;
        if (!b->name || strcmp(name,b->name)) continue;
        if (c->calls[index]) return dn_fail(c, DN_CALL, "duplicate native binding");
        if (!b->signature || strcmp(sig,b->signature) || !b->call)
            return dn_fail(c, DN_CALL, "native binding signature mismatch");
        c->calls[index] = b->call;
    }
    if (!c->calls[index]) return dn_fail(c, DN_CALL, "missing native binding");
    return 1;
}
static uint32_t dn_host(dn_instance *c, unsigned index, const char *signature, const uint32_t *args) {
    dn_value values[DN_MAX_ARGS + 1] = {{0}}, result = {0};
    size_t n = 0;
    for (const char *type = signature+1; *type; ++type, ++n) {
        if (*type == 's') {
            values[n].bytes = dn_text(&c->mem,args[n]);
            values[n].length = strlen(values[n].bytes);
        } else if (*type == 'b') {
            uint32_t size = dn_span_size(&c->mem,args[n]);
            values[n].bytes = (const char *)dn_bytes(&c->mem,args[n],size,0);
            values[n].length = size;
        } else values[n].bits = args[n];
        if (dn_failed(c)) return 0;
    }
    if (c->calls[index](c->cfg.user,values,n,&result) != 1)
        return dn_fail(c, DN_CALL, "native callback failed");
    if (dn_failed(c)) return 0;
    return *signature == 's' ? dn_copy_text(&c->mem,result.bytes,result.length) : result.bits;
}
#endif

#if DN_PRINTF
#include "dn_output.h"
#endif

#if DN_ASYNC
/* Monotonic across all live and destroyed instances of this linked module.
 * Like the scheduler, creation and calls are serialized by the host. */
static uint32_t dn_generation;
static void dn_trace_event(void *user, uint64_t frame, uint64_t ms, const char *event,
                           uint32_t handle, uint32_t kind, uint32_t pc) {
    dn_instance *c = user;
    if (dn_failed(c)) return;
    uint32_t id = event[0]=='c' ? 1 : event[0]=='r' ? 2 : event[0]=='w' ? 3 : 4;
#if DN_COMPAT
    if (c == dn_default) { dumlet_trace(frame,ms,id,handle,kind,pc); return; }
#endif
    if (c->cfg.trace) c->cfg.trace(c->cfg.user,frame,ms,id,handle,kind,pc);
}
static inline uint32_t dn_task(dn_instance *c, uint32_t op, uint32_t a, uint32_t b, uint32_t d) {
    uint32_t value = da_invoke(c->pool,op,a,b,d);
    const char *error = da_error(c->pool);
    if (error) dn_fail(c,DN_TASK,error);
    return value;
}
static int dn_scheduler(dn_instance *c) {
    da_limits limits = c->cfg.tasks;
#ifndef DUMLET_TASK_LIMIT
#define DUMLET_TASK_LIMIT 65535u
#endif
    if (!limits.tasks) limits.tasks = DUMLET_TASK_LIMIT;
    if (!limits.bytes) limits.bytes = 16u << 20;
    if (!limits.waiters) limits.waiters = limits.tasks;
    if (!limits.events) limits.events = limits.tasks < 4096 ? limits.tasks : 4096;
    if (dn_generation == UINT32_MAX) return dn_fail(c,DN_TASK,"scheduler generation exhausted");
    c->pool = da_new(++dn_generation,&limits);
    if (!c->pool) return dn_fail(c,DN_TASK,"scheduler creation failed");
#ifdef DUMLET_FIXED_POOL
    if (!da_reserve(c->pool,DN_MAX_FIELDS)) return dn_fail(c,DN_TASK,"scheduler reserve failed");
#endif
    da_set_resource(c->pool,dn_resource,&c->mem);
    da_set_trace(c->pool,dn_trace_event,c);
    return 1;
}
#endif

void dn_destroy(dn_instance *c) {
    if (!c) return;
    if (c->running) {
        c->destroy = 1;
        dn_fail(c,DN_STATE,"destroyed during callback");
        return;
    }
#if DN_COMPAT
    if (c == dn_default) dn_default = NULL;
#endif
#if DN_ASYNC
    da_free(c->pool);
#endif
    dn_mem_destroy(&c->mem);
    free(c);
}

int dn_create(const dn_config *cfg, dn_instance **out, dn_error *error) {
    if (error) memset(error,0,sizeof *error);
    if (out) *out = NULL;
    if (!out || (cfg && ((cfg->size && cfg->size != sizeof *cfg) ||
                         (cfg->version && cfg->version != DN_ABI_VERSION) ||
                         (cfg->binding_count && !cfg->bindings)))) {
        if (error) {
            error->code = DN_ARGUMENT;
            dn_copy_message(error->message,sizeof error->message,"invalid Native C configuration");
        }
        return -1;
    }
    dn_instance *c = calloc(1,sizeof *c);
    if (!c) {
        if (error) {
            error->code = DN_MEMORY;
            dn_copy_message(error->message,sizeof error->message,"instance allocation failed");
        }
        return -1;
    }
    if (cfg) c->cfg = *cfg;
    if (!c->cfg.budget) c->cfg.budget = 1000000;
    if (!c->cfg.max_depth) c->cfg.max_depth = 512;
    if (!c->cfg.frame_bytes) c->cfg.frame_bytes = 1u << 20;
    if (!c->cfg.heap_bytes) c->cfg.heap_bytes = 16u << 20;
    dn_mem_init(&c->mem,c->cfg.heap_bytes,DN_ARC);
    if (c->cfg.binding_count != DN_BINDINGS) dn_fail(c,DN_CALL,"native binding count mismatch");
    else if (!dn_setup(c)) dn_site(c,"",0,0);
#if DN_ASYNC
    if (!dn_failed(c)) dn_scheduler(c);
#endif
    if (dn_failed(c)) {
        if (error) *error = c->error;
        dn_destroy(c);
        return -1;
    }
    c->cfg.bindings = NULL;
    *out = c;
    return 1;
}

int dn_last_error(const dn_instance *c, dn_error *out) {
    if (!c || !out) return -1;
    *out = c->error;
    return out->code != 0;
}
dn_stats dn_inspect(const dn_instance *c) {
    dn_stats stats = {0};
    if (!c) return stats;
    stats = c->stats;
    stats.live_blocks = c->mem.live_blocks;
    stats.live_bytes = c->mem.live_bytes;
    stats.peak_bytes = c->mem.peak_bytes;
    stats.allocations = c->mem.allocations;
    stats.frees = c->mem.frees;
#if DN_ASYNC
    if (c->pool) stats.tasks = da_inspect(c->pool);
#endif
    return stats;
}
static int dn_start(dn_instance *c) {
    if (!c || c->running || c->finished || dn_failed(c)) return 0;
    c->running = 1;
    c->remaining = c->cfg.budget;
    return 1;
}
static int dn_finish(dn_instance *c, int status) {
    c->running = 0;
    c->stats.blocks = c->cfg.budget - c->remaining;
    if (c->destroy) { dn_destroy(c); return -1; }
    if (dn_failed(c)) { dn_site(c,"",0,0); return -1; }
    return status;
}
int dn_run(dn_instance *c, int32_t *result) {
    if (DN_ASYNC || !result || !dn_start(c)) return -1;
    uint32_t value = dn_entry(c);
    if (!dn_failed(c)) *result = (int32_t)value;
    return dn_finish(c,1);
}
int dn_tick(dn_instance *c, uint64_t frame, uint64_t ms) {
#if DN_ASYNC
    if (!dn_start(c)) return -1;
    if (!da_begin(c->pool,frame,ms)) dn_fail(c,DN_TASK,"invalid tick or clock");
    if (!dn_failed(c)) dn_entry(c);
    int status = dn_failed(c) ? -1 : da_end(c->pool);
    if (status < 0 && da_error(c->pool)) dn_fail(c,DN_TASK,da_error(c->pool));
    c->finished = status != 0;
    return dn_finish(c,status);
#else
    (void)c; (void)frame; (void)ms;
    return -1;
#endif
}
uint64_t dn_request(dn_instance *c, uint32_t key) {
#if DN_ASYNC
    da_token t;
    if (c && !c->running && !c->finished && !dn_failed(c) &&
        da_request(c->pool,key,&t) && t.request <= UINT32_MAX)
        return (t.instance << 32) | t.request;
#else
    (void)c; (void)key;
#endif
    return 0;
}
int dn_post_event(dn_instance *c, uint64_t token, int success, uint32_t value) {
#if DN_ASYNC
    if (!c || c->running || c->finished || dn_failed(c)) return 0;
    da_token t = {token >> 32, (uint32_t)token};
    int status = da_post(c->pool,t,success,value);
    if (status < 0) dn_fail(c,DN_TASK,da_error(c->pool));
    return status;
#else
    (void)c; (void)token; (void)success; (void)value;
    return 0;
#endif
}
#if DN_COMPAT
int dumlet_init(void) { return !dn_default && dn_create(NULL,&dn_default,NULL) == 1; }
int dumlet_tick(uint64_t f,uint64_t ms) { return dn_tick(dn_default,f,ms); }
uint64_t dumlet_request(uint32_t key) { return dn_request(dn_default,key); }
int dumlet_post_event(uint64_t token,int ok,uint32_t value) { return dn_post_event(dn_default,token,ok,value); }
const char *dumlet_error(void) { return dn_default ? dn_default->error.message : "missing scheduler"; }
da_stats dumlet_stats(void) { return dn_inspect(dn_default).tasks; }
void dumlet_destroy(void) { dn_destroy(dn_default); }
#endif
#endif
