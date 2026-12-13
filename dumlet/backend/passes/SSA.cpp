#include "Passes.h"
#include <algorithm>
#include <stdexcept>

namespace dumlet::backend {
ValueId resolve(const Replacements& map, ValueId v) {
    size_t hops = 0;
    while (map.at(v.index)) {
        if (++hops > map.size()) throw std::logic_error("cyclic replacement");
        v = map[v.index];
    }
    return v;
}
void rewrite(Function& f, const Replacements& map) {
    auto replace = [&](ValueId& v){ v = resolve(map,v); };
    for (auto& b : f.blocks) if (!b.removed) {
        for (auto& p : b.phis) for (auto& pair : p.inputs) replace(pair.second);
        for (auto& i : b.instructions) for (auto& v : i.args) replace(v);
        for (auto& v : b.term.args) replace(v);
    }
}
int prune(Function& f) {
    ControlFlow cfg(f);
    int changed = 0;
    for (auto& b : f.blocks) if (!b.removed) {
        if (!cfg.reachable(b.id)) {
            b.removed = true;
            ++changed;
        } else for (auto& p : b.phis) {
            auto& pred = cfg.pred[b.id.index];
            for (auto it=p.inputs.begin(); it!=p.inputs.end();) {
                if (!cfg.reachable(it->first) || std::find(pred.begin(),pred.end(),it->first)==pred.end())
                    it = p.inputs.erase(it);
                else ++it;
            }
        }
    }
    return changed;
}

namespace {
// A slot needs a definition on every incoming path. Backward liveness
// restricts placement to joins whose incoming value can actually be read.
bool place(Function& f, const ControlFlow& cfg, SlotId slot) {
    const size_t n = f.blocks.size();
    std::vector<bool> writes(n), reads(n), initialized(n,true), live(n);
    std::vector<BlockId> work;
    for (auto id : cfg.rpo) {
        int k = id.index;
        for (auto& i : f.get(id).instructions) if (i.slot == slot) {
            if (i.op == Op::StoreSlot) writes[k] = true;
            else if (i.op == Op::LoadSlot && !writes[k]) reads[k] = true;
            if (i.op == Op::AddressOfSlot || i.breakpoint || i.width != 4 || i.alignment != 4)
                return false;
        }
        if (writes[k]) work.push_back(id);
    }
    bool changed;
    do {
        changed = false;
        for (auto id : cfg.rpo) {
            int k = id.index;
            if (!initialized[k]) continue;
            if (id == f.entry || std::any_of(cfg.pred[k].begin(),cfg.pred[k].end(),
                [&](BlockId p){return !writes[p.index] && !initialized[p.index];})) {
                initialized[k] = false;
                changed = true;
            }
        }
    } while (changed);
    for (auto b : cfg.rpo) if (reads[b.index] && !initialized[b.index]) return false;
    do {
        changed = false;
        for (auto it = cfg.rpo.rbegin(); it != cfg.rpo.rend(); ++it) {
            int k = it->index;
            if (!live[k] && (reads[k] || (!writes[k] && std::any_of(cfg.succ[k].begin(),
                cfg.succ[k].end(), [&](BlockId s){return live[s.index];})))) {
                live[k] = true;
                changed = true;
            }
        }
    } while (changed);
    std::vector<bool> inserted(n);
    while (!work.empty()) {
        auto id = work.back();
        work.pop_back();
        for (auto dest : cfg.frontier[id.index]) if (live[dest.index] && !inserted[dest.index]) {
            inserted[dest.index] = true;
            auto& b = f.get(dest);
            const auto& s = f.slots[slot.index];
            b.phis.push_back({f.value(s.type),slot,{},s.declaration});
            work.push_back(dest);
        }
    }
    return true;
}
int promoteSlots(Function& f, PassStats* pointers) {
    prune(f);
    if (!ControlFlow(f).pred[f.entry.index].empty()) {
        const auto old = f.entry;
        f.entry = f.addBlock();
        auto& t = f.get(f.entry).term;
        t.op = Op::Jump;
        t.yes = old;
    }
    ControlFlow cfg(f);
    int promoted = 0;
    for (int i=0; i<int(f.slots.size()); ++i) {
        auto& s = f.slots[i];
        if ((s.type == ValueType::Ptr) != bool(pointers) || s.promoted) continue;
        if (pointers) {
            ++pointers->candidates;
            if (s.ownership != SlotOwnership::Borrowed || s.frameObject) {
                pointers->reject("ownership");
                continue;
            }
        }
        if (s.pinned || s.exposed || s.frameObject) {
            if (pointers) pointers->reject("pinned-or-exposed");
            continue;
        }
        if (place(f,cfg,{i,f.symbol.index})) {
            s.promoted = true;
            ++promoted;
        } else if (pointers) pointers->reject("address-or-initialization");
    }
    if (!promoted) return 0;
    Replacements aliases(f.values.size());
    std::vector<ValueId> current(f.slots.size());
    std::vector<std::pair<int,ValueId>> history;
    struct Visit { BlockId block; size_t restore; bool leaving; };
    std::vector<Visit> work{{f.entry,0,false}};
    auto assign = [&](SlotId slot, ValueId v) {
        history.emplace_back(slot.index,current[slot.index]);
        current[slot.index] = v;
    };
    while (!work.empty()) {
        auto visit = work.back();
        work.pop_back();
        if (visit.leaving) {
            while (history.size() > visit.restore) {
                auto [slot,v] = history.back();
                current[slot] = v;
                history.pop_back();
            }
            continue;
        }
        auto& b = f.get(visit.block);
        work.push_back({b.id,history.size(),true});
        auto selected = [&](const Phi& p) {
            return p.slot && (f.type(p.result) == ValueType::Ptr) == bool(pointers);
        };
        for (auto& p : b.phis) if (selected(p)) assign(p.slot,p.result);
        auto& code = b.instructions;
        code.erase(std::remove_if(code.begin(),code.end(),[&](const Instruction& i) {
            if (!i.slot || !f.slots[i.slot.index].promoted) return false;
            if (i.op == Op::StoreSlot) assign(i.slot,resolve(aliases,i.args.front()));
            else if (i.op == Op::LoadSlot && current[i.slot.index])
                aliases[i.result.index] = current[i.slot.index];
            else throw std::logic_error("invalid promoted access");
            return true;
        }),code.end());
        for (auto next : cfg.succ[b.id.index])
            for (auto& p : f.get(next).phis) if (selected(p))
                p.inputs.emplace(b.id,current[p.slot.index]);
        for (auto c : cfg.children[b.id.index]) work.push_back({c,0,false});
    }
    rewrite(f,aliases);
    return promoted;
}
} // namespace

int promote(Function& f) {
    return promoteSlots(f, nullptr);
}

int promotePointers(Function& f, PassStats& stats) {
    if (std::none_of(f.slots.begin(), f.slots.end(), [](const Slot& s) {
        return s.type == ValueType::Ptr && !s.promoted;
    })) return 0;
    int changes = promoteSlots(f, &stats);
    stats.applied += changes;
    return changes;
}

int eliminatePhi(Function& f) {
    std::map<std::pair<BlockId,BlockId>,Copies> edges;
    for (auto& b : f.blocks) if (!b.removed)
        for (auto& p : b.phis) for (auto [from,v] : p.inputs)
            edges[{from,b.id}].emplace_back(p.result,v);
    if (edges.empty()) return 0;
    ControlFlow cfg(f);
    for (auto& edge : edges) {
        auto [from,to] = edge.first;
        if (cfg.succ[from.index].size()==1) f.get(from).exitCopies = std::move(edge.second);
        else if (cfg.pred[to.index].size()==1) f.get(to).entryCopies = std::move(edge.second);
        else {
            BlockId mid = f.addBlock();
            redirect(f.get(from).term,to,mid);
            auto& split = f.get(mid);
            split.term.op = Op::Jump;
            split.term.span = f.get(from).term.span;
            split.term.yes = to;
            split.exitCopies = std::move(edge.second);
            for (auto& p : f.get(to).phis) {
                auto node = p.inputs.extract(from);
                node.key() = mid;
                p.inputs.insert(std::move(node));
            }
        }
    }
    for (auto& b : f.blocks) b.phis.clear();
    return int(edges.size());
}
} // namespace dumlet::backend
