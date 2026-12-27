#ifndef DVM_LIGHTJIT_H
#define DVM_LIGHTJIT_H
#include <stdint.h>
#include <stdio.h>
#ifdef __cplusplus
extern "C" {
#endif
struct dvm_ctx;
enum { LJ_OFF, LJ_PROFILE, LJ_AUTO };
typedef struct {
    uint32_t mode, calls, backedges, code_kib, memory_kib, deferred;
} lj_options;
typedef struct {
    uint64_t generation, hits, evictions, peak_bytes, code_bytes, live_pages;
    const char *disabled;
} lj_stats;

lj_options lj_defaults(void);
/* Configure before loading. A resource failure always permits interpretation. */
int lj_configure(struct dvm_ctx *, const lj_options *);
lj_stats lj_read(const struct dvm_ctx *);
void lj_report(const struct dvm_ctx *, FILE *);
int lj_poll(struct dvm_ctx *); /* deferred mode: process at most one request */
#ifdef __cplusplus
}
#endif
#endif
