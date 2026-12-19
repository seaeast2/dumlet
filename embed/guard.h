#ifndef DVM_GUARD_H
#define DVM_GUARD_H
#include <stdlib.h>
#include <assert.h>
#include <stdint.h>
void dvm_print(const char *format, ...);
void dvm_trap(const char *) __attribute__((noreturn));
void *dvm_resize(void *, size_t, size_t);
void dvm_discard(void *);
void dvm_check_pc(int pc, int count, int stack);
void *dvm_address(void *base, int offset);
int *dvm_stack_slot(void *base, int word);
int dvm_divisor(int dividend, int divisor);
int dvm_external(int slot);
#ifndef DVM_GUARD_IMPLEMENTATION
/* Only the embedded build uses scoped storage and a recoverable C boundary. */
#define malloc(n) dvm_resize(NULL, 1, (n))
#define calloc(n,s) dvm_resize(NULL, (n), (s))
#define realloc(p,n) dvm_resize((p), 1, (n))
#define free(p) dvm_discard(p)
#undef assert
#define assert(condition) ((condition) ? (void)0 : dvm_trap(#condition))
#endif
#endif
