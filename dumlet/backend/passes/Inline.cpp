#include "Passes.h"
#include <algorithm>

namespace dumlet::backend {

// Kosaraju's two traversals use explicit stacks: the compiler's own stack
// must not depend on the depth of a Dumlet call chain.
std::set<SymbolId> recursiveFunctions(const Module& m) {
    using Graph = std::vector<std::vector<SymbolId>>;
    Graph calls(m.symbols.size()), callers(m.symbols.size());
    std::set<SymbolId> recursive;
    for (const auto& f : m.functions) for (const auto& b : f.blocks) if (!b.removed)
        for (const auto& i : b.instructions) if (i.op == Op::Call && !m.get(i.symbol).external) {
            calls[f.symbol.index].push_back(i.symbol);
            callers[i.symbol.index].push_back(f.symbol);
            if (i.symbol == f.symbol) recursive.insert(i.symbol);
        }
    std::vector<bool> seen(m.symbols.size());
    std::vector<SymbolId> order;
    for (const auto& f : m.functions) if (!seen[f.symbol.index]) {
        std::vector<std::pair<SymbolId,size_t>> stack{{f.symbol,0}};
        seen[f.symbol.index] = true;
        while (!stack.empty()) {
            auto& [id,next] = stack.back();
            auto& edges = calls[id.index];
            if (next == edges.size()) {
                order.push_back(id);
                stack.pop_back();
            } else {
                auto to = edges[next++];
                if (!seen[to.index]) {
                    seen[to.index] = true;
                    stack.emplace_back(to,0);
                }
            }
        }
    }
    std::fill(seen.begin(),seen.end(),false);
    while (!order.empty()) {
        auto root = order.back();
        order.pop_back();
        if (seen[root.index]) continue;
        seen[root.index] = true;
        std::vector<SymbolId> component{root};
        for (size_t k=0; k<component.size(); ++k) {
            for (auto to : callers[component[k].index]) if (!seen[to.index]) {
                seen[to.index] = true;
                component.push_back(to);
            }
        }
        if (component.size() > 1) recursive.insert(component.begin(),component.end());
    }
    return recursive;
}

namespace {
bool scalar(ValueType type) {
    return type == ValueType::I32 || type == ValueType::F32;
}

const char* ineligible(const Module& m, const Function& f, const std::set<SymbolId>& recursive) {
    if (recursive.count(f.symbol)) return "recursive";
    auto& sig = m.get(f.symbol).signature;
    if (!scalar(sig.result) || !std::all_of(sig.params.begin(),sig.params.end(),scalar))
        return "signature";
    for (const auto& block : f.blocks) if (!block.removed && block.id != f.entry) return "control-flow";
    auto& b = f.get(f.entry);
    if (!b.phis.empty() || b.term.op != Op::Return || b.term.breakpoint) return "control-flow";
    if (b.instructions.size() > 12) return "body-limit";
    for (auto& i : b.instructions) {
        auto e = i.effects();
        if (i.breakpoint || !scalar(i.type) || i.ownership != Ownership::None ||
            e.readsMemory || e.writesMemory || e.mayTrap || e.hasSideEffects)
            return "effects";
    }
    return nullptr;
}
}

int inlineCalls(Module& m, PassStats& stats, std::set<SymbolId>* modified) {
    const auto recursive = recursiveFunctions(m);
    // Freeze eligibility once. Eligible bodies have no calls, so they cannot
    // be modified below or expose another round of expansion.
    std::vector<const Function*> leaves(m.symbols.size());
    std::vector<const char*> reasons(m.symbols.size(),"external");
    for (const auto& f : m.functions) {
        auto reason = ineligible(m,f,recursive);
        reasons[f.symbol.index] = reason;
        if (!reason) leaves[f.symbol.index] = &f;
    }
    int changed = 0;
    for (auto& f : m.functions) {
        if (leaves[f.symbol.index]) continue;
        Replacements aliases(f.values.size());
        bool dirty = false;
        for (auto& b : f.blocks) if (!b.removed) {
            std::vector<Instruction> code;
            for (auto& i : b.instructions) {
                if (i.op == Op::Call || i.op == Op::CallIndirect) {
                    ++stats.candidates;
                    const char* reason = i.op == Op::CallIndirect ? "indirect" : reasons[i.symbol.index];
                    if (i.breakpoint || i.ownership != Ownership::None) reason = "protected";
                    if (!reason) {
                        auto& callee = *leaves[i.symbol.index];
                        auto& body = callee.get(callee.entry);
                        const int growth = int(body.instructions.size()) - 1;
                        if (f.codeGrowth + growth <= MaxCodeGrowth) {
                            // Arguments are already evaluated at the call site. Never
                            // clone their definitions, even for an unused parameter.
                            Replacements local(callee.values.size());
                            for (size_t k=0; k<i.args.size(); ++k)
                                local[callee.params[k].index] = i.args[k];
                            for (auto copy : body.instructions) {
                                for (auto& operand : copy.args) operand = local.at(operand.index);
                                auto fresh = f.value(copy.type);
                                local[copy.result.index] = fresh;
                                copy.result = fresh;
                                code.push_back(std::move(copy));
                            }
                            aliases[i.result.index] = local.at(body.term.args.front().index);
                            f.codeGrowth += growth;
                            ++changed;
                            dirty = true;
                            continue;
                        }
                        reason = "growth";
                    }
                    stats.reject(reason);
                }
                code.push_back(std::move(i));
            }
            b.instructions = std::move(code);
        }
        if (dirty) {
            aliases.resize(f.values.size());
            rewrite(f,aliases);
            if (modified) modified->insert(f.symbol);
        }
    }
    stats.applied += changed;
    return changed;
}
} // namespace dumlet::backend
