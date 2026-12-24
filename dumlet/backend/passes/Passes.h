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
    std::ostream* memoryDump = nullptr;
    std::function<void(const Module&)> verifiedSSA;
    int unrollFactor = 1;
};

struct PassStats {
    int candidates = 0, applied = 0;
    std::map<std::string,int> rejected;
    void reject(const std::string& reason) { ++rejected[reason]; }
};
inline constexpr int MaxCodeGrowth = 32;
struct NaturalLoop {
    BlockId header;
    std::set<BlockId> body;
};
std::vector<NaturalLoop> naturalLoops(const ControlFlow&);
std::set<SymbolId> recursiveFunctions(const Module&);
int inlineCalls(Module&, PassStats&, std::set<SymbolId>* modified = nullptr);
int promotePointers(Function&, PassStats&);
int optimizeMemory(Function&, PassStats&);
int optimizeArc(Function&, PassStats&);
int stackObjects(Module&, PassStats&);
int unrollLoops(Function&, PassStats&, int factor = 1);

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
