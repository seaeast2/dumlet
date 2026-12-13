#include "Escape.h"
#include "MemorySSA.h"
#include "../ir/FrameObjects.h"

#include <algorithm>
#include <deque>

namespace dumlet::backend {
namespace {
using T = ValueType;
using O = Ownership;

// The DVM has fixed pools (512 small blocks, 128 large blocks) and a
// downward-growing stack starting at 512 KiB / 4 - 1. Count allocations
// without granting any credit for collection, and assume every SSA value
// spills. This deliberately refuses unbounded caller loops and recursion.
struct Cost {
    std::vector<SymbolId> calls;
    int incoming = 0, executions = 0, allocations = 0;
    int64_t stack = 0, callers = 0;
};

// Only the compiler-tagged collector is allowed to dispatch a destructor
// indirectly. Its body must operate on the deadmem queue exclusively. A
// same-named user function with heap or callback effects is not a summary.
bool collectionLoop(const Module& m, const Function& f) {
    const auto& symbol = m.get(f.symbol);
    if (symbol.name != "clearmem.v" || !f.params.empty() || symbol.signature.result != T::Void)
        return false;
    std::map<ValueId, const Instruction*> defs;
    for (const auto& b : f.blocks) if (!b.removed)
        for (const auto& i : b.instructions) if (i.result) defs[i.result] = &i;
    auto fromOffset = [&](ValueId address, int offset) -> ValueId {
        auto it = defs.find(address);
        if (it == defs.end() || it->second->op != Op::PtrAdd) return {};
        auto step = defs.find(it->second->args[1]);
        if (step == defs.end() || step->second->op != Op::ConstI32 || step->second->bits != offset)
            return {};
        return it->second->args[0];
    };
    bool pop = false, dispose = false;
    int dispatches = 0;
    for (const auto& block : f.blocks) if (!block.removed)
        for (const auto& i : block.instructions) {
            if (i.op == Op::CallIndirect) {
                if (i.args.size() != 2 || i.result || ++dispatches != 1) return false;
                // Only the first entry of this same receiver's primary
                // vtable is the empty destructor guaranteed by lowering.
                auto table = defs.find(fromOffset(i.args[0], 0));
                if (table == defs.end() || table->second->op != Op::Load ||
                    fromOffset(table->second->args[0], -12) != i.args[1]) return false;
            } else if (i.op == Op::Call) {
                const auto& callee = m.get(i.symbol);
                if (!callee.external) return false;
                if (i.ownership == O::Manual && callee.name == "deadmem.o") pop = true;
                else if (i.ownership == O::Free && callee.name == "vmfree") dispose = true;
                else if (i.ownership == O::Manual && (callee.name == "reg_deadmem.v" ||
                         callee.name == "setref.vo")) continue;
                else if (i.ownership != O::Retain && i.ownership != O::Release &&
                         i.ownership != O::Delete && i.ownership != O::Observe) return false;
            } else if (i.op != Op::Null && i.op != Op::ConstI32 && i.op != Op::LoadSlot &&
                       i.op != Op::StoreSlot && i.op != Op::Compare && i.op != Op::PtrAdd &&
                       i.op != Op::Load) return false;
        }
    return pop && dispose && dispatches == 1;
}

const char* resourceLimit(const Module& module) {
    constexpr int smallPool = 512 * (32 + 8), largePool = 128 * (128 + 8);
    int64_t available = 512 * 1024 / 4 - 1 - smallPool - largePool;
    for (const auto& data : module.data) {
        available -= data.alignment;
        for (const auto& item : data.items) {
            auto text = std::get_if<std::string>(&item);
            available -= text ? 16 + 4 * int64_t(text->size()) : 4;
        }
    }
    std::map<SymbolId, Cost> costs;
    for (const auto& f : module.functions) costs.emplace(f.symbol, Cost{});
    for (const auto& f : module.functions) {
        // The collection loop is the only supported indirect dispatch. No
        // user destructor can run when all allocations have been proved
        // plain and every reference stays within its defining function.
        const bool collector = collectionLoop(module, f);
        auto& cost = costs.at(f.symbol);
        ControlFlow cfg(f);
        int64_t outgoing = 0;
        for (auto id : cfg.rpo) {
            if (!collector) for (auto succ : cfg.succ[id.index])
                if (cfg.rank[succ.index] <= cfg.rank[id.index]) return "loop";
            for (const auto& i : f.get(id).instructions) {
                if (i.op == Op::CallIndirect && !collector) return "indirect-call";
                if (i.op != Op::Call && i.op != Op::CallIndirect) continue;
                outgoing = std::max(outgoing, int64_t(i.args.size()) * 4);
                if (i.op == Op::CallIndirect) continue;
                if (i.ownership == O::Allocate) {
                    if (collector) return "collector-effects";
                    ++cost.allocations;
                } else if (auto it = costs.find(i.symbol); it != costs.end()) {
                    if (collector) return "collector-effects";
                    if (module.get(i.symbol).name == "clearmem.v" && i.ownership != O::Collect)
                        return "untagged-collector";
                    cost.calls.push_back(i.symbol);
                    ++it->second.incoming;
                } else {
                    const auto& callee = module.get(i.symbol);
                    if (i.ownership == O::Retain || i.ownership == O::Release ||
                        i.ownership == O::Pin || i.ownership == O::Unpin ||
                        callee.name == "printf" || callee.name.rfind("printf.", 0) == 0) continue;
                    if (collector && i.ownership != O::None) continue;
                    return "unknown-call";
                }
            }
        }
        // The old (larger) value space is retained. Reserve two additional
        // spills per field for the zero-fill addresses, plus the objects,
        // five saved registers, CALL/PUSH and up to 15 bytes of alignment.
        cost.stack = 4 * int64_t(f.values.size() + f.slots.size()) + outgoing + 40;
        for (const auto& slot : f.slots) if (slot.frameObject) cost.stack += slot.size - 4;
        if (collector) cost.stack += 64; // one empty implicit destructor (only 'this')
        if (cost.allocations) cost.stack += 3 * maxFunctionObjectBytes;
    }

    std::deque<SymbolId> work;
    for (auto& [symbol, cost] : costs) if (!cost.incoming) {
        cost.executions = 1;
        work.push_back(symbol);
    }
    int64_t allocated = 0;
    size_t visited = 0;
    while (!work.empty()) {
        auto& cost = costs.at(work.front());
        work.pop_front();
        ++visited;
        auto depth = cost.callers + cost.stack;
        if (depth > available) return "stack-headroom";
        allocated += int64_t(cost.executions) * cost.allocations;
        if (allocated > 128) return "heap-headroom";
        for (auto target : cost.calls) {
            auto& next = costs.at(target);
            next.executions = std::min(129, next.executions + cost.executions);
            next.callers = std::max(next.callers, depth);
            if (!--next.incoming) work.push_back(target);
        }
    }
    return visited == costs.size() ? nullptr : "recursion";
}

void initialize(Function& f, std::vector<Instruction>& code, const Instruction& alloc) {
    SlotId slot{int(f.slots.size()), f.symbol.index};
    Slot area{T::Ptr, "stack-object", true, true};
    area.frameObject = true;
    area.size = alloc.stackBytes;
    area.declaration = alloc.span;
    f.slots.push_back(std::move(area));

    auto emit = [&](Op op, T type, std::vector<ValueId> args = {}) -> ValueId {
        auto& i = code.emplace_back();
        i.op = op;
        i.type = type;
        i.args = std::move(args);
        i.span = alloc.span;
        if (op == Op::AddressOfSlot) {
            i.slot = slot;
            i.result = alloc.result;
        } else if (type != T::Void) i.result = f.value(type);
        return i.result;
    };
    auto base = emit(Op::AddressOfSlot, T::Ptr);
    auto zero = emit(Op::ConstI32, T::I32);
    for (int offset = 0; offset < alloc.stackBytes; offset += 4) {
        auto address = base;
        if (offset) {
            auto index = emit(Op::ConstI32, T::I32);
            code.back().bits = offset;
            address = emit(Op::PtrAdd, T::Ptr, {base, index});
        }
        emit(Op::Store, T::Void, {address, zero});
    }
}

void commit(Function& f, const std::vector<StackPlan>& plans) {
    std::map<BlockId, std::set<int>> remove;
    std::set<ValueId> objects;
    Replacements forward(f.values.size());
    for (const auto& plan : plans) {
        objects.insert(plan.object);
        remove[plan.block].insert(plan.remove.begin(), plan.remove.end());
        for (auto [load, source] : plan.forward) forward.at(load.index) = source;
    }
    rewrite(f, forward);
    for (const auto& [id, indices] : remove) {
        auto& old = f.get(id).instructions;
        std::vector<Instruction> code;
        for (int k = 0; k < int(old.size()); ++k) {
            if (objects.count(old[k].result)) initialize(f, code, old[k]);
            else if (!indices.count(k)) code.push_back(std::move(old[k]));
        }
        old.swap(code);
    }
    verifyFrameObjects(f);
}
} // namespace

int stackObjects(Module& module, PassStats& stats) {
    std::map<SymbolId, std::vector<StackPlan>> candidates;
    int before = stats.candidates;
    int count = 0;
    for (const auto& f : module.functions) {
        bool allocates = false;
        for (const auto& b : f.blocks) if (!b.removed)
            for (const auto& i : b.instructions) if (i.ownership == O::Allocate) allocates = true;
        if (!allocates) continue;
        auto plans = analyzeEscapes(module, f, MemorySSA(f), stats);
        count += int(plans.size());
        candidates.emplace(f.symbol, std::move(plans));
    }
    if (!count) return 0;
    // Moving one object must not change exhaustion or the guest address
    // observed for another allocation. Require the entire heap workload
    // to be private and bounded, including allocations in other functions.
    auto reason = stats.candidates - before != count ? "other-heap-effects" : resourceLimit(module);
    if (reason) {
        stats.rejected[reason] += count;
        return 0;
    }
    int changed = 0;
    for (auto& f : module.functions) {
        auto it = candidates.find(f.symbol);
        if (it == candidates.end()) continue;
        int used = 0;
        for (auto& s : f.slots) if (s.frameObject) used += s.size;
        auto& plans = it->second;
        plans.erase(std::remove_if(plans.begin(), plans.end(), [&](auto& plan) {
            if (used + plan.bytes > maxFunctionObjectBytes) {
                stats.reject("frame-budget");
                return true;
            }
            used += plan.bytes;
            return false;
        }), plans.end());
        if (plans.empty()) continue;
        commit(f, plans);
        changed += int(plans.size());
    }
    stats.applied += changed;
    return changed;
}
} // namespace dumlet::backend
