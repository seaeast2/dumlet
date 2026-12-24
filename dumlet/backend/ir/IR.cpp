#include "IR.h"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace dumlet::backend {
using T = ValueType;

Effects Instruction::effects() const {
    switch (op) {
    case Op::TaskCreate: case Op::Await: case Op::TaskComplete:
    case Op::Call: case Op::CallIndirect: return {true,true,true,true};
    case Op::Load: return {true,false,true,false};
    case Op::Store: return {false,true,true,true};
    case Op::LoadSlot: return {true,false,false,false};
    case Op::StoreSlot: return {false,true,false,true};
    case Op::Jump: case Op::Branch: case Op::Return: return {false,false,false,true};
    case Op::Rem: case Op::Div: case Op::FloatToInt:
    case Op::Shr: case Op::Shl: return {false,false,true,false};
    default: return {};
    }
}

ValueType Function::type(ValueId v) const {
    if (!v || v.owner != symbol.index) throw std::logic_error("invalid/foreign value");
    return values.at(v.index);
}
ValueId Function::value(ValueType t) {
    if (t == T::Void) throw std::logic_error("Void value");
    ValueId v{int(values.size()), symbol.index};
    values.push_back(t);
    return v;
}
BlockId Function::addBlock() {
    BlockId b{int(blocks.size()), symbol.index};
    blocks.push_back(BasicBlock{b});
    return b;
}
const BasicBlock& Function::get(BlockId b) const {
    if (!b || b.owner != symbol.index || b.index >= int(blocks.size()) ||
        blocks[b.index].removed || blocks[b.index].id != b)
        throw std::logic_error("invalid/removed block B" + std::to_string(b.index));
    return blocks[b.index];
}
BasicBlock& Function::get(BlockId b) {
    return const_cast<BasicBlock&>(std::as_const(*this).get(b));
}

const Symbol& Module::get(SymbolId s) const {
    if (!s || s.owner != -1 || s.index >= int(symbols.size()))
        throw std::logic_error("undefined symbol #" + std::to_string(s.index));
    return symbols[s.index];
}
SymbolId Module::declare(Symbol s) {
    SymbolId id{int(symbols.size())};
    if (s.name.empty()) throw std::logic_error("empty symbol");
    auto entry = names.emplace(s.name, id);
    if (!entry.second) {
        const auto& old = get(entry.first->second);
        if (!old.isFunction || !s.isFunction || !(old.signature == s.signature))
            throw std::logic_error("conflicting declaration: " + s.name);
        return entry.first->second;
    }
    symbols.push_back(std::move(s));
    return id;
}
SymbolId Module::declareFunction(const std::string& name, Signature sig) {
    return declare({name, std::move(sig), true, true});
}
SymbolId Module::declareData(const std::string& name) { return declare({name}); }
Function& Module::define(SymbolId id) {
    const Symbol& s = get(id);
    if (!s.isFunction || !s.external) throw std::logic_error("invalid redefinition: " + s.name);
    symbols[id.index].external = false;
    Function& f = functions.emplace_back();
    f.symbol = id;
    f.entry = f.addBlock();
    for (auto type : s.signature.params) f.params.push_back(f.value(type));
    return f;
}

SlotId IRBuilder::slot(ValueType t, std::string name, bool pinned) {
    if (t == T::Void) throw std::logic_error("Void slot");
    SlotId s{int(f.slots.size()), f.symbol.index};
    auto& slot = f.slots.emplace_back(Slot{t, std::move(name), pinned});
    slot.declaration = span;
    return s;
}
Instruction IRBuilder::make(Op op, T t, std::vector<ValueId> args) {
    if (terminated()) throw std::logic_error("instruction after terminator");
    Instruction i;
    i.op = op;
    i.type = t;
    if (t != T::Void) i.result = f.value(t);
    i.args = std::move(args);
    i.span = span;
    i.breakpoint = std::exchange(breakpoint, false);
    return i;
}
ValueId IRBuilder::emit(Op op, T t, std::vector<ValueId> args) {
    if (op == Op::Invalid || terminator(op)) throw std::logic_error("expected ordinary instruction");
    return f.get(insertion).instructions.emplace_back(make(op,t,std::move(args))).result;
}
ValueId IRBuilder::integer(int32_t bits) {
    auto v = emit(Op::ConstI32,T::I32);
    last().bits = bits;
    return v;
}
ValueId IRBuilder::floating(float x) {
    auto v = emit(Op::ConstF32,T::F32);
    static_assert(sizeof(x) == sizeof(last().bits));
    std::memcpy(&last().bits,&x,sizeof(x));
    return v;
}
ValueId IRBuilder::address(SymbolId id) {
    auto v = emit(Op::SymbolAddr,T::Ptr);
    last().symbol = id;
    return v;
}
ValueId IRBuilder::load(SlotId id) {
    auto v = emit(Op::LoadSlot,f.slots.at(id.index).type);
    last().slot = id;
    return v;
}
void IRBuilder::store(SlotId id, ValueId value) {
    emit(Op::StoreSlot,T::Void,{value});
    last().slot = id;
}
ValueId IRBuilder::compare(Predicate p, ValueId a, ValueId b) {
    auto v = emit(Op::Compare,T::I32,{a,b});
    last().pred = p;
    return v;
}
ValueId IRBuilder::call(SymbolId id, std::vector<ValueId> args) {
    auto v = emit(Op::Call,module.get(id).signature.result,std::move(args));
    last().symbol = id;
    return v;
}
ValueId IRBuilder::indirect(ValueId address, Signature sig, std::vector<ValueId> args) {
    args.insert(args.begin(),address);
    auto v = emit(Op::CallIndirect,sig.result,std::move(args));
    last().signature = std::move(sig);
    return v;
}
Instruction& IRBuilder::end(Op op, std::vector<ValueId> args) {
    return f.get(insertion).term = make(op,T::Void,std::move(args));
}
void IRBuilder::jump(BlockId to) { end(Op::Jump,{}).yes = to; }
void IRBuilder::branch(ValueId cond, BlockId yes, BlockId no) {
    if (yes == no) return jump(yes);
    auto& i = end(Op::Branch,{cond});
    i.yes = yes;
    i.no = no;
}
void IRBuilder::ret(ValueId v) { end(Op::Return,v ? std::vector<ValueId>{v} : std::vector<ValueId>{}); }

void redirect(Instruction& term, BlockId from, BlockId to) {
    if (term.yes == from) term.yes = to;
    if (term.no == from) term.no = to;
    if (term.op == Op::Branch && term.yes == term.no) {
        term.op = Op::Jump;
        term.args.clear();
        term.no = {};
    }
}

ControlFlow::ControlFlow(const Function& f) {
    const size_t n = f.blocks.size();
    succ.resize(n); pred.resize(n); children.resize(n); frontier.resize(n);
    idom.resize(n); rank.assign(n,-1); pre.resize(n); post.resize(n);
    f.get(f.entry);
    for (auto& b : f.blocks) if (!b.removed) {
        auto edge = [&](BlockId to) {
            f.get(to);
            succ.at(b.id.index).push_back(to);
            pred[to.index].push_back(b.id);
        };
        auto& t = b.term;
        if (t.op == Op::Jump || t.op == Op::Branch) edge(t.yes);
        if (t.op == Op::Branch && t.yes != t.no) edge(t.no);
    }
    // Explicit traversal stacks also work for deeply nested generated inputs.
    auto walk = [&](const auto& graph, bool buildOrder) {
        int clock = 0;
        std::vector<std::pair<BlockId,size_t>> path{{f.entry,0}};
        pre[f.entry.index] = ++clock;
        while (!path.empty()) {
            const auto b = path.back().first;
            auto& next = path.back().second;
            if (next == graph[b.index].size()) {
                post[b.index] = ++clock;
                if (buildOrder) rpo.push_back(b);
                path.pop_back();
            } else {
                auto c = graph[b.index][next++];
                if (pre[c.index]) continue;
                pre[c.index] = ++clock;
                path.emplace_back(c,0);
            }
        }
    };
    walk(succ,true);
    std::reverse(rpo.begin(),rpo.end());
    for (int i=0; i<int(rpo.size()); ++i) rank[rpo[i].index] = i;
    idom[f.entry.index] = f.entry;
    bool changed;
    do {
        changed = false;
        for (auto b : rpo) if (b != f.entry) {
            BlockId a;
            for (auto p : pred[b.index]) if (idom[p.index]) {
                if (!a) a = p;
                while (p != a) {
                    if (rank[p.index] > rank[a.index]) p = idom[p.index];
                    else a = idom[a.index];
                }
            }
            if (a != idom[b.index]) { idom[b.index] = a; changed = true; }
        }
    } while (changed);
    for (auto b : rpo) {
        if (b != f.entry) children[idom[b.index].index].push_back(b);
        if (pred[b.index].size() < 2 && b != f.entry) continue;
        for (auto p : pred[b.index]) if (reachable(p)) {
            while (p != idom[b.index] || b == f.entry) {
                auto& df = frontier[p.index];
                if (df.empty() || df.back() != b) df.push_back(b);
                if (p == f.entry) break;
                p = idom[p.index];
            }
        }
    }
    std::fill(pre.begin(),pre.end(),0);
    walk(children,false);
}
bool ControlFlow::dominates(BlockId a, BlockId b) const {
    return reachable(a) && reachable(b) && pre[a.index] <= pre[b.index] && post[b.index] <= post[a.index];
}
} // namespace dumlet::backend
