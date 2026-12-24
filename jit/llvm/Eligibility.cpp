#include "Analysis.h"

namespace dumlet::jit {
namespace {
using namespace backend;
using T = ValueType;

// One fixed local int array, initialized in the entry block, exclusively
// accessed through one slot. All incoming paths must agree on its lifetime.
class ArrayProof {
    enum Life { Unknown, Empty, Allocated, Live, Released };
    const Function& f;
    const Module& m;
    Analysis& plan;
    std::vector<const Instruction*> def;
    std::vector<Life> entry;
    SlotId slot;
    ValueId allocation;
    Life state = Empty;

    bool from(ValueId v, Op op) const {
        return def[v.index] && def[v.index]->op == op;
    }

    bool constant(ValueId v, int32_t n) const {
        return from(v, Op::ConstI32) && def[v.index]->bits == n;
    }
public:
    ArrayProof(const Function& f, const Module& m, Analysis& plan)
        : f(f), m(m), plan(plan), def(f.values.size()), entry(f.blocks.size(), Unknown) {
        entry[f.entry.index] = Empty;
    }

    bool visit(BlockId id, const Instruction& i) {
        if (i.result) def[i.result.index] = &i;
        if (i.op == Op::Call) {
            const auto& callee = m.get(i.symbol);
            if (!callee.external || !callee.isFunction || plan.recursive) return false;
            if (i.ownership == Ownership::Allocate) {
                if (state != Empty || allocation || id != f.entry || callee.name != "vmalloc" ||
                    !(callee.signature == Signature{T::Ptr, {T::I32, T::I32}}) ||
                    i.jitArrayCount <= 0 || i.jitArrayCount > INT32_MAX / 4 ||
                    !constant(i.args[0], i.jitArrayCount * 4) || !constant(i.args[1], 0))
                    return false;
                state = Allocated;
                allocation = i.result;
                plan.arrayCount = i.jitArrayCount;
                return true;
            }
            if (i.ownership != Ownership::Free || state != Live || callee.name != "vmfree" ||
                !(callee.signature == Signature{T::Void, {T::Ptr}}) || !from(i.args[0], Op::LoadSlot))
                return false;
            state = Released;
            return true;
        }
        if (i.op == Op::Null) return true;
        if (i.op == Op::LoadSlot || i.op == Op::StoreSlot) {
            if (slot && slot != i.slot) return false;
            slot = i.slot;
            const auto& s = f.slots[slot.index];
            if (s.type != T::Ptr || s.frameObject || s.exposed || s.text || s.pinned || s.manualObject)
                return false;
            if (i.op == Op::LoadSlot) return state == Live;
            if (from(i.args[0], Op::Null)) return state == Empty || state == Released;
            if (state != Allocated || i.args[0] != allocation) return false;
            state = Live;
            return true;
        }
        if (state != Live) return false;
        if (i.op == Op::PtrAdd) {
            if (!i.jitArrayElement || !from(i.args[0], Op::LoadSlot)) return false;
            auto offset = i.args[1];
            if (from(offset, Op::ConstI32)) {
                // Scalar::known folds the stride multiplication only when
                // the signed byte offset fits. Recover its signed index.
                int32_t bytes = def[offset.index]->bits;
                if (bytes % 4 || (i.jitLiteralIndex && bytes / 4 != i.jitIndex)) return false;
                plan.indices[i.result].constant = bytes / 4;
                return true;
            }
            if (!from(offset, Op::Mul)) return false;
            const auto& mul = *def[offset.index];
            ValueId index;
            if (constant(mul.args[1], 4)) index = mul.args[0];
            else if (constant(mul.args[0], 4)) index = mul.args[1];
            else return false;
            if (i.jitLiteralIndex && !constant(index, i.jitIndex)) return false;
            plan.indices[i.result].value = index;
            return true;
        }
        if (!from(i.args[0], Op::PtrAdd) || i.width != 4 || i.alignment != 4) return false;
        return i.op == Op::Load ? i.type == T::I32 : f.type(i.args[1]) == T::I32;
    }

    bool check() {
        for (auto id : plan.cfg->rpo) {
            const auto& b = f.get(id);
            state = entry[id.index];
            if (state == Unknown) return false;
            for (const auto& i : b.instructions) {
                switch (i.op) {
                case Op::Null: case Op::Call: case Op::LoadSlot: case Op::StoreSlot:
                case Op::PtrAdd: case Op::Load: case Op::Store:
                    if (!visit(id, i)) return false;
                    break;
                default:
                    if (i.result) def[i.result.index] = &i;
                }
            }
            if (b.term.op == Op::Return && state != Released) return false;
            for (auto next : plan.cfg->succ[id.index]) {
                Life& incoming = entry[next.index];
                if (incoming != Unknown && incoming != state) return false;
                incoming = state;
            }
        }
        return allocation && slot;
    }
};
} // namespace

std::string Analysis::check(const Module& m, const Function& f) {
    using namespace backend;
    const auto& sym = m.get(f.symbol);
    if (m.asyncRoot || m.kernel || sym.role != AsyncRole::None || !f.tasks.empty() ||
        !f.taskSlots.empty() || !f.managedValues.empty()) return "managed or asynchronous function";
    if (sym.external || !sym.isFunction || !(sym.signature == Signature{T::I32, {T::I32}}))
        return "requires I32(I32)";
    if (sym.name.compare(0, 5, "main.") == 0 || sym.name == "__global_var_init.v")
        return "program entry";

    // Only consume the verified pre-edge snapshot. The CFG may still contain
    // removed blocks and promoted slots, neither of which emits machine code.
    cfg = std::make_unique<ControlFlow>(f);
    if (!cfg->pred[f.entry.index].empty()) return "branch to entry";
    bool array = false;
    for (auto id : cfg->rpo) {
        const auto& b = f.get(id);
        for (auto dest : cfg->succ[id.index])
            if (cfg->rank[dest.index] <= cfg->rank[id.index] && !cfg->dominates(dest, id))
                return "irreducible control flow";
        if (!b.entryCopies.empty() || !b.exitCopies.empty()) return "SSA already destroyed";
        if (b.term.breakpoint || (b.term.op != Op::Branch && b.term.op != Op::Jump &&
                                  b.term.op != Op::Return)) return "terminator";
        for (const auto& p : b.phis) {
            if (f.type(p.result) == T::Ptr) return "pointer phi";
            if (p.inputs.size() != cfg->pred[id.index].size()) return "missing phi edge";
            for (auto pred : cfg->pred[id.index])
                if (!p.inputs.count(pred) || !cfg->reachable(pred)) return "invalid phi edge";
        }
        for (const auto& i : b.instructions) {
            if (i.breakpoint || i.stackBytes) return "debug or stack object";
            if (i.ownership != Ownership::None && i.ownership != Ownership::Allocate &&
                i.ownership != Ownership::Free) return "ownership effect";
            switch (i.op) {
            case Op::ConstI32: case Op::ConstF32: case Op::Copy: case Op::BitCast:
            case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem:
            case Op::Neg: case Op::And: case Op::Or: case Op::Xor: case Op::Not:
            case Op::Shl: case Op::Shr: case Op::Compare: case Op::IntToFloat: case Op::FloatToInt:
                if (i.type == T::Ptr) return "pointer result";
                for (auto arg : i.args) if (f.type(arg) == T::Ptr) return "pointer escape";
                break;
            case Op::Call:
                if (i.symbol == f.symbol && i.ownership == Ownership::None) {
                    recursive = true;
                    break;
                }
                if (i.ownership != Ownership::Allocate && i.ownership != Ownership::Free)
                    return "external or non-recursive call";
                [[fallthrough]];
            case Op::Null: case Op::LoadSlot: case Op::StoreSlot: case Op::Load: case Op::Store:
            case Op::PtrAdd:
                array = true;
                break;
            default: return "unsupported operation";
            }
        }
    }
    if (array && !ArrayProof(f, m, *this).check()) return "unproven local int array";
    return {};
}

std::string eligibility(const Module& m, const Function& f) {
    return Analysis().check(m, f);
}
} // namespace dumlet::jit
