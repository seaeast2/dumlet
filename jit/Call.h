#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
enum { JIT_CALL_ABI = 2 }; /* v2 includes the local array callbacks */
enum JitStatus { JIT_OK = 1, JIT_MISS = 0, JIT_NUMERIC = -1, JIT_LIMIT = -2, JIT_MEMORY = -3, JIT_ABI = -4 };
typedef struct JitCall {
    uint32_t abi;
    uint32_t arg;
    uint32_t result;
    uint32_t location; /* index of instruction in function (defined by jit/llvm) */
    uint64_t remaining; /* UINT64_MAX = unlimited */
    uint32_t depth;     /* depth limit including first entry */
    uint32_t reserved;
    void *user;
    uint32_t (*allocate)(void*, uint32_t bytes, uint32_t **host_out);
    void (*release)(void*, uint32_t address);
} JitCall;
typedef int32_t (*JitEntry)(JitCall*);
#ifdef __cplusplus
}
static_assert(offsetof(JitCall,remaining)==16 && offsetof(JitCall,user)==32 && sizeof(JitCall)==56);
#endif
