#include "../../dumlet/backend/passes/Passes.h"
#include <algorithm>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace dumlet::backend;
using T=ValueType;
constexpr T I=T::I32;
static void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
template<class Edit> void rejects(Module m, Edit edit, const std::string& reason) {
    try {
        edit(m,m.functions.front());
        verify(m);
    } catch (const std::exception& e) {
        if (std::string(e.what()).find(reason)!=std::string::npos) return;
        throw;
    }
    throw std::runtime_error("accepted invalid IR: "+reason);
}
static Module choose(bool constant=false) {
    Module m;
    auto& f=m.define(m.declareFunction("choose",{I,{I,I,I}}));
    IRBuilder b(m,f);
    auto x=b.slot(I,"x");
    auto yes=b.block(), no=b.block(), join=b.block();
    b.branch(constant?b.integer(1):f.params[0],yes,no);
    b.at(yes);
    b.store(x,constant?b.integer(4):f.params[1]);
    b.jump(join);
    b.at(no);
    b.store(x,f.params[2]);
    b.jump(join);
    b.at(join);
    auto a=b.load(x);
    b.ret(b.emit(Op::Add,I,{a,b.integer(1)}));
    return m;
}
static std::string text(const Module& m) {
    std::ostringstream out;
    dump(m,out);
    return out.str();
}
static void verification() {
    auto m=choose();
    auto& f=m.define(m.declareFunction("caller",{I,{}}));
    IRBuilder b(m,f);
    auto d=m.declareData("word");
    m.data.push_back({d,{42,Relocation{f.symbol}}});
    auto n=b.emit(Op::Load,I,{b.address(d)});
    b.ret(b.call(m.functions.front().symbol,{n,n,n}));
    verify(m);
    require(text(choose())==text(choose()),"non-deterministic lowering");
    rejects(m,[](Module&,Function& f){f.blocks[0].term={};},"missing terminator");
    rejects(m,[](Module& m,Function& f){f.blocks[0].term.args[0]=m.functions.back().blocks[0].instructions[0].result;},"foreign");
    rejects(m,[](Module&,Function& f){f.value(T::Void);},"Void");
    rejects(m,[](Module& m,Function&){m.functions.back().blocks[0].instructions[0].symbol={99};},"undefined symbol");
    rejects(m,[](Module&,Function& f){f.blocks[1].instructions[0].args[0]=f.blocks[3].term.args[0];},"non-dominating");
    rejects(m,[](Module& m,Function&){m.symbols[0].signature.result=T::F32;},"expected F32");
    rejects(m,[](Module&,Function& f){auto& v=f.blocks[3].instructions;std::swap(v[0],v[2]);},"use before");
    rejects(m,[](Module&,Function& f){auto& v=f.blocks[3].instructions;v[1].result=v[0].result;},"duplicate definition");
    rejects(m,[](Module& m,Function& f){IRBuilder builder(m,f);builder.integer(0);},"after terminator");
    auto& c=m.functions.front();
    promote(c);
    verify(m);
    require(c.blocks[3].phis.size()==1 && c.blocks[3].phis.front().inputs.size()==2,"pruned placement");
    rejects(m,[](Module&,Function& f){f.blocks[3].phis[0].inputs.erase(f.blocks[1].id);},"Phi predecessor");
    rejects(m,[](Module&,Function& f){
        auto& inputs=f.blocks[3].phis[0].inputs;
        auto node=inputs.extract(f.blocks[2].id);
        node.key()=f.blocks[1].id;
        inputs.insert(std::move(node));
    },"Phi predecessor");
    rejects(m,[](Module& m,Function& f){
        f.values[1]=T::F32;m.symbols[0].signature.params[1]=T::F32;
    },"expected I32");
    auto folded=choose(true);
    PassOptions opts;
    opts.level=1; opts.verifyEach=true;
    optimize(folded,opts);
    auto& block=folded.functions[0].blocks[0];
    require(block.term.op==Op::Return && block.instructions.size()==1 &&
            block.instructions.front().bits==5,"SCCP diamond");
}

// Independent fixed-point dominator sets, including self edges and unreachable nodes.
static void reference(const Function& f) {
    ControlFlow c(f);
    using Set=std::set<BlockId>;
    std::vector<Set> dom(f.blocks.size(),Set(c.rpo.begin(),c.rpo.end()));
    dom[f.entry.index]={f.entry};
    bool changed;
    do {
        changed=false;
        for (auto b:c.rpo) if (b!=f.entry) {
            Set next(c.rpo.begin(),c.rpo.end());
            for (auto p:c.pred[b.index]) if (c.reachable(p)) {
                Set tmp;
                std::set_intersection(next.begin(),next.end(),dom[p.index].begin(),dom[p.index].end(),
                                      std::inserter(tmp,tmp.end()));
                next.swap(tmp);
            }
            next.insert(b);
            if (next!=dom[b.index]) {dom[b.index]=next;changed=true;}
        }
    } while (changed);
    for (auto a:c.rpo) for(auto b:c.rpo) {
        bool dominates=dom[b.index].count(a)!=0;
        require(dominates==c.dominates(a,b),"dominators");
        bool frontier=false;
        for(auto p:c.pred[b.index]) if(c.reachable(p) && dom[p.index].count(a) && (!dominates || a==b)) frontier=true;
        auto& df=c.frontier[a.index];
        require(frontier==(std::find(df.begin(),df.end(),b)!=df.end()),"dominance frontier");
    }
}
static void graphs() {
    for (unsigned seed=1;seed<=128;++seed) {
        auto m=choose();
        auto& f=m.functions.front();
        unsigned state=seed;
        auto target=[&](){state=state*1664525+1013904223;return f.blocks[(state>>16)%f.blocks.size()].id;};
        for(int i=0;i<5;++i) f.addBlock();
        for(auto& b:f.blocks) {
            b.term.op=Op::Branch;
            b.term.yes=target();
            b.term.no=target();
        }
        reference(f);
    }
}

static void loops() {
    Module m;
    auto& f=m.define(m.declareFunction("loop",{I,{I,I}}));
    IRBuilder b(m,f);
    auto x=b.slot(I);
    auto h=b.block(), body=b.block(), done=b.block();
    b.store(x,b.integer(0));
    b.jump(h);
    b.at(h);
    auto i=b.load(x);
    b.branch(b.compare(Predicate::Lt,i,f.params[0]),body,done);
    b.at(body);
    auto inv=b.emit(Op::Add,I,{f.params[0],f.params[1]});
    b.emit(Op::Div,I,{inv,f.params[1]});
    b.store(x,b.emit(Op::Add,I,{i,b.integer(1)}));
    b.jump(h);
    b.at(done); b.ret(i);
    verify(m); reference(f);
    promote(f); verify(m);
    require(f.get(h).phis.size()==1,"missing loop phi");
    sccp(f); verify(m);
    require(f.get(h).term.op==Op::Branch,"SCCP failed to withdraw constant");
    moveInvariants(f); verify(m);
    require(f.get(body).instructions.front().op==Op::Div,"hoisted division");
    require(std::any_of(f.get(f.entry).instructions.begin(),f.get(f.entry).instructions.end(),
        [&](auto& inst){return inst.result==inv;}),"invariant stayed inside");
    eliminatePhi(f);
    require(f.get(body).exitCopies.size()==1,"missing backedge copy");

    auto diamond=choose();
    auto& c=diamond.functions.front();
    auto& entry=c.blocks[0];
    entry.instructions=c.blocks[1].instructions;
    entry.term.yes=c.blocks[3].id;
    promote(c); verify(diamond);
    eliminatePhi(c);
    require(c.blocks.size()==5 && c.blocks.back().exitCopies.size()==1,"critical edge");
    auto uninit=choose();
    auto& u=uninit.functions.front();
    u.blocks[1].instructions.clear();
    require(promote(u)==0,"promoted uninitialized slot");
}

static void optimization() {
    Module m;
    auto call=m.declareFunction("effect",{I,{}});
    auto& f=m.define(m.declareFunction("effects",{I,{I,I}}));
    IRBuilder b(m,f);
    auto a=f.params[0], v=f.params[1];
    b.emit(Op::Add,I,{a,v}); b.emit(Op::Add,I,{v,a});
    b.emit(Op::Sub,I,{a,v}); b.emit(Op::Sub,I,{v,a});
    b.call(call,{});
    auto z=b.integer(0);
    b.emit(Op::Div,I,{a,z});
    b.emit(Op::Rem,I,{b.integer(INT32_MIN),b.integer(-1)});
    b.emit(Op::Shl,I,{a,b.integer(32)});
    auto s=b.slot(I);
    b.store(s,a); b.store(s,v);
    b.ret(b.load(s));
    verify(m);
    require(numberExpressions(f,false)==1,"commutative CSE");
    require(simplifyMemory(f)==2,"private forwarding");
    PassOptions opts; opts.level=2;opts.verifyEach=true;
    optimize(m,opts);
    auto result=text(m);
    for (auto op:{"Div","Rem","Shl","Call"}) require(result.find(op)!=std::string::npos,"lost effect");
    auto mem=choose();
    auto& g=mem.functions.front();
    g.slots[0].pinned=true;
    require(promote(g)==0 && simplifyMemory(g)==0,"pinned memory");
    auto l=choose(), r=choose();
    optimize(l,opts); optimize(r,opts);
    require(text(l)==text(r),"non-deterministic pipeline");
}
static void memoryBarriers() {
    for (bool exposed : {false,true}) {
        Module m;
        auto unknown=m.declareFunction("opaque",{});
        auto& f=m.define(m.declareFunction("barriers",{I,{I,T::Ptr}}));
        IRBuilder b(m,f);
        auto s=b.slot(I);
        if (exposed) {
            b.emit(Op::AddressOfSlot,T::Ptr);
            b.last().slot=s;
        }
        b.store(s,f.params[0]);
        auto x=b.load(s);
        b.call(unknown,{});
        auto y=b.load(s);
        b.emit(Op::Store,T::Void,{f.params[1],x});
        auto z=b.load(s);
        b.ret(b.emit(Op::Add,I,{y,z}));
        verify(m);
        require(simplifyMemory(f)==(exposed?0:1),"crossed memory barrier");
        verify(m);
        require(simplifyMemory(f)==0,"memory pass is not stable");
        if (exposed) require(promote(f)==0,"promoted address-taken slot");
    }
}

// These raw pointer accesses cannot be produced by direct slot loads.  A
// four-byte store at p+2 modifies the upper two bytes of the word at p.
static void overlappingWords() {
    Module m;
    auto& f=m.define(m.declareFunction("overlap",{I,{T::Ptr,I,I}}));
    IRBuilder b(m,f);
    auto p=f.params[0];
    auto q=b.emit(Op::PtrAdd,T::Ptr,{p,b.integer(2)});
    b.emit(Op::Store,T::Void,{p,f.params[1]});
    b.emit(Op::Store,T::Void,{q,f.params[2]});
    b.last().alignment=2;
    auto x=b.emit(Op::Load,I,{p});
    b.ret(x);
    verify(m);
    require(simplifyMemory(f)==0,"forwarded across partially overlapping store");
    PassOptions opts;
    opts.level=2;
    opts.verifyEach=true;
    optimize(m,opts);
    auto& block=f.get(f.entry);
    require(std::count_if(block.instructions.begin(),block.instructions.end(),
        [](auto& i){return i.op==Op::Store;})==2,"removed partially overlapping store");
    require(block.instructions.back().op==Op::Load && block.term.args.front()==x,
            "lost overlapping load");
}

static void distinctSlotAddresses() {
    Module m;
    auto& f=m.define(m.declareFunction("addresses",{I,{}}));
    IRBuilder b(m,f);
    auto address=[&](SlotId s) {
        auto p=b.emit(Op::AddressOfSlot,T::Ptr);
        b.last().slot=s;
        return p;
    };
    auto a=b.slot(I), other=b.slot(I);
    auto p=address(a), q=address(other), again=address(a);
    b.emit(Op::Store,T::Void,{p,b.integer(1)});
    b.emit(Op::Store,T::Void,{q,b.integer(2)});
    b.ret(b.emit(Op::Load,I,{again}));
    verify(m);
    require(numberExpressions(f,false)==1,"CSE confused different slot addresses");
    verify(m);
    const auto& code=f.get(f.entry).instructions;
    require(code.back().args.front()==p && code[1].result==q,"wrong slot after CSE");
    require(numberExpressions(f,true)==0,"slot address CSE is not stable");
}

static void dominanceCse() {
    for (bool parent : {true,false}) {
        Module m;
        auto& f=m.define(m.declareFunction("repeated",{I,{I,I}}));
        IRBuilder b(m,f);
        auto left=b.block(), right=b.block();
        auto add=[&](){return b.emit(Op::Add,I,f.params);};
        if (parent) add();
        b.branch(f.params[0],left,right);
        b.at(left); b.ret(add());
        b.at(right); b.ret(add());
        verify(m);
        require(numberExpressions(f,false)==0,"local CSE escaped its block");
        require(numberExpressions(f,true)==(parent?2:0),"CSE used sibling definition");
        require(numberExpressions(f,true)==0,"CSE is not stable");
        verify(m);
    }
}

static void multiEntryLoop() {
    Module m;
    auto& f=m.define(m.declareFunction("multi",{I,{I,I}}));
    IRBuilder b(m,f);
    auto slot=b.slot(I);
    auto l=b.block(), r=b.block(), h=b.block(), body=b.block(), exit=b.block();
    b.branch(f.params[0],l,r);
    b.at(l); b.store(slot,f.params[0]); b.jump(h);
    b.at(r); b.store(slot,f.params[1]); b.jump(h);
    b.at(h);
    auto v=b.load(slot);
    b.branch(v,body,exit);
    b.at(body);
    auto k=b.emit(Op::Add,I,f.params);
    b.store(slot,b.emit(Op::Sub,I,{v,k}));
    b.jump(h);
    b.at(exit); b.ret(v);
    verify(m);
    promote(f); verify(m);
    require(f.get(h).phis.front().inputs.size()==3,"three-way Phi");
    require(moveInvariants(f)==1,"preheader synthesis");
    verify(m); reference(f);
    require(f.get(h).phis.front().inputs.size()==2 && f.blocks.back().phis.size()==1,
            "lost outer Phi inputs");
    require(moveInvariants(f)==0,"unstable LICM");
    verify(m);
}

static void passDiagnostics() {
    Module m=choose(true);
    PassOptions options;
    options.level=2;
    options.verifyEach=true;
    options.disabled.insert("local-cse");
    std::vector<std::string> stages;
    options.snapshot=[&](const std::string& stage, const Module&) { stages.push_back(stage); };
    std::ostringstream stats, timings;
    options.stats=&stats;
    options.timings=&timings;
    optimize(m,options);
    require(stats.str().find("local-cse")==std::string::npos,"disabled pass ran");
    require(stats.str().find("removedBlocks=1")!=std::string::npos,"missing block count");
    require(timings.str().find("1-ssa ")==0 && stages.front()=="1-ssa","pass sequence");
}

#include "memory_tests.h"
#include "stack_tests.h"
#include "expansion_tests.h"

static void asyncVerification() {
    Module m;
    auto id=m.declareFunction("body",{I,{I}});
    m.symbols[id.index].role=AsyncRole::Body;
    auto& f=m.define(id);
    IRBuilder b(m,f);
    f.tasks[f.params.front()]=I;
    auto value=b.emit(Op::Await,I,{f.params.front()});
    b.ret(value);
    f.get(f.entry).term.op=Op::TaskComplete;
    verify(m);
    rejects(m,[](Module&,Function& f){f.tasks.clear();},"invalid Await");
    rejects(m,[](Module&,Function& f){f.tasks[f.params.front()]=T::F32;},"expected F32");
    rejects(m,[](Module&,Function& f){f.get(f.entry).term.yes=f.entry;},"successor after return");
    rejects(m,[](Module&,Function& f){f.get(f.entry).term.op=Op::Return;},"ordinary return in body");
    rejects(m,[](Module&,Function& f){f.get(f.entry).term.args.front().owner=89;},"foreign value");
    rejects(m,[](Module&,Function& f){f.get(f.entry).instructions[0].op=Op::TaskCreate;
        f.get(f.entry).instructions[0].symbol=f.symbol;},"invalid TaskCreate body");
}

int main() try {
    asyncVerification();
    verification(); graphs(); loops(); optimization();
    memoryBarriers(); overlappingWords(); distinctSlotAddresses();
    dominanceCse(); multiEntryLoop(); passDiagnostics();
    memoryTests(); stackTests();
    inlineTests(); unrollTests();
    std::cout<<"IR verification, CFG, SSA and pass checks passed\n";
    return 0;
} catch (const std::exception& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
