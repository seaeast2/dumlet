#pragma once
#include "../ir/IR.h"
#include <functional>
#include <set>

namespace dumlet::backend {
struct PassOptions {
    int level = 0;
    bool roundtrip = false;
    bool verifyEach = false;
    std::set<std::string> disabled;
    std::function<void(const std::string&, const Module&)> snapshot;
    std::ostream* stats = nullptr;
    std::ostream* timings = nullptr;
};

using Replacements = std::vector<ValueId>;
ValueId resolve(const Replacements&, ValueId);
void rewrite(Function&, const Replacements&);
int prune(Function&);
int promote(Function&);
int eliminatePhi(Function&);
int propagate(Function&);
int sccp(Function&);
int simplify(Function&);
int eliminateDead(Function&);
int numberExpressions(Function&, bool global);
int simplifyMemory(Function&);
int moveInvariants(Function&);
void optimize(Module&, const PassOptions&);
} // namespace dumlet::backend
