#include "Escape.h"
#include "MemorySSA.h"
#include "../ir/FrameObjects.h"
#include <algorithm>

namespace dumlet::backend {
namespace {
using T = ValueType;
using O = Ownership;

bool emptyConstructor(const Module& module, const Instruction& call) {
    if (call.args.size() != 1 || call.result) return false;
    for (const auto& ctor : module.functions) if (ctor.symbol == call.symbol) {
        if (ctor.params.size() != 1) return false;
        const auto& entry = ctor.get(ctor.entry);
        if (entry.term.op != Op::Return || !entry.term.args.empty()) return false;
        // The generated constructor may still save 'this' in a private
        // local word. Even a single published address or field write fails.
        for (const auto& i : entry.instructions)
            if (i.op != Op::StoreSlot || i.args.front() != ctor.params.front() ||
                ctor.slots.at(i.slot.index).exposed || i.breakpoint) return false;
        return true;
    }
    return false;
}

using Definitions = std::map<ValueId, const Instruction*>;

const char* inspect(const Module& module, const Function& f, const MemorySSA& memory,
                    const Definitions& defs, const Instruction& alloc, StackPlan& plan) {
    auto constant = [&](ValueId id, int value) {
        auto it = defs.find(id);
        return it != defs.end() && it->second->op == Op::ConstI32 && it->second->bits == value;
    };
    if (!plan.bytes) return "object-shape";
    if (plan.bytes < 0 || plan.bytes > maxObjectBytes || plan.bytes % 4) return "object-size";
    if (alloc.args.size() != 2 || !constant(alloc.args[0], plan.bytes) || !constant(alloc.args[1], 1))
        return "dynamic-allocation";

    // Track one provenance at a time. At any merge, rejecting every input's
    // plan prevents deleting ownership operations for only part of a Phi.
    std::map<ValueId, int> offsets{{plan.object, 0}};
    std::set<SlotId> locals;
    auto alias = [&](ValueId v) { return offsets.count(v) != 0; };
    auto isNull = [&](ValueId v) {
        auto it = defs.find(v);
        return it != defs.end() && it->second->op == Op::Null;
    };

    // A single block lifetime gives an exact execution order for retains,
    // pins and releases. Slot loads need an independent reaching-store proof.
    const auto& block = f.get(plan.block);
    int refs = 0, pins = 0;
    for (int pos = 0; pos < int(block.instructions.size()); ++pos) {
        const auto& i = block.instructions[pos];
        if (i.breakpoint) return "breakpoint";
        if (i.op == Op::LoadSlot && i.type == T::Ptr) {
            auto origin = memory.storedValue(i.result);
            if (alias(origin)) {
                offsets.emplace(i.result, offsets.at(origin));
                plan.forward.emplace(i.result, origin);
                plan.remove.insert(pos);
            }
        }
        // Assignment lowering also retains the new null and releases the
        // zero-initialized old slot. Neither operation touches the VM heap.
        if (i.op == Op::Call && (i.ownership == O::Retain || i.ownership == O::Release) &&
            (isNull(i.args.front()) || isNull(memory.storedValue(i.args.front()))))
            plan.remove.insert(pos);
        if (std::none_of(i.args.begin(), i.args.end(), alias)) continue;
        if (!alias(i.args.front()) || std::any_of(i.args.begin() + 1, i.args.end(), alias))
            return "published";
        int offset = offsets.at(i.args.front());
        if (offset == -12) {
            if (i.op != Op::Store || i.ownership != O::InitVtable) return "header-observed";
            plan.remove.insert(pos);
            continue;
        }
        switch (i.op) {
        case Op::Copy: case Op::BitCast:
            if (i.type != T::Ptr) return "address-observed";
            offsets.emplace(i.result, offset);
            break;
        case Op::PtrAdd: {
            auto it = defs.find(i.args[1]);
            if (it == defs.end() || it->second->op != Op::ConstI32) return "dynamic-offset";
            int delta = it->second->bits;
            if (offset == 0 && delta == -12) plan.remove.insert(pos);
            else if (delta < 0 || delta >= plan.bytes - offset || delta % 4) return "field-offset";
            offsets.emplace(i.result, offset + delta);
            break;
        }
        case Op::Load: case Op::Store: {
            auto type = i.op == Op::Load ? i.type : f.type(i.args[1]);
            if ((type != T::I32 && type != T::F32) || i.width != 4 || i.alignment != 4)
                return "field-type";
            break;
        }
        case Op::StoreSlot: {
            if (offset || !memory.privateSlot(i.slot))
                return "exposed-slot";
            locals.insert(i.slot);
            plan.remove.insert(pos);
            break;
        }
        case Op::Call:
            if (offset || i.args.size() != 1 || i.result) return "call-escape";
            switch (i.ownership) {
            case O::Retain: if (++refs > UINT16_MAX) return "refcount"; break;
            case O::Release: if (--refs < 0) return "refcount"; break;
            case O::Pin: ++pins; break;
            case O::Unpin: if (--pins < 0) return "unbalanced-pin"; break;
            case O::DefaultCtor:
                if (!emptyConstructor(module, i)) return "constructor";
                break;
            default: return "call-escape";
            }
            plan.remove.insert(pos);
            break;
        default: return "address-observed";
        }
    }

    for (const auto& b : f.blocks) if (!b.removed) {
        for (const auto& phi : b.phis)
            for (auto input : phi.inputs) if (alias(input.second)) return "merged";
        if (std::any_of(b.term.args.begin(), b.term.args.end(), alias)) return "return-or-branch";
        for (const auto& i : b.instructions) {
            if (b.id != plan.block && std::any_of(i.args.begin(), i.args.end(), alias))
                return "multi-block-use";
            if (!locals.count(i.slot)) continue;
            if (i.op == Op::StoreSlot && (alias(i.args[0]) || isNull(i.args[0]))) continue;
            if (i.op == Op::LoadSlot && (alias(i.result) || isNull(memory.storedValue(i.result)))) continue;
            return "ambiguous-slot";
        }
    }
    if (refs || pins) return "unbalanced-ownership";
    return nullptr;
}
} // namespace

std::vector<StackPlan> analyzeEscapes(const Module& module, const Function& f,
                                     const MemorySSA& memory, PassStats& stats) {
    Definitions defs;
    std::vector<StackPlan> result;
    for (const auto& b : f.blocks) if (!b.removed)
        for (const auto& i : b.instructions) if (i.result) defs.emplace(i.result, &i);
    for (const auto& b : f.blocks) if (!b.removed)
        for (const auto& i : b.instructions) if (i.op == Op::Call && i.ownership == O::Allocate) {
            ++stats.candidates;
            StackPlan plan{b.id, i.result, i.stackBytes, {}, {}};
            if (auto reason = inspect(module, f, memory, defs, i, plan)) stats.reject(reason);
            else result.push_back(std::move(plan));
        }
    return result;
}
} // namespace dumlet::backend
