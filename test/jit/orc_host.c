#include "jit/Call.h"

_Static_assert(offsetof(JitCall, remaining) == 16 && offsetof(JitCall, user) == 32 &&
               offsetof(JitCall, allocate) == 40 && offsetof(JitCall, release) == 48 &&
               sizeof(JitCall) == 56 && _Alignof(JitCall) == 8, "JIT host ABI");

/* Keep one invocation in a separate C translation unit. */
int orc_check_entry(JitEntry entry) {
    JitCall call = {0};
    call.arg = 41;
    call.depth = 8;
    call.remaining = UINT64_MAX;
    if (entry(&call) != JIT_ABI || call.result) return 0;
    call.abi = JIT_CALL_ABI;
    return entry(&call) == JIT_OK && call.result == 42;
}
