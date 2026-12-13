#pragma once
#include "IR.h"
#include <stdexcept>

namespace dumlet::backend {

inline constexpr int maxObjectBytes = 64, maxFunctionObjectBytes = 256;

// A frame address is a capability to access scalar fields only. Check the
// entire use graph independently of the escape analysis and again after SSA
// destruction, before machine selection loses the distinction between pointers
// and integer words.
inline void verifyFrameObjects(const Function& f) {
    int total = 0;
    for (const auto& slot : f.slots) if (slot.frameObject) {
        if (slot.type != ValueType::Ptr || !slot.pinned || !slot.exposed || slot.promoted ||
            slot.size <= 0 || slot.size > maxObjectBytes || slot.size % 4 || slot.alignment != 4 ||
            (total += slot.size) > maxFunctionObjectBytes)
            throw std::logic_error("invalid frame object layout");
    }
    if (!total) return;

    struct Address { ValueId value; int remaining; };
    struct Use { const Instruction* inst; size_t operand; };
    std::vector<Address> work;
    std::vector<std::vector<Use>> uses(f.values.size());
    std::map<ValueId, int> constants;
    auto index = [&](ValueId v) {
        f.type(v); // Check the owner too.
        return v.index;
    };
    auto visit = [&](const Instruction& i) {
        if (i.slot && f.slots.at(i.slot.index).frameObject) {
            if (i.slot.owner != f.symbol.index || i.op != Op::AddressOfSlot ||
                f.type(i.result) != ValueType::Ptr)
                throw std::logic_error("invalid direct frame object access");
            work.push_back({i.result, f.slots.at(i.slot.index).size});
        }
        if (i.op == Op::ConstI32) constants[i.result] = i.bits;
        for (size_t k = 0; k < i.args.size(); ++k)
            uses.at(index(i.args[k])).push_back({&i, k});
    };
    for (const auto& b : f.blocks) if (!b.removed) {
        for (const auto& phi : b.phis)
            for (auto input : phi.inputs) uses.at(index(input.second)).push_back({nullptr, 0});
        for (auto* copies : {&b.entryCopies, &b.exitCopies})
            for (auto copy : *copies) uses.at(index(copy.second)).push_back({nullptr, 0});
        for (const auto& i : b.instructions) visit(i);
        visit(b.term);
    }
    std::vector<bool> seen(f.values.size());
    while (!work.empty()) {
        auto [value, remaining] = work.back();
        work.pop_back();
        auto id = index(value);
        if (seen[id]) throw std::logic_error("ambiguous frame object origin");
        seen[id] = true;
        for (auto use : uses.at(id)) {
            if (!use.inst || use.operand) throw std::logic_error("escaping frame object");
            const auto& i = *use.inst;
            if ((i.op == Op::Copy || i.op == Op::BitCast) && i.type == ValueType::Ptr)
                work.push_back({i.result, remaining});
            else if (i.op == Op::PtrAdd) {
                auto offset = constants.find(i.args.at(1));
                if (offset == constants.end() || offset->second < 0 ||
                    offset->second >= remaining || offset->second % 4)
                    throw std::logic_error("frame object offset out of bounds");
                work.push_back({i.result, remaining - offset->second});
            } else if (i.op == Op::Load || i.op == Op::Store) {
                auto type = i.op == Op::Load ? i.type : f.type(i.args.at(1));
                if (i.width != 4 || i.alignment != 4 || remaining < 4 ||
                    (type != ValueType::I32 && type != ValueType::F32))
                    throw std::logic_error("invalid frame object field access");
            } else throw std::logic_error("escaping frame object");
        }
    }
}

} // namespace dumlet::backend
