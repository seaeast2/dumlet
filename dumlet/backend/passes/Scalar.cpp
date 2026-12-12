#include "Passes.h"
#include <algorithm>
#include <climits>
#include <deque>
#include <tuple>

namespace dumlet::backend {
namespace {
using T = ValueType;
enum class State { Unknown, Known, Varying, WouldTrap };
struct Constant {
    State state = State::Unknown;
    int32_t bits = 0;
    bool merge(Constant next) {
        if (next.state == State::WouldTrap) next.state = State::Varying;
        if (state == State::Varying || next.state == State::Unknown) return false;
        if (state == State::Known) {
            if (next.state == State::Known && next.bits == bits) return false;
            state = State::Varying;
        } else *this = next;
        return true;
    }
};
constexpr Constant varying{State::Varying}, trap{State::WouldTrap};
Constant known(int64_t n) {
    if (n < INT32_MIN || n > INT32_MAX) return varying;
    return {State::Known,int32_t(n)};
}
Constant evaluate(const Function& f, const Instruction& i, const std::vector<Constant>& values) {
    if (i.op == Op::ConstI32) return known(i.bits);
    if (i.type != T::I32 || i.args.empty() || i.args.size()>2 || i.effects().readsMemory)
        return varying;
    if (f.type(i.args[0]) != T::I32) return varying;
    auto a = values[i.args[0].index];
    auto b = i.args.size()==2 ? values[i.args[1].index] : known(0);
    if (a.state==State::Varying || b.state==State::Varying) return varying;
    if (a.state!=State::Known || b.state!=State::Known) return {};
    int64_t x=a.bits, y=b.bits;
    switch (i.op) {
    case Op::Copy: return a;
    case Op::Add: return known(x+y);
    case Op::Sub: return known(x-y);
    case Op::Mul: return known(x*y);
    case Op::Div: case Op::Rem:
        if (!y || (x==INT32_MIN && y==-1)) return trap;
        return known(i.op==Op::Rem ? x%y : x/y);
    case Op::Neg: return known(-x);
    case Op::Not: return known(~x);
    case Op::And: return known(x&y);
    case Op::Or: return known(x|y);
    case Op::Xor: return known(x^y);
    case Op::Shl: case Op::Shr:
        if (y < 0 || y >= 32 || x < 0) return varying;
        return known(i.op==Op::Shl ? x<<y : x>>y);
    case Op::Compare:
        switch (i.pred) {
        case Predicate::Eq:return known(x==y);
        case Predicate::Ne:return known(x!=y);
        case Predicate::Lt:return known(x<y);
        case Predicate::Le:return known(x<=y);
        case Predicate::Gt:return known(x>y);
        case Predicate::Ge:return known(x>=y);
        }
        break;
    default: break;
    }
    return varying;
}
bool fold(Instruction& i, Constant c) {
    if (c.state!=State::Known || i.op==Op::ConstI32 || i.breakpoint) return false;
    i.op = Op::ConstI32;
    i.bits = c.bits;
    i.pred = Predicate::Eq;
    i.args.clear();
    return true;
}
bool pure(const Instruction& i) {
    auto e=i.effects();
    return !i.breakpoint && !e.hasSideEffects && !e.readsMemory && !e.writesMemory && !e.mayTrap;
}
} // namespace

int propagate(Function& f) {
    Replacements aliases(f.values.size());
    std::vector<Constant> values(f.values.size());
    int changed = 0;
    for (auto b : ControlFlow(f).rpo) for (auto& i : f.get(b).instructions) {
        if (!i.result || i.breakpoint) continue;
        for (auto& a : i.args) a=resolve(aliases,a);
        auto c=evaluate(f,i,values);
        values[i.result.index] = c;
        if (fold(i,c)) { ++changed; continue; }
        ValueId pick;
        if (i.op == Op::Copy) pick=i.args[0];
        if (i.args.size()==2 && i.type==T::I32) {
            const bool add=i.op==Op::Add, mul=i.op==Op::Mul;
            auto identity = [&](ValueId a) {
                auto k=values[a.index];
                return k.state==State::Known && ((k.bits==0 && (add || i.op==Op::Sub)) || (k.bits==1 && mul));
            };
            if (identity(i.args[1])) pick=i.args[0];
            if ((add || mul) && identity(i.args[0])) pick=i.args[1];
        }
        if (pick) { aliases[i.result.index]=pick; ++changed; }
    }
    rewrite(f,aliases);
    return changed;
}

int sccp(Function& f) {
    // Monotone lattice. Revisit users only after their inputs change.
    using Edge = std::pair<BlockId,BlockId>;
    std::set<Edge> active;
    std::deque<Edge> edges;
    std::vector<bool> queued(f.blocks.size()), executable(f.blocks.size());
    std::deque<BlockId> pending;
    std::vector<Constant> values(f.values.size());
    std::vector<std::vector<BlockId>> users(values.size());
    for (auto v : f.params) values[v.index] = varying;
    for (auto& b : f.blocks) if (!b.removed) {
        auto use=[&](ValueId v){users[v.index].push_back(b.id);};
        for (auto& p : b.phis) for (auto& x : p.inputs) use(x.second);
        for (auto& i : b.instructions) for (auto v : i.args) use(v);
        for (auto v : b.term.args) use(v);
    }
    auto enqueue = [&](BlockId b) {
        if (executable[b.index] && !queued[b.index]) {
            pending.push_back(b);
            queued[b.index] = true;
        }
    };
    auto update = [&](ValueId v, Constant c) {
        if (values[v.index].merge(c)) for (auto id : users[v.index]) enqueue(id);
    };
    edges.emplace_back(BlockId{},f.entry);
    for (;;) {
        while (!edges.empty() || !pending.empty()) {
            while (!edges.empty()) {
                auto edge=edges.front();
                edges.pop_front();
                if (active.insert(edge).second) {
                    executable[edge.second.index] = true;
                    enqueue(edge.second);
                }
            }
            if (pending.empty()) continue;
            auto id=pending.front();
            pending.pop_front();
            queued[id.index]=false;
            auto& b=f.get(id);
            for (auto& p : b.phis) for (auto [from,v] : p.inputs)
                if (active.count({from,id})) update(p.result,values[v.index]);
            for (auto& i : b.instructions) if (i.result) update(i.result,evaluate(f,i,values));
            auto& t=b.term;
            if (t.op==Op::Jump) edges.emplace_back(id,t.yes);
            if (t.op!=Op::Branch) continue;
            auto c=values[t.args[0].index];
            if (c.state==State::Known) edges.emplace_back(id,c.bits?t.yes:t.no);
            else if (c.state==State::Varying) {
                edges.emplace_back(id,t.yes);
                edges.emplace_back(id,t.no);
            }
        }
        for (auto& b : f.blocks) if (executable[b.id.index] && b.term.op==Op::Branch) {
            auto v=b.term.args[0];
            if (values[v.index].state==State::Unknown) update(v,varying);
        }
        if (pending.empty()) break;
    }
    int changes=0;
    for (auto& b : f.blocks) if (executable[b.id.index]) {
        for (auto& i : b.instructions) if (i.result && fold(i,values[i.result.index])) ++changes;
        auto& t=b.term;
        if (t.op==Op::Branch) {
            auto c=values[t.args[0].index];
            if (c.state==State::Known) {
                t.op=Op::Jump;
                t.yes=c.bits?t.yes:t.no;
                t.no={};
                t.args.clear();
                ++changes;
            }
        }
    }
    return changes+prune(f);
}

int simplify(Function& f) {
    int changes=prune(f);
    Replacements aliases(f.values.size());
    ControlFlow cfg(f);
    for (auto id : cfg.rpo) {
        auto& phis=f.get(id).phis;
        phis.erase(std::remove_if(phis.begin(),phis.end(),[&](const Phi& p){
            ValueId common;
            for (auto [edge,v] : p.inputs) {
                auto value=resolve(aliases,v);
                if (value==p.result) continue;
                if (common && value!=common) return false;
                common=value;
            }
            if (!common) return false;
            aliases[p.result.index]=common;
            ++changes;
            return true;
        }),phis.end());
    }
    rewrite(f,aliases);
    // Only merge single-entry straight-line chains. Transfer outgoing Phi keys.
    for (auto id : cfg.rpo) {
        if (f.blocks[id.index].removed) continue;
        auto& b=f.get(id);
        while (b.term.op==Op::Jump && !b.term.breakpoint) {
            auto next=b.term.yes;
            if (next==f.entry || next==id || cfg.pred[next.index].size()!=1) break;
            auto& s=f.get(next);
            if (!s.phis.empty()) break;
            b.instructions.insert(b.instructions.end(),std::make_move_iterator(s.instructions.begin()),
                                  std::make_move_iterator(s.instructions.end()));
            b.term=std::move(s.term);
            s.removed=true;
            for (auto to : cfg.succ[next.index]) for (auto& phi : f.get(to).phis) {
                auto edge=phi.inputs.extract(next);
                edge.key()=id;
                phi.inputs.insert(std::move(edge));
            }
            ++changes;
        }
    }
    return changes;
}

int eliminateDead(Function& f) {
    std::vector<bool> live(f.values.size());
    std::vector<std::vector<ValueId>> dependencies(f.values.size());
    std::vector<ValueId> roots;
    auto require = [&](const Instruction& i){
        roots.insert(roots.end(),i.args.begin(),i.args.end());
        if (i.result) roots.push_back(i.result);
    };
    for (auto& b : f.blocks) if (!b.removed) {
        for (auto& p : b.phis) for (auto& edge : p.inputs)
            dependencies[p.result.index].push_back(edge.second);
        for (auto& i : b.instructions) {
            if (i.result) dependencies[i.result.index]=i.args;
            if (!pure(i) && !(i.op==Op::LoadSlot && !i.breakpoint)) require(i);
        }
        require(b.term);
    }
    while (!roots.empty()) {
        int k=roots.back().index;
        roots.pop_back();
        if (live[k]) continue;
        live[k]=true;
        roots.insert(roots.end(),dependencies[k].begin(),dependencies[k].end());
    }
    int changes=0;
    auto sweep = [&](auto& code){
        auto end=std::remove_if(code.begin(),code.end(),[&](const auto& i){
            return i.result && !live[i.result.index];
        });
        changes += int(code.end()-end);
        code.erase(end,code.end());
    };
    for (auto& b : f.blocks) if (!b.removed) { sweep(b.phis); sweep(b.instructions); }
    return changes;
}

int numberExpressions(Function& f, bool global) {
    using Key=std::tuple<Op,T,Predicate,int32_t,SymbolId,SlotId,std::vector<ValueId>>;
    std::map<Key,ValueId> table;
    ControlFlow cfg(f);
    Replacements aliases(f.values.size());
    int changes=0;
    std::vector<Key> inserted;
    struct Visit { BlockId id; size_t depth; bool leaving; };
    std::vector<Visit> work{{f.entry,0,false}};
    while (!work.empty()) {
        auto visit=work.back();
        work.pop_back();
        if (visit.leaving) {
            while (inserted.size()>visit.depth) {
                table.erase(inserted.back());
                inserted.pop_back();
            }
            continue;
        }
        size_t depth=inserted.size();
        auto& code=f.get(visit.id).instructions;
        code.erase(std::remove_if(code.begin(),code.end(),[&](const Instruction& i){
            if (!pure(i) || !i.result) return false;
            auto args=i.args;
            for (auto& a : args) a=resolve(aliases,a);
            if (i.type==T::I32 && (i.op==Op::Add || i.op==Op::Mul || i.op==Op::Or ||
                i.op==Op::And || i.op==Op::Xor) && args[1]<args[0]) std::swap(args[0],args[1]);
            Key key{i.op,i.type,i.pred,i.bits,i.symbol,i.slot,std::move(args)};
            auto found=table.emplace(key,i.result);
            if (found.second) { inserted.push_back(std::move(key)); return false; }
            aliases[i.result.index]=found.first->second;
            ++changes;
            return true;
        }),code.end());
        if (global) work.push_back({visit.id,depth,true});
        else {table.clear();inserted.clear();}
        for (auto c : cfg.children[visit.id.index]) work.push_back({c,0,false});
    }
    rewrite(f,aliases);
    return changes;
}
} // namespace dumlet::backend
