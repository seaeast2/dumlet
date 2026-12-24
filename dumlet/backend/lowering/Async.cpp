#include "../../stdafx.h"
#include "../ir/IR.h"
#include "../../../dvm/dvm_task.h"
#include <algorithm>
#include <set>
#include <sstream>
#include <rapidjson/document.h>
#include <rapidjson/writer.h>
#include <rapidjson/stringbuffer.h>

namespace dumlet::backend {
namespace {
using T = ValueType;

// Before SSA, both mutable slots and expression temporaries can be live.
// Keep their namespaces disjoint. The worklist includes loop back edges.
struct Live {
    std::set<SlotId> slots;
    std::set<ValueId> values;
    bool operator==(const Live& x) const { return slots == x.slots && values == x.values; }
    void merge(const Live& x) {
        slots.insert(x.slots.begin(),x.slots.end());
        values.insert(x.values.begin(),x.values.end());
    }
    void backward(const Instruction& i) {
        if (i.result) values.erase(i.result);
        values.insert(i.args.begin(),i.args.end());
        if (i.op == Op::StoreSlot) slots.erase(i.slot);
        if (i.op == Op::LoadSlot || i.op == Op::AddressOfSlot) slots.insert(i.slot);
    }
};
using Sites = std::map<const Instruction*, Live>;
Sites liveness(const Function& f) {
    ControlFlow cfg(f);
    std::vector<Live> in(f.blocks.size());
    std::set<BlockId> queue;
    for (auto& block : f.blocks) if (!block.removed) queue.insert(block.id);
    Sites sites;
    while (!queue.empty()) {
        auto id = *queue.rbegin();
        queue.erase(id);
        auto& block = f.get(id);
        Live live;
        for (auto next : cfg.succ[id.index]) live.merge(in[next.index]);
        live.backward(block.term);
        for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
            if (it->op == Op::Await) {
                live.values.erase(it->result);
                sites[&*it] = live;
            }
            live.backward(*it);
        }
        if (!(in[id.index] == live)) {
            in[id.index] = std::move(live);
            for (auto pred : cfg.pred[id.index]) queue.insert(pred);
        }
    }
    return sites;
}

// One ABI for every backend. Never pass a VM address as the frame handle.
struct Runtime {
    IRBuilder& b;
    SymbolId api;
    ValueId invoke(int op, ValueId a = {}, ValueId d = {}, ValueId c = {}) {
        return b.call(api,{b.integer(op),a ? a : b.integer(0),d ? d : b.integer(0),c ? c : b.integer(0)});
    }
    ValueId cast(ValueId v, T type) { return type == T::I32 ? v : b.emit(Op::BitCast,type,{v}); }
    ValueId bits(ValueId v, T type) { return type == T::I32 ? v : b.emit(Op::BitCast,T::I32,{v}); }
    void write(ValueId h, int index, ValueId v, T type, int ownership = DA_WRITE) {
        invoke(ownership,h,b.integer(index),bits(v,type));
    }
    ValueId read(ValueId h, int index, T type) { return cast(invoke(DA_READ,h,b.integer(index)),type); }
    void choose(ValueId test, int n, BlockId yes) {
        auto no = b.block();
        b.branch(b.compare(Predicate::Eq,test,b.integer(n)),yes,no);
        b.at(no);
    }
    void invalid(ValueId h) { invoke(DA_INVALID,h); b.ret(); }
};

using DebugWriter = rapidjson::Writer<rapidjson::StringBuffer>;
int resume(Module& m, Function& f, SymbolId api, std::ostream& report, DebugWriter& debug) {
    auto sites = liveness(f);
    SymbolId submit;
    for (auto& block : f.blocks) if (!block.removed)
        for (auto& i : block.instructions)
            if (i.op == Op::Call && m.get(i.symbol).role == AsyncRole::Submit)
                submit = m.declareFunction("da_submit_increment",{T::I32,{T::I32}});
    auto& sym = m.symbols.at(f.symbol.index);
    int fields = int(f.params.size());
    std::map<SlotId,int> layout;
    std::map<ValueId,SlotId> spills;
    std::map<SlotId,int> managed;
    std::map<ValueId,int> owned, uses;
    for (auto& block : f.blocks) if (!block.removed) {
        for (auto& i : block.instructions) for (auto arg : i.args) ++uses[arg];
        for (auto arg : block.term.args) ++uses[arg];
    }
    std::set<ValueId> addresses;
    std::map<ValueId,SymbolId> immutable;
    std::map<SlotId,SymbolId> rematerialize;
    std::vector<const Instruction*> order;
    ValueId mark;
    SymbolId drain;
    for (auto& block : f.blocks) if (!block.removed) {
        if (!block.phis.empty()) throw std::logic_error("async lowering must precede SSA");
        for (auto& i : block.instructions) {
            if (i.op == Op::SymbolAddr) immutable[i.result] = i.symbol;
            if (i.op == Op::Await) order.push_back(&i);
            if (i.op == Op::PtrAdd && f.manualObjects.count(i.args.front()))
                f.manualObjects.insert(i.result);
            if (i.op == Op::AddressOfSlot ||
                (i.op == Op::PtrAdd && addresses.count(i.args.front()))) addresses.insert(i.result);
            if (i.op == Op::CallIndirect && f.tasks.count(i.result)) owned[i.result] = fields++;
            if (i.op != Op::Call) continue;
            auto& callee = m.get(i.symbol);
            if (callee.name == "ds_mark") mark = i.result;
            if (callee.name == "ds_drain") drain = i.symbol;
            if (f.tasks.count(i.result)) owned[i.result] = fields++;
        }
    }
    std::stable_sort(order.begin(), order.end(), [](auto a, auto b) { return a->span.begin < b->span.begin; });
    std::map<const Instruction*,int> states;
    IRBuilder b(m,f);
    Runtime rt{b,api};
    debug.StartObject();
    debug.Key("functionId"); debug.Int(f.symbol.index);
    debug.Key("symbol"); debug.String(sym.name.c_str());
    debug.Key("file"); debug.String(sym.source.Filename().c_str());
    debug.Key("states"); debug.StartArray();
    report << sym.name << " kind=" << f.symbol.index << '\n';
    for (auto [slot,type] : f.taskSlots) layout[slot] = fields++;
    for (auto* site : order) {
        int state = int(states.size()) + 1;
        states[site] = state;
        auto& live = sites.at(site);
        debug.StartObject();
        debug.Key("pc"); debug.Int(state);
        debug.Key("line"); debug.Uint(unsigned(site->span.Line()));
        debug.Key("column"); debug.Uint(unsigned(site->span.Column()));
        debug.Key("fields"); debug.StartArray();
        report << "  state " << state << " line " << site->span.Line() << " target=v" << site->args.front().index;
        for (auto v : live.values) {
            if (v == mark) continue;
            if (f.manualObjects.count(v))
                throw DumletSemaException(site->span, "ASYNC_LIFETIME: object across await requires ARC");
            if (addresses.count(v))
                throw DumletSemaException(site->span, "ASYNC_LIFETIME: stack address crosses await");
            if (!spills.count(v)) spills[v] = b.slot(f.type(v),"temp" + std::to_string(v.index));
            if (immutable.count(v)) rematerialize[spills.at(v)] = immutable.at(v);
            live.slots.insert(spills.at(v));
            if (f.managedValues.count(v)) managed[spills.at(v)] = f.managedValues.at(v);
        }
        for (auto s : live.slots) {
            if (f.slots[s.index].manualObject)
                throw DumletSemaException(site->span, "ASYNC_LIFETIME: local object across await requires ARC");
            if (f.slots[s.index].text) managed[s] = DA_LOCAL_STRING;
            else if (f.slots[s.index].ownership == SlotOwnership::Owned) managed[s] = DA_LOCAL_OBJECT;
            if (!layout.count(s)) layout[s] = fields++;
            if (!rematerialize.count(s)) {
                debug.StartObject();
                debug.Key("name"); debug.String(f.slots[s.index].name.c_str());
                debug.Key("field"); debug.Int(layout[s]);
                debug.Key("offset"); debug.Int(4*(s.index+1));
                debug.EndObject();
            }
            report << " " << f.slots[s.index].name << "@" << layout[s];
        }
        debug.EndArray(); debug.EndObject();
        report << '\n';
    }
    debug.EndArray(); debug.EndObject();
    sym.frameFields = fields;
    report << "  fields=" << fields << '\n';

    // Keep the original IDs on definitions, including those that now need
    // a store. All uses of a split live range reload from a local slot.
    auto blocks = std::move(f.blocks);
    auto params = std::move(f.params);
    f.blocks.clear();
    f.entry = f.addBlock();
    std::vector<BlockId> map;
    for (auto& block : blocks) {
        auto id = f.addBlock();
        f.blocks.back().removed = block.removed;
        f.blocks.back().forbidUnroll = block.forbidUnroll;
        map.push_back(id);
    }
    auto h = f.value(T::I32);
    f.params = {h};
    sym.signature = {T::Void,{T::I32}};
    sym.role = AsyncRole::Resume;
    b.at(f.entry);
    b.span = sym.source;
    if (mark) {
        // A string temporary mark is local to a single resume invocation.
        for (auto& block : blocks) for (auto& i : block.instructions)
            if (i.result == mark) f.get(f.entry).instructions.push_back(i);
    }
    auto pc = rt.invoke(DA_PC,h);
    auto init = b.block();
    rt.choose(pc,0,init);
    std::map<const Instruction*,BlockId> restore;
    for (auto* site : order) {
        auto id = restore[site] = b.block();
        rt.choose(pc,states.at(site),id);
    }
    rt.invalid(h);
    b.at(init);
    auto define = [&](ValueId result, ValueId value) {
        if (!result) return;
        b.emit(Op::Copy,f.type(result),{value});
        b.last().result = result;
    };
    auto spill = [&](ValueId v) {
        if (spills.count(v)) b.store(spills.at(v),v);
    };
    auto reload = [&](ValueId v) { return spills.count(v) ? b.load(spills.at(v)) : v; };
    for (size_t n = 0; n < params.size(); ++n) {
        auto param = params[n];
        define(param,rt.read(h,int(n),f.type(param)));
        spill(param);
    }
    b.jump(map.front());
    for (auto& block : blocks) if (!block.removed) {
        b.at(map[block.id.index]);
        for (auto& original : block.instructions) {
            if (mark && original.result == mark) continue;
            auto i = original;
            b.span = i.span;
            for (auto& a : i.args) a = reload(a);
            if (i.op == Op::Await) {
                auto& live = sites.at(&original);
                auto after = b.block(), suspend = b.block();
                b.breakpoint = i.breakpoint;
                for (auto s : live.slots) {
                    if (!f.taskSlots.count(s) && !rematerialize.count(s))
                        rt.write(h,layout.at(s),b.load(s),f.slots[s.index].type, managed.count(s) ? managed.at(s) : DA_WRITE);
                }
                b.branch(rt.invoke(DA_AWAIT,h,i.args.front(),b.integer(states.at(&original))),after,suspend);
                b.at(suspend);
                if (mark && drain) b.call(drain,{mark});
                b.ret();
                b.at(restore.at(&original));
                for (auto s : live.slots)
                    b.store(s,rematerialize.count(s) ? b.address(rematerialize.at(s)) :
                            rt.read(h,layout.at(s),f.slots[s.index].type));
                b.jump(after);
                b.at(after);
                auto result = rt.invoke(DA_RESULT,h);
                if (i.result) define(i.result,rt.cast(result,i.type));
            } else if (i.op == Op::Call && m.get(i.symbol).role == AsyncRole::Submit) {
                b.breakpoint = i.breakpoint;
                auto key = b.call(submit,i.args);
                define(i.result,rt.invoke(DA_EVENT,key));
            } else if (i.op == Op::Call &&
                      (m.get(i.symbol).role == AsyncRole::WaitKey || m.get(i.symbol).role == AsyncRole::WaitAnimation)) {
                int kind = m.get(i.symbol).role == AsyncRole::WaitAnimation ? 2 : 1;
                define(i.result,rt.invoke(DA_EVENT,i.args[0],b.integer(kind)));
            } else if (i.op == Op::Call &&
                      (m.get(i.symbol).role == AsyncRole::Delay || m.get(i.symbol).role == AsyncRole::NextFrame)) {
                b.breakpoint = i.breakpoint;
                define(i.result,rt.invoke(DA_DELAY,i.args.empty() ? ValueId{} : i.args.front()));
            } else {
                f.get(b.current()).instructions.push_back(i);
                if (i.op == Op::StoreSlot && f.taskSlots.count(i.slot))
                    rt.write(h,layout.at(i.slot),i.args[0],T::I32,DA_BIND);
            }
            // Drop the temporary after a scalar await, transfer to a local,
            // or a direct call which already retained its handle arguments.
            // A result reference must remain protected through the caller's
            // expression, so managed awaits keep their call-site guard.
            if ((original.op == Op::Await && i.type != T::Ptr) ||
                (original.op == Op::StoreSlot && f.taskSlots.count(i.slot)) ||
                original.op == Op::Call || original.op == Op::CallIndirect) {
                for (auto v : original.args)
                    if (owned.count(v) && uses[v] == 1)
                        rt.write(h,owned.at(v),b.integer(0),T::I32,DA_BIND);
            }
            if (owned.count(i.result)) {
                // One owner per call site. Replacement protects the new
                // handle before releasing its predecessor, including loops.
                if (uses[i.result]) rt.write(h,owned.at(i.result),i.result,T::I32,DA_BIND);
                rt.invoke(DA_RELEASE,i.result);
            }
            spill(i.result);
        }
        auto term = block.term;
        b.span = term.span;
        for (auto& arg : term.args) arg = reload(arg);
        if (term.op == Op::TaskComplete) {
            b.breakpoint = term.breakpoint;
            auto value = term.args.empty() ? ValueId{} : rt.bits(term.args.front(),sym.taskResult);
            rt.invoke(DA_FINISH,h,value,b.integer(sym.managedResult));
            b.ret();
        } else {
            if (term.yes) term.yes = map.at(term.yes.index);
            if (term.no) term.no = map.at(term.no.index);
            f.get(b.current()).term = term;
        }
    }
    return fields;
}
} // namespace

std::map<const Instruction*, SuspendPoint> suspensionFields(const Function& f) {
    std::map<const Instruction*, SuspendPoint> result;
    for (auto& [site,live] : liveness(f))
        result[site] = {{live.values.begin(),live.values.end()}, {live.slots.begin(),live.slots.end()}};
    return result;
}

std::string lowerAsync(Module& m) {
    if (!m.asyncRoot) return {};
    std::ostringstream report;
    auto api = m.declareFunction("da_v1",{T::I32,{T::I32,T::I32,T::I32,T::I32}});
    rapidjson::StringBuffer json;
    DebugWriter debug(json);
    debug.StartArray();
    std::map<SymbolId,int> sizes;
    for (auto& f : m.functions)
        if (m.get(f.symbol).role == AsyncRole::Body)
            sizes[f.symbol] = resume(m,f,api,report,debug);
    debug.EndArray();
    if (!m.debugJson.empty()) {
        auto end = m.debugJson.rfind('}');
        m.debugJson.replace(end,1,",\n    \"async_v1\": " + std::string(json.GetString()) + "\n}");
    }
    for (auto& f : m.functions) {
        auto& sym = m.get(f.symbol);
        if (sym.role != AsyncRole::Factory) continue;
        auto& block = f.get(f.entry);
        block.instructions.clear();
        block.term = {};
        IRBuilder b(m,f);
        b.span = sym.source;
        Runtime rt{b,api};
        auto h = rt.invoke(DA_CREATE,b.integer(sym.body.index),b.integer(sizes.at(sym.body)));
        for (size_t n = 0; n < f.params.size(); ++n)
            rt.write(h,int(n),f.params[n],f.type(f.params[n]),
                     sym.taskParams.count(int(n)) ? DA_BIND :
                     sym.managedParams.count(int(n)) ? sym.managedParams.at(int(n)) : DA_WRITE);
        rt.invoke(DA_PUBLISH,h);
        b.ret(h);
    }
    auto driver = m.declareFunction("main.v",{T::Void,{}});
    m.symbols[driver.index].role = AsyncRole::Driver;
    auto& f = m.define(driver);
    IRBuilder b(m,f);
    Runtime rt{b,api};
    auto first = b.block(), loop = b.block(), dispatch = b.block(), exit = b.block();
    b.branch(rt.invoke(DA_START),first,loop);
    b.at(first);
    rt.invoke(DA_RELEASE,b.call(m.asyncRoot,{}));
    b.jump(loop);
    b.at(loop);
    auto h = rt.invoke(DA_TAKE);
    b.branch(h,dispatch,exit);
    b.at(dispatch);
    auto kind = rt.invoke(DA_KIND,h);
    for (auto [id,size] : sizes) {
        auto run = b.block();
        rt.choose(kind,id.index,run);
        auto next = b.current();
        b.at(run);
        b.call(id,{h});
        b.jump(loop);
        b.at(next);
    }
    rt.invalid(h);
    b.at(exit);
    if (m.asyncCleanup) {
        auto clean = b.block(), done = b.block();
        b.branch(rt.invoke(DA_IDLE),clean,done);
        b.at(clean);
        b.call(m.asyncCleanup,{});
        b.jump(done);
        b.at(done);
    }
    b.ret();
    verify(m,"async-after");
    return report.str();
}
} // namespace dumlet::backend
