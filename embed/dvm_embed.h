#ifndef DVM_EMBED_H
#define DVM_EMBED_H
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* Single-threaded, non-reentrant. Load only trusted dumletc output.
 * Programs own the resolved instruction stream and are retained by instances.
 * Host callbacks must return promptly and must not re-enter the interpreter. */
typedef struct dvm_program dvm_program;
typedef struct dvm_instance dvm_instance;
typedef enum { DVM_FRAME, DVM_DONE, DVM_LIMIT, DVM_ERROR } dvm_result;
typedef struct {
    const char *name;
    int slot; /* 32..62 */
} dvm_binding;
typedef enum { DVM_CONTINUE, DVM_SUSPEND, DVM_REJECT } dvm_action;
typedef dvm_action (*dvm_callback)(void *user, int slot, int a, int b, int c, int *result);

dvm_program *dvm_program_load(const char *code, size_t size, const dvm_binding *bindings, size_t count);
void dvm_program_release(dvm_program *);
dvm_instance *dvm_instance_create(dvm_program *, dvm_callback, void *user);
void dvm_instance_destroy(dvm_instance *);
/* input becomes the suspended call's return value. Limits are per resume.
 * Time is measured in microseconds of calling-thread CPU time. */
dvm_result dvm_resume(dvm_instance *, int input, unsigned instructions, unsigned microseconds);
const char *dvm_output(const dvm_instance *);
unsigned dvm_steps(const dvm_instance *);
/* Calling-thread CPU time of the last resume, for aggregate scene budgets. */
uint64_t dvm_elapsed_ns(const dvm_instance *);
const char *dvm_last_error(void);
#ifdef __cplusplus
}
#endif
#endif
