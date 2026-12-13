#include "MemorySSA.h"
#include <algorithm>

namespace dumlet::backend {
namespace {
bool automatic(const Instruction& i, Ownership kind) {
    return i.op == Op::Call && !i.breakpoint && i.ownership == kind &&
           i.type == ValueType::Void && i.args.size() == 1;
}

// Match exactly the private x = x sequence from assignment lowering. The
// RHS must itself be a read of x. A call returning x may mutate the slot.
bool selfAssignment(const Function& f, const MemorySSA& memory,
                    const std::vector<Instruction>& code, size_t k) {
    if (!k || k + 3 >= code.size()) return false;
    const auto& rhs = code[k - 1];
    const auto& old = code[k + 1];
    const auto& store = code[k + 2];
    const auto& drop = code[k + 3];
    return rhs.op == Op::LoadSlot && !rhs.breakpoint && memory.privateSlot(rhs.slot) &&
           f.slots[rhs.slot.index].ownership == SlotOwnership::Owned &&
           rhs.result == code[k].args[0] &&
           old.op == Op::LoadSlot && !old.breakpoint && old.slot == rhs.slot &&
           store.op == Op::StoreSlot && !store.breakpoint && store.slot == rhs.slot &&
           store.args[0] == rhs.result && automatic(drop, Ownership::Release) &&
           drop.args[0] == old.result;
}

bool pure(const Instruction& i) {
    auto e = i.effects();
    return !i.breakpoint && i.ownership == Ownership::None && !e.mayTrap &&
           !e.hasSideEffects && !e.readsMemory && !e.writesMemory;
}
} // namespace

int optimizeArc(Function& f, PassStats& stats) {
    bool retains = false;
    for (const auto& block : f.blocks) if (!block.removed)
        for (const auto& i : block.instructions) if (i.ownership == Ownership::Retain)
            retains = true;
    if (!retains) return 0;
    const MemorySSA memory(f);
    std::vector<bool> null(f.values.size());
    int changes = 0;
    for (auto id : ControlFlow(f).rpo) {
        auto& code = f.get(id).instructions;
        // A successful fresh allocation has exactly zero owners. Only
        // retain/release calls with known provenance extend that proof.
        // Never transport a count across a branch, a sweep, or an opaque call.
        std::map<ValueId, unsigned> counts;
        for (size_t k = 0; k < code.size(); ++k) {
            auto& i = code[k];
            if (i.op == Op::Null) null[i.result.index] = true;
            if (i.breakpoint || i.op == Op::CallIndirect) {
                counts.clear();
                continue;
            }
            if (i.op == Op::Store && i.ownership != Ownership::InitVtable &&
                !memory.inBounds(i.args[0], i.width)) counts.clear();
            if (i.op != Op::Call) continue;
            if (i.ownership == Ownership::Allocate) {
                counts.emplace(i.result, 0);
                continue;
            }
            if (i.ownership == Ownership::Pin || i.ownership == Ownership::Unpin ||
                i.ownership == Ownership::DefaultCtor) continue;
            const bool retain = automatic(i, Ownership::Retain);
            if (!retain && !automatic(i, Ownership::Release)) {
                counts.clear();
                continue;
            }
            if (retain) ++stats.candidates;
            auto object = memory.exactPointer(i.args[0]);
            if (object && null[object.index]) {
                if (retain) stats.reject("null");
                continue;
            }
            auto known = counts.find(object);
            if (known == counts.end()) {
                if (retain) stats.reject("unknown-count");
                counts.clear(); // An unknown operand might alias a tracked allocation.
                continue;
            }
            auto& count = known->second;
            if (!retain) {
                if (!count) counts.clear();
                else --count;
                continue;
            }
            if (!count || count >= UINT16_MAX) {
                stats.reject("count-boundary");
                if (!count) ++count;
                else counts.clear();
                continue;
            }

            const bool self = selfAssignment(f, memory, code, k);
            size_t end = k + 1;
            if (self) end = k + 3;
            else while (end < code.size() && pure(code[end])) ++end;
            if (end == code.size() || !automatic(code[end], Ownership::Release) ||
                memory.exactPointer(code[end].args[0]) != object) {
                ++count;
                stats.reject("no-safe-release");
                continue;
            }
            // The count never touches zero or overflows. The two calls
            // cannot alter collection order. Dead slot reads are swept later.
            i.op = code[end].op = Op::Invalid;
            if (self) code[k + 2].op = Op::Invalid;
            ++changes;
            k = end;
        }
        code.erase(std::remove_if(code.begin(), code.end(), [](const Instruction& i) {
            return i.op == Op::Invalid;
        }), code.end());
    }
    stats.applied += changes;
    return changes;
}
} // namespace dumlet::backend
