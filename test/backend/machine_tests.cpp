#include "../../dumlet/backend/dvm/Dvm.h"
#include "../../dumlet/backend/dvm/Machine.h"

#include <algorithm>
#include <fstream>
#include <iostream>
#include <numeric>
#include <sstream>
#include <stdexcept>

using namespace dumlet::backend;
using namespace dumlet::backend::dvm;
using T = ValueType;

namespace {
void expect(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

template<typename Action>
void rejects(Action action, const char* message) {
    try { action(); }
    catch (const std::exception&) { return; }
    throw std::runtime_error(message);
}

void testCopies() {
    const Operand locations[] = {
        reg(Reg::Edi), reg(Reg::Esi), mem(Reg::Ebp, -4), mem(Reg::Ebp, -8), reg(Reg::Edx),
        reg(Reg::R11), reg(Reg::Xmm15)
    };
    for (int count = 2; count <= 5; ++count) {
        std::vector<int> order(count);
        std::iota(order.begin(), order.end(), 0);
        do {
            std::vector<Move> moves;
            for (int i = 0; i < count; ++i)
                moves.push_back({locations[order[i]], locations[i]});
            auto result = resolveParallelCopies(moves);
            int values[] = {0,1,2,3,4,-1,-1};
            auto index = [&](Operand x) {
                auto it = std::find(std::begin(locations), std::end(locations), x);
                expect(it != std::end(locations), "invalid cycle temporary");
                return it - std::begin(locations);
            };
            for (auto m : result) values[index(m.to)] = values[index(m.from)];
            for (int i = 0; i < count; ++i) expect(values[i] == order[i], "parallel permutation");
        } while (std::next_permutation(order.begin(), order.end()));
    }

    auto x = reg(Reg::Xmm2), y = reg(Reg::Xmm3);
    auto swap = resolveParallelCopies({{x,y,true},{y,x,true}});
    expect(swap.size() == 3 && swap[0].to == reg(Reg::Xmm15), "float swap");
    auto fanout = resolveParallelCopies({{imm(1),x},{x,y},{x,locations[2]}});
    expect(fanout.size() == 3 && fanout.back().to == x, "parallel fan-out");
    rejects([&] { resolveParallelCopies({{imm(3),x},{imm(1),x}}); }, "conflicting writes accepted");
    rejects([&] { resolveParallelCopies({{mem(Reg::Ebp,-8),x},{y,mem(Reg::Ebp,-6)}}); },
            "partially overlapping copy accepted");
}

void testAbi() {
    std::vector<T> types;
    for (int i = 0; i < 9; ++i) {
        if (i < 7) types.push_back(T::I32);
        types.push_back(T::F32);
    }
    std::vector<int> args(types.size());
    std::iota(args.begin(), args.end(), 0);
    DvmAbi out(types, args, false);
    DvmAbi in(types, args, true);
    expect(out.args[0] == reg(Reg::Edi) && out.args[1] == reg(Reg::Xmm0), "first arguments");
    expect(out.args[10] == reg(Reg::R9) && out.args[14] == reg(Reg::Xmm7), "last arguments");
    expect(out.outgoingBytes == 8 && out.args[12] == mem(Reg::Esp) && out.args[15] == mem(Reg::Esp,4),
           "overflow argument placement");
    expect(in.args[12] == mem(Reg::Ebp,2) && in.args[15] == mem(Reg::Ebp,6), "incoming offsets");
    for (int i : {12, 15})
        expect(4096 + out.args[i].number == 4096 - 2 + in.args[i].number, "ABI stack mismatch");

    FrameLayout frame{3,2,8,{Reg::Ebx,Reg::R12}};
    expect(frame.bytes() == 48 && frame.savedSlot(1) == mem(Reg::Ebp,-28), "save area");
    frame.locals = INT_MAX;
    rejects([&] { frame.bytes(); }, "frame overflow accepted");
}

void testAllocation() {
    Module m;
    auto effect = m.declareFunction("effect.i", {T::I32, {}});
    auto& f = m.define(m.declareFunction("sum.iii", {T::I32, {T::I32,T::I32}}));
    IRBuilder b(m, f);
    auto sum = b.emit(Op::Add,T::I32,{f.params[0], f.params[1]});
    auto call = b.call(effect,{});
    auto result = b.emit(Op::Sub,T::I32,{sum,call});
    b.ret(result);

    auto mf = selectInstructions(f);
    allocate(mf,true,false);
    auto& range = mf.intervals[sum.index];
    expect(range.crossesCall && DvmAbi::preserved(range.home.reg), "call preservation");
    expect(mf.intervals[f.params[0].index].end == range.begin, "half-open interval");
    auto bad = mf;
    bad.intervals[sum.index].home = reg(Reg::R10);
    rejects([&] { verifyAllocation(bad); }, "unsafe call allocation accepted");
    bad = mf;
    bad.intervals[f.params[0].index].home = bad.intervals[f.params[1].index].home;
    rejects([&] { verifyAllocation(bad); }, "overlap accepted");
    allocate(mf,true,false,1);
    expect(mf.spills > 0 && mf.intervals[sum.index].home.memory(), "forced spill");
    allocate(mf,false,false);
    expect(mf.frame.spillWords == int(f.values.size()) && mf.frame.saved.empty(), "stack-only allocator");
    allocate(mf,true,true,0);
    expect(mf.frame.spillWords < int(f.values.size()), "disjoint spill slots not reused");
}

void testFlow() {
    Module m;
    auto& f = m.define(m.declareFunction("flow.iii", {T::I32,{T::I32,T::I32}}));
    IRBuilder b(m,f);
    auto left = b.block(), right = b.block(), header = b.block(), body = b.block(), end = b.block();
    auto a = f.params[0], x = f.params[1];
    b.branch(a, left, right);
    b.at(left); b.jump(header);
    b.at(right); b.jump(header);
    b.at(header); b.branch(a, body, end);
    b.at(body); b.jump(header);
    b.at(end); b.ret(x);
    auto mf = selectInstructions(f);
    allocate(mf,true,false);
    expect(mf.blocks[body.index].liveOut.count(x.index) == 1, "back edge liveness");
    expect(mf.blocks[left.index].liveOut == mf.blocks[right.index].liveOut, "diamond liveness");
    f.get(header).phis.push_back({});
    rejects([&] { selectInstructions(f); }, "unresolved Phi accepted");
    f.get(header).phis.clear();
    f.get(body).term.yes.index = 100;
    rejects([&] { selectInstructions(f); }, "bad branch accepted");
}

// Optional fixture for running the exact hand-built IR through the VM.
// Expected stdout in both modes is 14 3.750000 42 -1 2 1.
Module sample() {
    Module m;
    auto format = m.declareData("format");
    auto words = m.declareData("words");
    auto table = m.declareData("dispatch.vtable");
    auto print = m.declareFunction("printf.vsifiiii", {T::Void,{T::Ptr,T::I32,T::F32,T::I32,T::I32,T::I32,T::I32}});
    auto mix = m.declareFunction("mix.fifif", {T::F32,{T::I32,T::F32,T::I32,T::F32}});
    auto identity = m.declareFunction("identity.ii", {T::I32,{T::I32}});
    m.data.push_back({format,{std::string("%d %f %d %d %d %d")}});
    m.data.push_back({words,{-1,2}});
    m.data.push_back({table,{Relocation{identity}}});

    auto& mixFn = m.define(mix);
    IRBuilder b(m,mixFn);
    auto& p = mixFn.params;
    auto a = b.emit(Op::IntToFloat,T::F32,{p[0]});
    auto x = b.emit(Op::Add,T::F32,{a,p[1]});
    auto c = b.emit(Op::IntToFloat,T::F32,{p[2]});
    auto y = b.emit(Op::Add,T::F32,{x,c});
    b.ret(b.emit(Op::Add,T::F32,{y,p[3]}));

    auto& id = m.define(identity);
    IRBuilder(m,id).ret(id.params[0]);

    auto& main = m.define(m.declareFunction("main.i", {T::I32,{}}));
    IRBuilder g(m, main);
    auto result = g.emit(Op::Add,T::I32,{g.integer(2), g.emit(Op::Mul,T::I32,{g.integer(3),g.integer(4)})});
    auto mixed = g.call(mix,{g.integer(1),g.floating(0.5f),g.integer(2),g.floating(0.25f)});
    auto indirect = g.indirect(g.address(table),m.get(identity).signature,{g.integer(42)});
    auto ptr = g.address(words);
    auto lo = g.emit(Op::Load,T::I32,{ptr});
    auto hi = g.emit(Op::Load,T::I32,{g.emit(Op::PtrAdd,T::Ptr,{ptr,g.integer(4)})});
    auto remainder = g.emit(Op::Rem,T::I32,{g.integer(7),g.integer(3)});
    auto cond = g.compare(Predicate::Lt,remainder,hi);
    g.call(print,{g.address(format),result,mixed,indirect,lo,hi,cond});
    g.ret(g.integer(0));
    return m;
}

void testOutput(const std::string& prefix) {
    auto module = sample();
    std::ostringstream alloc, machine;
    auto stack = emitDvm(module,false,false,0,&alloc,&machine);
    auto linear = emitDvm(module,false,true,2,nullptr);
    expect(stack == emitDvm(module,false,false,0,nullptr), "nondeterministic output");
    expect(stack.find("call (%eax)") != std::string::npos, "indirect address lost");
    expect(stack.find("modi ") != std::string::npos && stack.find("\n\trem ") != std::string::npos,
           "modulo pair");
    expect(stack.find(".int 4294967295\n\t.int 2") != std::string::npos, "signed data layout");
    expect(stack.find(".int identity.ii+0") != std::string::npos, "function reference");
    expect(alloc.str().find("total frameBytes=") != std::string::npos, "stats missing");
    expect(machine.str().find("physical main.i") != std::string::npos, "missing physical dump");
    expect(linear.size() < stack.size(), "no memory traffic reduction");
    if (!prefix.empty()) {
        for (auto mode : {std::string("stack"),std::string("linear")}) {
            std::ofstream output(prefix + mode + ".vm");
            output << (mode == "stack" ? stack : linear);
            output.close();
            expect(bool(output), "cannot write VM sample");
        }
        // Force a label table rehash after operand bases have been
        // recorded but before the forward data reference is resolved.
        std::ofstream many(prefix + "labels.vm");
        many << ".text\n.globl main.i\nmain.i:\n"
                "    push %ebp\n    movi %esp, %ebp\n"
                "    lea message, %edi\n    call printf.vs\n    leave\n    ret\n";
        for (int i = 0; i < 3000; ++i) many << ".L" << i << ":\n";
        many << ".data\nzero:\n    .int 0\n.data\nmessage:\n"
                "    .ascii \"ok\"\n    .byte 0\n.section .end\n";
        many.close();
        expect(bool(many), "cannot write many-label VM");
    }

    std::get<Relocation>(module.data.back().items[0]).offset = 4;
    rejects([&] { emitDvm(module,false,false,0,nullptr); }, "unsupported relocation");
    module = sample();
    module.data.front().items[0] = std::string("%d%d%d%d%d%d");
    rejects([&] { emitDvm(module,false,false,0,nullptr); }, "unsafe printf");
}
} // namespace

int main(int argc, char** argv) {
    try {
        testCopies();
        testAbi();
        testAllocation();
        testFlow();
        testOutput(argc > 1 ? argv[1] : "");
        std::cout << "machine tests passed\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << "\n";
        return 1;
    }
}
