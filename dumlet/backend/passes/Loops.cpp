#include "Passes.h"
#include <algorithm>
#include <iterator>

namespace dumlet::backend {

// Only full, naturally aligned accesses to private frame words are independent.
// The base of an arbitrary Load/Store is unknown, even for different ValueIds.
int simplifyMemory(Function& f) {
    std::set<SlotId> exposed;
    for (auto& b : f.blocks) if (!b.removed)
        for (auto& i : b.instructions) if (i.op == Op::AddressOfSlot) exposed.insert(i.slot);
    Replacements aliases(f.values.size());
    int changed = 0;
    for (auto& b : f.blocks) if (!b.removed) {
        struct Access { ValueId value; Instruction* store; };
        std::map<SlotId,Access> known;
        for (auto& i : b.instructions) {
            auto effects = i.effects();
            if (i.breakpoint || effects.mayTrap || i.op==Op::Store || i.op==Op::Load) {
                known.clear();
                continue;
            }
            if (i.op!=Op::LoadSlot && i.op!=Op::StoreSlot) continue;
            auto& slot = f.slots[i.slot.index];
            if (slot.exposed || slot.pinned || exposed.count(i.slot) ||
                i.alignment!=4 || i.width!=4 || slot.type==ValueType::Ptr) {
                known.erase(i.slot);
                continue;
            }
            auto& last=known[i.slot];
            if (i.op==Op::StoreSlot) {
                if (last.store) last.store->op=Op::Invalid;
                last={resolve(aliases,i.args.front()),&i};
            } else if (last.value) {
                aliases[i.result.index]=last.value;
                i.op=Op::Invalid;
            } else last={i.result,nullptr};
        }
        auto& code=b.instructions;
        auto end=std::remove_if(code.begin(),code.end(),[](auto& i){return i.op==Op::Invalid;});
        changed+=int(code.end()-end);
        code.erase(end,code.end());
    }
    rewrite(f,aliases);
    return changed;
}

namespace {
using Blocks=std::set<BlockId>;
struct Loop {BlockId header; Blocks body;};

std::vector<Loop> loops(const ControlFlow& cfg) {
    std::map<BlockId,Blocks> grouped;
    for (auto latch : cfg.rpo) for (auto h : cfg.succ[latch.index]) if (cfg.dominates(h,latch)) {
        auto& body=grouped[h];
        body.insert(h);
        std::vector<BlockId> work{latch};
        while (!work.empty()) {
            auto b=work.back();
            work.pop_back();
            if (!body.insert(b).second) continue;
            for (auto p : cfg.pred[b.index]) work.push_back(p);
        }
    }
    std::vector<Loop> result;
    for (auto& [h,body] : grouped) {
        bool legal=true;
        for (auto b : body) if (!cfg.dominates(h,b)) legal=false;
        for (auto& [other,s] : grouped) if (h!=other && !body.count(other) && !s.count(h)) {
            for (auto b : body) if (s.count(b)) legal=false;
        }
        if (legal) result.push_back({h,body});
    }
    std::stable_sort(result.begin(),result.end(),[](auto& a,auto& b){return a.body.size()<b.body.size();});
    return result;
}

BlockId preheader(Function& f, const Loop& loop, const ControlFlow& cfg) {
    std::vector<BlockId> outside;
    for (auto p : cfg.pred[loop.header.index]) if (!loop.body.count(p)) outside.push_back(p);
    if (outside.empty()) return {};
    if (outside.size()==1 && cfg.succ[outside[0].index].size()==1) return outside.front();
    auto id=f.addBlock();
    auto& pre=f.get(id);
    pre.term.op=Op::Jump;
    pre.term.yes=loop.header;
    for (auto p : outside) redirect(f.get(p).term,loop.header,id);
    for (auto& phi : f.get(loop.header).phis) {
        auto value=phi.inputs.at(outside.front());
        if (outside.size()>1) {
            value=f.value(f.type(phi.result));
            auto& merged=pre.phis.emplace_back(Phi{value,phi.slot,{},phi.span});
            for (auto p : outside) merged.inputs.emplace(p,phi.inputs.at(p));
        }
        for (auto p : outside) phi.inputs.erase(p);
        phi.inputs.emplace(id,value);
    }
    return id;
}
bool movable(const Function& f, const Instruction& i) {
    if (i.breakpoint || !i.result || i.type!=ValueType::I32) return false;
    auto e=i.effects();
    if (e.readsMemory || e.writesMemory || e.mayTrap || e.hasSideEffects) return false;
    for (auto v : i.args) if (f.type(v)!=ValueType::I32) return false;
    return true;
}
} // namespace

int moveInvariants(Function& f) {
    int moved=0;
    const auto original=loops(ControlFlow(f));
    for (auto& candidate : original) {
        // An inner loop may just have acquired a new entry in the outer loop.
        ControlFlow cfg(f);
        auto current=loops(cfg);
        auto it=std::find_if(current.begin(),current.end(),[&](auto& x){return x.header==candidate.header;});
        if (it==current.end()) continue;
        auto pre=preheader(f,*it,cfg);
        if (!pre) continue;
        ControlFlow updated(f);
        std::vector<BlockId> definitions(f.values.size());
        for (auto v : f.params) definitions[v.index]=f.entry;
        for (auto id : updated.rpo) {
            auto& b=f.get(id);
            for (auto& p : b.phis) definitions[p.result.index]=id;
            for (auto& i : b.instructions) if (i.result) definitions[i.result.index]=id;
        }
        for (auto id : updated.rpo) if (it->body.count(id)) {
            auto& code=f.get(id).instructions;
            auto end=std::remove_if(code.begin(),code.end(),[&](const Instruction& i){
                if (!movable(f,i)) return false;
                for (auto v : i.args) if (!updated.dominates(definitions.at(v.index),pre)) return false;
                f.get(pre).instructions.push_back(i);
                definitions[i.result.index]=pre;
                ++moved;
                return true;
            });
            code.erase(end,code.end());
        }
    }
    return moved;
}
} // namespace dumlet::backend
