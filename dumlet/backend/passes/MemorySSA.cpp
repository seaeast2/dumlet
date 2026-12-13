#include "MemorySSA.h"
#include <algorithm>
#include <stdexcept>
#include <tuple>

namespace dumlet::backend {
namespace {
bool definesMemory(const Instruction& i) {
    return i.breakpoint || i.effects().writesMemory;
}

const Instruction& instruction(const Function& f, const MemorySSA::Access& a) {
    return f.get(a.block).instructions.at(a.position);
}

// Only compiler-generated calls with known effects can preserve the fact
// that two live allocation results were acquired without an intervening free.
bool lifetimeBarrier(const Instruction& i) {
    if (i.breakpoint || i.op == Op::CallIndirect) return true;
    if (i.op != Op::Call) return false;
    switch (i.ownership) {
    case Ownership::Allocate: case Ownership::DefaultCtor:
    case Ownership::Pin: case Ownership::Unpin:
    case Ownership::Retain: case Ownership::Release: return false;
    default: return true;
    }
}
} // namespace

MemorySSA::MemorySSA(const Function& f)
    : owner(f.symbol), fingerprint(analysisFingerprint(f)),
      local(f.slots.size()), stored(f.values.size()), pointers(f.values.size()),
      allocations(f.values.size()) {
    const ControlFlow cfg(f);
    std::vector<BlockId> work;
    for (size_t k = 0; k < f.slots.size(); ++k) {
        const auto& s = f.slots[k];
        local[k] = !s.pinned && !s.exposed && !s.frameObject && !s.promoted &&
                   s.ownership != SlotOwnership::Manual && s.size == 4 && s.alignment == 4;
    }
    for (auto id : cfg.rpo) {
        bool writes = false;
        for (const auto& i : f.get(id).instructions) {
            if (i.op == Op::AddressOfSlot || (i.slot && (i.width != 4 || i.alignment != 4)))
                local.at(i.slot.index) = false;
            writes |= definesMemory(i);
        }
        if (writes) work.push_back(id);
    }

    // Iterated dominance frontiers of memory definitions, including loop
    // backedges. Fill Phi operands after all block exit versions are known.
    nodes.push_back({Kind::LiveOnEntry, f.entry});
    std::vector<size_t> phi(f.blocks.size()), outgoing(f.blocks.size());
    while (!work.empty()) {
        auto id = work.back();
        work.pop_back();
        for (auto join : cfg.frontier[id.index]) if (!phi[join.index]) {
            phi[join.index] = nodes.size();
            nodes.push_back({Kind::Phi, join});
            work.push_back(join);
        }
    }
    for (auto id : cfg.rpo) {
        size_t state = phi[id.index] ? phi[id.index] : outgoing[cfg.idom[id.index].index];
        const auto& code = f.get(id).instructions;
        for (int pos = 0; pos < int(code.size()); ++pos) {
            const auto& i = code[pos];
            if (definesMemory(i)) {
                nodes.push_back({Kind::Def, id, pos, state});
                state = nodes.size() - 1;
            } else if (i.effects().readsMemory) nodes.push_back({Kind::Use, id, pos, state});
        }
        outgoing[id.index] = state;
    }
    for (auto id : cfg.rpo) if (phi[id.index])
        for (auto pred : cfg.pred[id.index])
            nodes[phi[id.index]].inputs.emplace(pred, outgoing[pred.index]);

    for (const auto& access : nodes) if (access.kind == Kind::Use) {
        const auto& i = instruction(f, access);
        if (i.op != Op::LoadSlot || !privateSlot(i.slot)) continue;
        const auto& last = nodes[clobber(f, access)];
        if (last.kind != Kind::Def) continue;
        const auto& store = instruction(f, last);
        if (store.op == Op::StoreSlot && store.slot == i.slot && !store.breakpoint)
            stored[i.result.index] = store.args[0];
    }

    // SSA definitions dominate uses. Keep an opaque SSA pointer as its own
    // base, but never infer two different opaque pointers are disjoint.
    std::vector<const Instruction*> constants(f.values.size());
    for (auto p : f.params) if (f.type(p) == ValueType::Ptr) pointers[p.index].root = p;
    size_t epoch = 0;
    for (auto id : cfg.rpo) {
        ++epoch;
        const auto& block = f.get(id);
        for (const auto& p : block.phis) if (f.type(p.result) == ValueType::Ptr)
            pointers[p.result.index].root = p.result;
        for (const auto& i : block.instructions) {
            if (lifetimeBarrier(i)) ++epoch;
            if (i.op == Op::ConstI32) constants[i.result.index] = &i;
            if (i.type != ValueType::Ptr) continue;
            Address& address = pointers[i.result.index];
            address.root = i.result;
            if (auto v = stored[i.result.index]) address = pointers[v.index];
            else if ((i.op == Op::Copy || i.op == Op::BitCast) && f.type(i.args[0]) == ValueType::Ptr)
                address = pointers[i.args[0].index];
            else if (i.op == Op::PtrAdd) {
                address = pointers[i.args[0].index];
                const auto* delta = constants[i.args[1].index];
                if (!delta) address = {};
                else {
                    const int64_t offset = int64_t(address.offset) + delta->bits;
                    if (offset < INT32_MIN || offset > INT32_MAX) address = {};
                    else address.offset = int32_t(offset);
                }
            } else if (i.op == Op::Call && i.ownership == Ownership::Allocate && !i.args.empty()) {
                if (auto* size = constants[i.args[0].index])
                    allocations[i.result.index] = {size->bits, epoch};
            }
        }
    }
}

bool MemorySSA::privateSlot(SlotId slot) const {
    return slot && slot.owner == owner.index && local.at(slot.index);
}
ValueId MemorySSA::storedValue(ValueId v) const {
    if (!v || v.owner != owner.index) throw std::logic_error("foreign MemorySSA value");
    return stored.at(v.index);
}
ValueId MemorySSA::base(ValueId v) const {
    if (!v || v.owner != owner.index) throw std::logic_error("foreign MemorySSA pointer");
    return pointers.at(v.index).root;
}
ValueId MemorySSA::exactPointer(ValueId v) const {
    auto root = base(v);
    return pointers[v.index].offset == 0 ? root : ValueId{};
}
bool MemorySSA::inBounds(ValueId v, int width) const {
    auto root = base(v);
    auto offset = pointers[v.index].offset;
    return root && offset >= 0 && width > 0 && int64_t(offset) + width <= allocations[root.index].bytes;
}

bool MemorySSA::disjoint(const Instruction& read, const Instruction& def) const {
    if (def.breakpoint) return false;
    if (read.op == Op::LoadSlot && privateSlot(read.slot))
        return def.op != Op::StoreSlot || read.slot != def.slot;
    if (def.op == Op::StoreSlot) return privateSlot(def.slot);
    // Pinning changes the VM's auxiliary protection state, never payload
    // bytes. Other calls may affect headers, collect or run destructors.
    if (def.op == Op::Call)
        return def.ownership == Ownership::Pin || def.ownership == Ownership::Unpin;
    if (def.op != Op::Store) return false;
    const auto p = read.args[0], q = def.args[0];
    const auto& a = pointers[p.index];
    const auto& b = pointers[q.index];
    if (!a.root || !b.root) return false;
    if (a.root == b.root) {
        // Pointer arithmetic uses 32-bit words. Reject offsets whose
        // difference may wrap around and overlap on the other side.
        const int64_t delta = int64_t(b.offset) - a.offset;
        if (delta < INT32_MIN || delta > INT32_MAX) return false;
        return delta >= read.width || -delta >= def.width;
    }
    return inBounds(p, read.width) && inBounds(q, def.width) &&
           allocations[a.root.index].epoch == allocations[b.root.index].epoch;
}

size_t MemorySSA::clobber(const Function& f, const Access& use) const {
    const auto& read = instruction(f, use);
    size_t version = use.defining;
    // Stop conservatively at a merge or the search budget. This bounds
    // compile time for long runs of stores to many independent locations.
    for (int n = 0; n < 128 && nodes[version].kind == Kind::Def; ++n) {
        const auto& def = nodes[version];
        if (!disjoint(read, instruction(f, def))) break;
        version = def.defining;
    }
    return version;
}

void MemorySSA::verify(const Function& f) const {
    if (owner != f.symbol || fingerprint != analysisFingerprint(f))
        throw std::logic_error("stale or foreign MemorySSA");
    ControlFlow cfg(f);
    std::vector<size_t> phi(f.blocks.size()), outgoing(f.blocks.size());
    for (size_t k = 1; k < nodes.size(); ++k) {
        auto& a = nodes[k];
        f.get(a.block);
        if (a.kind == Kind::Phi) phi[a.block.index] = k;
        else if (a.defining >= k || nodes[a.defining].kind == Kind::Use ||
                 !cfg.dominates(nodes[a.defining].block, a.block))
            throw std::logic_error("non-dominating memory definition");
    }
    size_t next = 1;
    while (next < nodes.size() && nodes[next].kind == Kind::Phi) ++next;
    for (auto id : cfg.rpo) {
        size_t state = phi[id.index] ? phi[id.index] : outgoing[cfg.idom[id.index].index];
        const auto& code = f.get(id).instructions;
        for (int pos = 0; pos < int(code.size()); ++pos) {
            const auto& i = code[pos];
            if (!definesMemory(i) && !i.effects().readsMemory) continue;
            const auto& a = nodes.at(next);
            if (a.block != id || a.position != pos || a.defining != state ||
                a.kind != (definesMemory(i) ? Kind::Def : Kind::Use))
                throw std::logic_error("incorrect MemorySSA dependency");
            if (a.kind == Kind::Def) state = next;
            ++next;
        }
        outgoing[id.index] = state;
    }
    if (next != nodes.size()) throw std::logic_error("extra MemorySSA access");
    for (auto id : cfg.rpo) {
        const auto& preds = cfg.pred[id.index];
        for (auto pred : preds) {
            if (phi[id.index]) {
                auto& inputs = nodes[phi[id.index]].inputs;
                if (inputs.size() != preds.size() || inputs.at(pred) != outgoing[pred.index])
                    throw std::logic_error("incorrect MemoryPhi input");
            } else if (cfg.reachable(pred) && outgoing[pred.index] != outgoing[cfg.idom[id.index].index] &&
                       preds.size() > 1)
                throw std::logic_error("missing MemoryPhi");
        }
    }
}

void MemorySSA::dump(std::ostream& out) const {
    out << "MemorySSA function #" << owner.index << '\n';
    for (size_t k = 0; k < nodes.size(); ++k) {
        const auto& a = nodes[k];
        out << "  m" << k << " B" << a.block.index;
        if (a.kind == Kind::LiveOnEntry) out << " LiveOnEntry";
        else if (a.kind == Kind::Phi) {
            out << " MemoryPhi";
            for (auto [b, v] : a.inputs) out << " [B" << b.index << ":m" << v << ']';
        } else out << " #" << a.position << (a.kind == Kind::Def ? " MemoryDef" : " MemoryUse")
                   << " m" << a.defining;
        out << '\n';
    }
}

int optimizeMemory(Function& f, PassStats& stats) {
    int reads = 0;
    for (const auto& block : f.blocks) if (!block.removed)
        for (const auto& i : block.instructions) if (i.op == Op::Load && !i.breakpoint) ++reads;
    if (reads < 2) {
        if (reads) {
            ++stats.candidates;
            stats.reject("no-dominating-read");
        }
        return 0;
    }
    MemorySSA memory(f);
    ControlFlow cfg(f);
    using Key = std::tuple<ValueId, int32_t, int, int, ValueType, size_t>;
    std::map<Key, std::pair<BlockId, ValueId>> previous;
    Replacements aliases(f.values.size());
    int changes = 0;
    for (auto& use : memory.nodes) {
        if (use.kind != MemorySSA::Kind::Use) continue;
        const auto& i = instruction(f, use);
        if (i.op != Op::Load) continue;
        ++stats.candidates;
        const auto& a = memory.pointers[i.args[0].index];
        if (!a.root) {
            stats.reject("dynamic-address");
            continue;
        }
        auto& prior = previous[{a.root, a.offset, i.width, i.alignment, i.type, memory.clobber(f, use)}];
        if (prior.first && cfg.dominates(prior.first, use.block)) {
            aliases[i.result.index] = prior.second;
            ++changes;
        } else {
            prior = {use.block, i.result};
            stats.reject("no-dominating-read");
        }
    }
    if (changes) {
        rewrite(f, aliases);
        for (auto& block : f.blocks) if (!block.removed) {
            auto& code = block.instructions;
            code.erase(std::remove_if(code.begin(), code.end(), [&](const Instruction& i) {
                return i.result && aliases[i.result.index];
            }), code.end());
        }
    }
    stats.applied += changes;
    return changes;
}
} // namespace dumlet::backend
