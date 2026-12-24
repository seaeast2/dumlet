#ifndef DVM_TASK_H
#define DVM_TASK_H
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

/* da_v1(op, a, b, c) -> i32. Arguments are opaque words, never host pointers. */
enum { DA_FFI_SLOT = 18 };
enum da_op {
    DA_START = 1, DA_CREATE, DA_PUBLISH, DA_READ, DA_WRITE, DA_BIND,
    DA_DELAY, DA_TAKE, DA_KIND, DA_PC, DA_AWAIT, DA_RESULT, DA_FINISH,
    DA_RELEASE, DA_RETAIN, DA_INVALID, DA_EVENT, DA_CANCEL, DA_IDLE, DA_STRING, DA_OBJECT, DA_LOCAL_STRING, DA_LOCAL_OBJECT
};
typedef struct da_pool da_pool;
typedef struct { uint32_t tasks, bytes, waiters, events; } da_limits;
typedef struct { uint32_t tasks, frames, bytes, waiters, pending, peak_tasks, peak_bytes,
    ready, peak_ready, created, completed, reserved_bytes; } da_stats;
typedef struct { uint64_t instance, request; } da_token;
typedef void (*da_trace)(void*, uint64_t, uint64_t, const char*, uint32_t, uint32_t, uint32_t);

da_pool *da_new(uint64_t instance, const da_limits *limits);
int da_reserve(da_pool *, uint32_t fields_per_slot);
void da_free(da_pool *);
typedef void (*da_resource)(void*, int kind, uint32_t value, int retain);
void da_set_resource(da_pool *, da_resource, void *);
void da_set_trace(da_pool *, da_trace, void *);
da_stats da_inspect(const da_pool *);
const char *da_error(const da_pool *);
uint32_t da_current(const da_pool *);
int da_snapshot(const da_pool *, uint32_t h, uint32_t *kind, uint32_t *pc, uint32_t index, uint32_t *value);
uint32_t da_invoke(da_pool *, int op, uint32_t a, uint32_t b, uint32_t c);
int da_begin(da_pool *, uint64_t frame, uint64_t ms);
int da_has_events(const da_pool *);
int da_end(da_pool *); /* -1 failure, 0 waiting, 1 quiescent */
int da_request(const da_pool *, uint32_t key, da_token *);
int da_post(da_pool *, da_token, int success, uint32_t result);
#ifdef __cplusplus
}
#endif
#endif
