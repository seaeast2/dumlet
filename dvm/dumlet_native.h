#ifndef DUMLET_NATIVE_H
#define DUMLET_NATIVE_H
#include "dvm_task.h"
#ifdef __cplusplus
extern "C" {
#endif

/* One active program per linked translation unit or WebAssembly instance.
 * 0 = pending, 1 = done, -1 = error. Clocks are unsigned 64-bit integers. */
int dumlet_init(void);
int dumlet_tick(uint64_t frame, uint64_t ms);
uint64_t dumlet_request(uint32_t key);
int dumlet_post_event(uint64_t token, int success, uint32_t value);
const char *dumlet_error(void);
void dumlet_destroy(void);
da_stats dumlet_stats(void);
void dumlet_output(int32_t value);
void dumlet_trace(uint64_t frame, uint64_t ms, uint32_t event,
                  uint32_t task, uint32_t kind, uint32_t pc);
#ifdef __cplusplus
}
#endif
#endif
