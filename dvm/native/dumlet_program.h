#ifndef DUMLET_PROGRAM_H
#define DUMLET_PROGRAM_H
#include <stddef.h>
#include <stdint.h>
#include "../dvm_task.h"
#ifdef __cplusplus
extern "C" {
#endif

#define DN_ABI_VERSION 2
typedef struct dn_instance dn_instance;
typedef struct dn_error {
    int code;
    uint32_t line, column;
    char file[256], message[256];
} dn_error;

enum dn_error_code {
    DN_OK, DN_ARGUMENT, DN_STATE, DN_LIMIT, DN_DEPTH, DN_FRAME,
    DN_MEMORY, DN_NUMBER, DN_CALL, DN_OUTPUT, DN_TASK, DN_TYPE
};

/* A signature is the return kind followed by the argument kinds:
 * v = void, i = int/bool, f = float bits, s = UTF-8 string, b = byte span.
 * String and buffer arguments are borrowed only for the duration of the call.
 * The host keeps any returned bytes valid until the runtime copies them.
 * Return 1 on success. No host pointer is ever a Dumlet value. */
typedef struct dn_value {
    uint32_t bits;
    const char *bytes;
    size_t length;
} dn_value;
typedef int (*dn_callback)(void *, const dn_value *, size_t, dn_value *);
typedef struct dn_binding {
    const char *name, *signature;
    dn_callback call;
} dn_binding;
typedef void (*dn_output)(void *, const char *, size_t);
typedef void (*dn_trace)(void *, uint64_t, uint64_t, uint32_t, uint32_t, uint32_t, uint32_t);

typedef struct dn_config {
    /* Zero requests defaults. Nonzero size/version must match this header. */
    uint32_t size, version;
    uint32_t budget, max_depth, frame_bytes, heap_bytes;
    void *user;
    dn_output output;
    dn_trace trace;
    const dn_binding *bindings;
    size_t binding_count;
    da_limits tasks;
} dn_config;

typedef struct dn_stats {
    uint32_t blocks, peak_depth, peak_frame_bytes;
    uint32_t live_blocks, live_bytes, peak_bytes, allocations, frees;
    da_stats tasks;
} dn_stats;

/* An instance runs on one host thread. A module may have multiple instances.
 * A failed execution is terminal. Rejected calls do not mutate guest state. */
int dn_create(const dn_config *config, dn_instance **out, dn_error *error);
int dn_run(dn_instance *instance, int32_t *result);
int dn_tick(dn_instance *instance, uint64_t frame, uint64_t ms);
uint64_t dn_request(dn_instance *instance, uint32_t key);
int dn_post_event(dn_instance *instance, uint64_t token, int success, uint32_t value);
int dn_last_error(const dn_instance *instance, dn_error *out);
dn_stats dn_inspect(const dn_instance *instance);
/* A destroy request in a callback takes effect upon return from run/tick. */
void dn_destroy(dn_instance *instance);

#ifdef __cplusplus
}
#endif
#endif
