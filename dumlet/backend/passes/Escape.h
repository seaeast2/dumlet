#pragma once
#include "Passes.h"

namespace dumlet::backend {
class MemorySSA;

// A plan references the original block by ID and instruction position. All
// plans for one function are committed together before any further pass runs.
struct StackPlan {
    BlockId block;
    ValueId object;
    int bytes = 0;
    std::set<int> remove;
    std::map<ValueId, ValueId> forward;
};

std::vector<StackPlan> analyzeEscapes(const Module&, const Function&, const MemorySSA&, PassStats&);
} // namespace dumlet::backend
