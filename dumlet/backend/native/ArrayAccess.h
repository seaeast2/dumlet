#pragma once
#include "../ir/IR.h"

namespace dumlet::backend {

// Only fold adjacent index, address and word-access instructions whose two
// intermediate values have no other consumers (including parallel copies).
// The resulting host pointer stays inside one C block for one operation.
class ArrayAccess {
    const Module& module;
    std::vector<unsigned> uses;
public:
    ArrayAccess(const Module& m, const Function& f) : module(m), uses(f.values.size()) {
        for (const auto& b : f.blocks) if (!b.removed) {
            for (const auto& i : b.instructions)
                for (auto v : i.args) ++uses.at(v.index);
            for (auto v : b.term.args) ++uses.at(v.index);
            for (auto copies : {&b.entryCopies,&b.exitCopies})
                for (auto pair : *copies) ++uses.at(pair.second.index);
        }
    }
    bool match(const std::vector<Instruction>& list, size_t index) const {
        if (index+2 >= list.size()) return false;
        const auto& check = list[index];
        const auto& ptr = list[index+1];
        const auto& access = list[index+2];
        if (check.op != Op::Call || module.get(check.symbol).name != "$native.index" ||
            !module.get(check.symbol).external || check.args.size() != 4 || check.type != ValueType::I32 ||
            ptr.op != Op::PtrAdd || ptr.args[0] != check.args[0] || ptr.args[1] != check.result ||
            (access.op != Op::Load && access.op != Op::Store) || access.args[0] != ptr.result ||
            access.width != 4 || access.alignment != 4) return false;
        return uses.at(check.result.index) == 1 && uses.at(ptr.result.index) == 1;
    }
};
} // namespace dumlet::backend
