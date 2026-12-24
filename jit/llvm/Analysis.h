#pragma once
#include "../Engine.h"

namespace dumlet::jit {

// The frontend verifier has checked the SSA. Record the extra restrictions
// required to run a complete invocation without a mid-function fallback.
struct Analysis {
    std::unique_ptr<backend::ControlFlow> cfg;
    bool recursive = false;
    int arrayCount = 0;
    // For each PtrAdd result, retain the index before scaling by 4.
    // Otherwise a large index could wrap to a valid byte offset.
    struct Index { backend::ValueId value; int32_t constant = 0; };
    std::map<backend::ValueId, Index> indices;
    std::string check(const Module&, const Function&);
};

} // namespace dumlet::jit
