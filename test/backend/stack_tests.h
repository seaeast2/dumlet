#pragma once

// Included by ir_tests.cpp after the shared test helpers.
namespace stack_fixture {
using O = Ownership;

static Module plain(int size = 8, int count = 1) {
    Module m;
    auto alloc = m.declareFunction("vmalloc", {T::Ptr,{I,I}});
    auto retain = m.declareFunction("incref", {T::Void,{T::Ptr}});
    auto release = m.declareFunction("decref", {T::Void,{T::Ptr}});
    auto pin = m.declareFunction("arc_pin", {T::Void,{T::Ptr}});
    auto unpin = m.declareFunction("arc_unpin", {T::Void,{T::Ptr}});
    auto& f = m.define(m.declareFunction("pair.ii", {I,{I}}));
    IRBuilder b(m,f);
    ValueId result = f.params[0];
    for (int k = 0; k < count; ++k) {
        auto p = b.call(alloc,{b.integer(size),b.integer(1)});
        b.last().ownership = O::Allocate;
        b.last().stackBytes = size;
        auto local = b.slot(T::Ptr);
        f.slots.back().ownership = SlotOwnership::Owned;
        b.call(retain,{p}); b.last().ownership = O::Retain;
        b.store(local,p);
        auto owner = b.emit(Op::Copy,T::Ptr,{b.load(local)});
        b.call(pin,{owner}); b.last().ownership = O::Pin;
        auto field = b.emit(Op::PtrAdd,T::Ptr,{owner,b.integer(4)});
        auto initial = b.emit(Op::Load,I,{field});
        b.emit(Op::Store,T::Void,{field,result});
        result = b.emit(Op::Add,I,{initial,b.emit(Op::Load,I,{field})});
        b.call(unpin,{owner}); b.last().ownership = O::Unpin;
        b.call(release,{b.load(local)}); b.last().ownership = O::Release;
    }
    b.ret(result);
    return m;
}

template<class Edit> void keepHeap(Edit edit, const char* message) {
    auto m = plain();
    auto& f = m.functions.front();
    auto& code = f.get(f.entry).instructions;
    auto object = code[2].result;
    edit(m,f,object);
    verify(m);
    PassStats stats;
    auto before = text(m);
    require(!stackObjects(m,stats) && stats.candidates == 1 && !stats.rejected.empty() &&
            before == text(m),message);
}

// Insert a use before the return while preserving the original return value.
static void append(Function& f, Instruction i) {
    f.get(f.entry).instructions.push_back(std::move(i));
}
} // namespace stack_fixture

static void stackTests() {
    using namespace stack_fixture;
    auto m = plain();
    verify(m);
    PassStats stats;
    require(stackObjects(m,stats) == 1 && stats.applied == 1,"private object not promoted");
    verify(m);
    auto& f = m.functions.front();
    auto& code = f.get(f.entry).instructions;
    require(f.slots.back().frameObject && f.slots.back().size == 8,"bad stack area");
    require(std::none_of(code.begin(),code.end(),[](auto& i){return i.op == Op::Call;}),
            "heap call on stack object");
    require(std::count_if(code.begin(),code.end(),[](auto& i){return i.op == Op::Store;}) == 3,
            "missing per-word zero initialization");
    rejects(m,[](Module&,Function& fn) {
        auto& body = fn.get(fn.entry).instructions;
        Instruction call;
        call.op = Op::Call;
        call.symbol = SymbolId{1};
        call.args = {body[2].result};
        body.push_back(call);
    },"escaping frame object");
    rejects(m,[](Module&,Function& fn) { fn.slots.back().size = 4; },"offset out of bounds");

    auto large = plain(68);
    PassStats limit;
    require(!stackObjects(large,limit) && limit.rejected.count("object-size"),"oversized object");
    auto many = plain(64,5);
    limit = {};
    require(stackObjects(many,limit) == 4 && limit.rejected.count("frame-budget"),"frame budget");
    verify(many);
    keepHeap([](Module&,Function& fn,ValueId) {
        fn.get(fn.entry).instructions[2].stackBytes = 0;
    },"nontrivial class");
    keepHeap([](Module&,Function& fn,ValueId) {
        fn.get(fn.entry).instructions[3].ownership = O::Manual;
    },"manual operation");
    keepHeap([](Module&,Function& fn,ValueId) {
        fn.slots[0].exposed = true;
    },"exposed slot");
    keepHeap([](Module& mod,Function& fn,ValueId object) {
        mod.symbols[fn.symbol.index].signature.result = T::Ptr;
        fn.get(fn.entry).term.args = {object};
    },"returned object");
    keepHeap([](Module& mod,Function& fn,ValueId object) {
        Instruction call;
        call.op = Op::Call;
        call.symbol = mod.declareFunction("publish",{T::Void,{T::Ptr}});
        call.args = {object};
        append(fn,call);
    },"external escape");
    keepHeap([](Module& mod,Function& fn,ValueId object) {
        Instruction addr;
        addr.op = Op::SymbolAddr;
        addr.symbol = mod.declareData("published");
        mod.data.push_back({addr.symbol,{0}});
        addr.type = T::Ptr; addr.result = fn.value(T::Ptr);
        append(fn,addr);
        Instruction store;
        store.op = Op::Store;
        store.args = {addr.result,object};
        append(fn,store);
    },"global escape");
    keepHeap([](Module&,Function& fn,ValueId object) {
        Instruction cast;
        cast.op = Op::BitCast;
        cast.args = {object};
        cast.type = I; cast.result = fn.value(I);
        append(fn,cast);
    },"address observation");
    keepHeap([](Module& mod,Function& fn,ValueId object) {
        auto ctor = mod.declareFunction("ctor",{T::Void,{T::Ptr}});
        auto publish = mod.declareFunction("publish",{T::Void,{T::Ptr}});
        auto& body = mod.define(ctor);
        IRBuilder b(mod,body);
        b.call(publish,body.params);
        b.ret();
        Instruction call;
        call.op = Op::Call;
        call.symbol = ctor;
        call.ownership = O::DefaultCtor;
        call.args = {object};
        append(fn,call);
    },"constructor published this");
    keepHeap([](Module& mod,Function& fn,ValueId object) {
        auto left = fn.addBlock(), right = fn.addBlock(), join = fn.addBlock();
        auto& entry = fn.get(fn.entry);
        auto original = entry.term;
        entry.term = {};
        IRBuilder b(mod,fn);
        b.branch(fn.params[0],left,right);
        b.at(left); auto nil = b.null(); b.jump(join);
        b.at(right); b.jump(join);
        auto merged = fn.value(T::Ptr);
        fn.get(join).phis.push_back({merged,{},{{left,nil},{right,object}}});
        fn.get(join).term = original;
    },"merged object");
    keepHeap([](Module&,Function& fn,ValueId) {
        Instruction recur;
        recur.op = Op::Call;
        recur.symbol = fn.symbol; recur.args = fn.params;
        recur.type = I; recur.result = fn.value(I);
        append(fn,recur);
    },"recursive allocation");
    keepHeap([](Module&,Function& fn,ValueId) {
        auto exit = fn.addBlock();
        auto& entry = fn.get(fn.entry);
        fn.get(exit).term = entry.term;
        entry.term.op = Op::Branch; entry.term.args = fn.params;
        entry.term.yes = fn.entry; entry.term.no = exit;
    },"loop allocation");
    keepHeap([](Module&,Function& fn,ValueId) {
        fn.slots.resize(24000,Slot{I,""});
    },"unsafe stack headroom");
    keepHeap([](Module& mod,Function& fn,ValueId) {
        auto target = fn.symbol;
        for (int k = 0; k < 12; ++k) {
            auto& caller = mod.define(mod.declareFunction("caller"+std::to_string(k),{I,{I}}));
            caller.slots.resize(2000,Slot{I,""});
            IRBuilder b(mod,caller);
            b.ret(b.call(target,caller.params));
            target = caller.symbol;
        }
    },"deep caller stack headroom");
    keepHeap([](Module& mod,Function& fn,ValueId) {
        auto& caller = mod.define(mod.declareFunction("main.i",{I,{}}));
        IRBuilder b(mod,caller);
        auto v = b.integer(1);
        for (int k = 0; k < 129; ++k) v = b.call(fn.symbol,{v});
        b.ret(v);
    },"unsafe heap headroom");
}
