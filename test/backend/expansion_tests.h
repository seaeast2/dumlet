// Exercise the passes directly, before SCCP has a chance to fold the tests.
static void inlineTests() {
    Module m;
    auto leaf = m.declareFunction("twice",{I,{I}});
    auto ignored = m.declareFunction("ignored",{I,{I}});
    auto a = m.declareFunction("a",{I,{I}});
    auto b = m.declareFunction("b",{I,{I}});
    auto self = m.declareFunction("self",{I,{I}});
    auto ffi = m.declareFunction("ffi",{I,{}});
    auto div = m.declareFunction("divide",{I,{I}});
    auto& twice = m.define(leaf);
    IRBuilder x(m,twice);
    x.ret(x.emit(Op::Add,I,{twice.params[0],twice.params[0]}));
    auto& unused = m.define(ignored);
    IRBuilder y(m,unused);
    y.ret(y.integer(4));
    for (auto [id,target] : std::vector<std::pair<SymbolId,SymbolId>>{{a,b},{b,a},{self,self}}) {
        auto& rec = m.define(id);
        IRBuilder call(m,rec);
        call.ret(call.call(target,rec.params));
    }
    auto& trap = m.define(div);
    IRBuilder d(m,trap);
    d.ret(d.emit(Op::Div,I,{d.integer(1),trap.params[0]}));
    auto& f = m.define(m.declareFunction("caller",{I,{}}));
    IRBuilder c(m,f);
    auto n = c.call(leaf,{c.call(ffi,{})});
    auto z = c.call(ignored,{c.call(ffi,{})});
    c.ret(c.emit(Op::Add,I,{c.call(div,{n}),z}));
    verify(m);
    require(recursiveFunctions(m)==std::set<SymbolId>{a,b,self},"missed recursive SCC");
    PassStats stats;
    std::set<SymbolId> changed;
    require(inlineCalls(m,stats,&changed)==2 && changed==std::set<SymbolId>{f.symbol} &&
            stats.rejected["recursive"]==3 &&
            stats.rejected["external"]==2 && stats.rejected["effects"]==1,"leaf eligibility");
    verify(m);
    auto& code=f.get(f.entry).instructions;
    require(code[0].symbol==ffi && code[1].op==Op::Add && code[2].symbol==ffi &&
            code[1].args[0]==code[0].result && code[1].args[1]==code[0].result,
            "lost or duplicated actual argument");
    require(text(m).find("Call twice")==std::string::npos,"inline left call");
    rejects(m,[](Module& bad,Function& callee) {
        bad.functions.back().blocks[0].instructions[1].args[0]=callee.params[0];
    },"foreign value");
    rejects(m,[](Module&,Function& callee) {
        callee.blocks[0].instructions[0].ownership=Ownership::Retain;
    },"ownership operation");
}

static Module countedLoop(int start, int bound, int step) {
    Module m;
    auto& f=m.define(m.declareFunction("sum",{I,{I,I}}));
    IRBuilder b(m,f);
    auto head=b.block(), body=b.block(), done=b.block();
    auto initial=b.integer(start), limit=b.integer(bound), stride=b.integer(step);
    auto counter=f.value(I), left=f.value(I), right=f.value(I);
    b.jump(head);
    b.at(head);
    b.branch(b.compare(step>0 ? Predicate::Lt : Predicate::Gt,counter,limit),body,done);
    b.at(body);
    auto next=b.emit(Op::Add,I,{counter,stride});
    b.jump(head);
    f.get(head).phis = {
        {counter,{},{{f.entry,initial},{body,next}}},
        {left,{},{{f.entry,f.params[0]},{body,right}}},
        {right,{},{{f.entry,f.params[1]},{body,left}}}
    };
    b.at(done);
    b.ret(left);
    verify(m);
    return m;
}

static void unrollTests() {
    for (int n : {0,1,2,7,8,9,11}) for (int factor : {1,2,4}) for (int sign : {-1,1}) {
        auto m=countedLoop(0,n*sign,sign);
        auto& f=m.functions.front();
        PassStats stats;
        bool full = factor==1 ? n<=8 : n<factor;
        bool applied = factor!=1 || full;
        require(unrollLoops(f,stats,factor)==int(applied),"incorrect trip limit");
        verify(m);
        require(naturalLoops(ControlFlow(f)).empty()==full,"backedge after expansion");
        if (full) {
            require(f.blocks[3].term.args[0]==f.params[n%2],"sequential Phi update");
            require(text(m).find("Phi")==std::string::npos,"unrolled Phi");
        } else if (applied) {
            auto& phis=f.blocks[1].phis;
            auto& inputs=phis[1].inputs;
            auto latch=naturalLoops(ControlFlow(f)).front().body;
            for (auto [pred,v] : inputs) {
                if (latch.count(pred)) require(v==phis[1].result,"grouped Phi swap");
                else require(v==f.params[n%2],"wrong remainder");
            }
        }
    }
    for (auto m : {countedLoop(INT32_MAX-1,INT32_MAX,2),countedLoop(INT32_MIN+1,INT32_MIN,-2)}) {
        PassStats stats;
        require(!unrollLoops(m.functions.front(),stats) && stats.rejected.count("overflow"),
                "accepted induction overflow");
    }
    auto m = countedLoop(0,7,1);
    auto& f = m.functions.front();
    PassStats stats;
    f.codeGrowth = MaxCodeGrowth;
    require(!unrollLoops(f,stats) && stats.rejected.count("growth"),"unroll ignored inline budget");
    f.codeGrowth = 0;
    f.blocks[2].instructions.front().breakpoint = true;
    require(!unrollLoops(f,stats) && stats.rejected.count("effects"),"duplicated breakpoint");
    rejects(m,[](Module&,Function& bad) { bad.blocks[1].phis[0].slot = SlotId{0,123}; },
            "foreign Phi slot");
}
