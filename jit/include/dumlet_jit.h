#ifndef DUMLET_JIT_H
#define DUMLET_JIT_H

#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Trusted local source only. The standalone VM uses process-global FFI.
 * One live session per process, called serially by its creating thread. */
typedef struct dj_session dj_session;
typedef struct {
    uint64_t generation, runs, hits, attempts, compiled, live_modules;
    uint64_t code_bytes, ir_bytes, allocations, frees;
} dj_stats;

dj_session *dj_create(void);
/* Options and input paths, excluding argv[0]. A load discards the old generation.
 * Load and run return 1 on success, 0 on failure. Failure never writes *result. */
/* Optional per-run history. Enable before load. Disabled by default. */
int dj_trace(dj_session *, int enabled);
int dj_load(dj_session *, int argc, const char *const *argv);
int dj_run(dj_session *, int32_t *result);
int dj_get_stats(const dj_session *, dj_stats *);
const char *dj_error(const dj_session *);
/* Stop the worker, detach, retire compiled code and optionally emit the trace.
 * Call before a reload when a report of this generation is needed. */
int dj_finish(dj_session *, const char *json_path);
void dj_destroy(dj_session *);

#ifdef __cplusplus
}
#endif
#endif
