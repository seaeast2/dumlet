#pragma once
#include "../../dumlet/backend/passes/MemorySSA.h"

namespace memory_tests {
static void pointers() {
    enum class Case { Borrowed, Owned, Manual, Unknown, Exposed, Fixed, Address, Uninitialized };
    for (Case c : {Case::Borrowed, Case::Owned, Case::Manual, Case::Unknown, Case::Exposed,
                   Case::Fixed, Case::Address, Case::Uninitialized}) {
        Module m;
        auto& f = m.define(m.declareFunction("pick", {T::Ptr, {I, T::Ptr, T::Ptr}}));
        IRBuilder b(m, f);
        auto slot = b.slot(T::Ptr), scalar = b.slot(I);
        auto& s = f.slots[slot.index];
        s.ownership = c == Case::Owned ? SlotOwnership::Owned : c == Case::Manual ?
            SlotOwnership::Manual : c == Case::Unknown ? SlotOwnership::Unknown : SlotOwnership::Borrowed;
        s.pinned = c == Case::Fixed;
        s.exposed = c == Case::Exposed;
        if (c == Case::Address) {
            b.emit(Op::AddressOfSlot, T::Ptr);
            b.last().slot = slot;
        }
        auto yes = b.block(), no = b.block(), join = b.block();
        b.branch(f.params[0], yes, no);
        b.at(yes); b.store(scalar, b.integer(1)); b.store(slot, f.params[1]); b.jump(join);
        b.at(no); b.store(scalar, b.integer(2));
        if (c != Case::Uninitialized) b.store(slot, f.params[2]);
        b.jump(join);
        b.at(join); b.load(scalar); b.ret(b.load(slot));
        verify(m);
        require(promote(f) == 1 && !s.promoted, "ordinary SSA promoted pointer");
        PassStats stats;
        require(promotePointers(f, stats) == (c == Case::Borrowed), "unsafe pointer promotion");
        require(f.get(join).phis.size() == (c == Case::Borrowed ? 2u : 1u), "lost existing scalar Phi");
        require(stats.candidates == 1 && stats.applied == int(s.promoted), "pointer statistics");
        verify(m);
    }
}

static ValueId allocate(Module& m, IRBuilder& b) {
    auto fn = m.declareFunction("vmalloc", {T::Ptr, {I, I}});
    auto p = b.call(fn, {b.integer(8), b.integer(1)});
    b.last().ownership = Ownership::Allocate;
    return p;
}

static void fields() {
    enum class Case { Disjoint, Same, Overlap, Alias, Dynamic, Alignment, Call, Indirect, Pin, Distinct };
    for (Case c : {Case::Disjoint, Case::Same, Case::Overlap, Case::Alias, Case::Dynamic,
                   Case::Alignment, Case::Call, Case::Indirect, Case::Pin, Case::Distinct}) {
        Module m;
        auto& f = m.define(m.declareFunction("fields", {I, {T::Ptr, T::Ptr, I}}));
        IRBuilder b(m, f);
        auto p = c == Case::Distinct ? allocate(m, b) : f.params[0];
        auto other = c == Case::Distinct ? allocate(m, b) : f.params[1];
        auto off = c == Case::Dynamic ? f.params[2] : b.integer(c == Case::Overlap ? 2 : 4);
        auto q = b.emit(Op::PtrAdd, T::Ptr, {p, off});
        if (c == Case::Same) q = b.emit(Op::Copy, T::Ptr, {p});
        if (c == Case::Alias || c == Case::Distinct) q = other;
        auto x = b.emit(Op::Load, I, {p});
        if (c == Case::Call) b.call(m.declareFunction("opaque", {}), {});
        else if (c == Case::Indirect) b.indirect(other, {}, {});
        else if (c == Case::Pin) {
            b.call(m.declareFunction("arc_pin", {T::Void, {T::Ptr}}), {p});
            b.last().ownership = Ownership::Pin;
        } else {
            b.emit(Op::Store, T::Void, {q, f.params[2]});
            if (c == Case::Overlap) b.last().alignment = 2;
        }
        auto y = b.emit(Op::Load, I, {p});
        if (c == Case::Alignment) b.last().alignment = 1;
        b.ret(b.emit(Op::Add, I, {x, y}));
        verify(m);
        auto before = text(m);
        MemorySSA memory(f);
        memory.verify(f);
        require(before == text(m), "analysis changed IR");
        PassStats stats;
        const bool safe = c == Case::Disjoint || c == Case::Distinct || c == Case::Pin;
        require(optimizeMemory(f, stats) == int(safe), "incorrect alias result");
        const auto& code = f.get(f.entry).instructions;
        require(std::count_if(code.begin(), code.end(), [](auto& i) { return i.op == Op::Load; })
                == (safe ? 1 : 2), "lost faulting first load");
        require(code.back().args[1] == (safe ? x : y), "wrong memory replacement");
        verify(m);
        if (safe) {
            bool rejected = false;
            try { memory.verify(f); } catch (const std::logic_error&) { rejected = true; }
            require(rejected, "stale MemorySSA accepted");
        }
    }
}

static void merges() {
    for (bool loop : {false, true}) for (bool update : {false, true}) {
        Module m;
        auto& f = m.define(m.declareFunction("merge", {I, {T::Ptr, I}}));
        IRBuilder b(m, f);
        auto p = f.params[0], condition = f.params[1];
        b.emit(Op::Load, I, {p});
        auto head = b.block(), body = b.block(), exit = b.block();
        b.jump(head);
        b.at(head); b.branch(condition, body, exit);
        b.at(body);
        if (update) b.emit(Op::Store, T::Void, {p, condition});
        b.jump(loop ? head : exit);
        b.at(exit); b.ret(b.emit(Op::Load, I, {p}));
        verify(m);
        MemorySSA memory(f);
        memory.verify(f);
        std::ostringstream out;
        memory.dump(out);
        require((out.str().find("MemoryPhi") != std::string::npos) == update, "MemoryPhi placement");
        require(out.str().find("MemoryUse") != std::string::npos, "missing MemoryUse");
        if (update) require(out.str().find("MemoryDef") != std::string::npos, "missing MemoryDef");
        bool foreign = false;
        try { memory.base({0, f.symbol.index + 1}); } catch (const std::logic_error&) { foreign = true; }
        require(foreign, "foreign MemorySSA ID accepted");
        PassStats stats;
        require(optimizeMemory(f, stats) == !update, "memory reuse across merge");
        verify(m);
    }
}

static void arc() {
    enum class Case { Pair, Self, ManualSlot, Rebind, Unknown, Zero, Maximum, Reverse,
                      Manual, Pin, Store, Trap, Call, Observe, Branch };
    for (Case c : {Case::Pair, Case::Self, Case::ManualSlot, Case::Rebind, Case::Unknown,
                   Case::Zero, Case::Maximum, Case::Reverse, Case::Manual, Case::Pin,
                   Case::Store, Case::Trap, Case::Call, Case::Observe, Case::Branch}) {
        Module m;
        auto add = m.declareFunction("incref", {T::Void, {T::Ptr}});
        auto drop = m.declareFunction("decref", {T::Void, {T::Ptr}});
        auto& f = m.define(m.declareFunction("arc", {T::Void, {T::Ptr}}));
        IRBuilder b(m, f);
        auto p = c == Case::Unknown ? f.params[0] : allocate(m, b);
        auto ref = [&](bool inc, ValueId v) {
            b.call(inc ? add : drop, {v});
            b.last().ownership = inc ? Ownership::Retain : Ownership::Release;
        };
        if (c != Case::Zero && c != Case::Unknown) ref(true, p);
        if (c == Case::Maximum)
            for (unsigned n = 1; n < UINT16_MAX; ++n) ref(true, p);
        if (c == Case::Self || c == Case::ManualSlot || c == Case::Rebind) {
            auto slot = b.slot(T::Ptr);
            f.slots[slot.index].ownership = c == Case::ManualSlot ? SlotOwnership::Manual : SlotOwnership::Owned;
            b.store(slot, p);
            auto rhs = b.load(slot);
            if (c == Case::Rebind) {
                rhs = b.call(m.declareFunction("echo", {T::Ptr, {T::Ptr}}), {rhs});
                b.store(slot, f.params[0]);
            }
            ref(true, rhs);
            auto old = b.load(slot);
            b.store(slot, rhs);
            ref(false, old);
        } else {
            ref(c != Case::Reverse, p);
            if (c == Case::Manual) b.last().ownership = Ownership::Manual;
            if (c == Case::Pin) {
                b.call(m.declareFunction("arc_pin", {T::Void, {T::Ptr}}), {p});
                b.last().ownership = Ownership::Pin;
            }
            if (c == Case::Store) b.emit(Op::Store, T::Void, {p, b.integer(1)});
            if (c == Case::Trap) b.emit(Op::Div, I, {b.integer(1), b.integer(0)});
            if (c == Case::Call) b.call(m.declareFunction("opaque", {}), {});
            if (c == Case::Observe) {
                b.call(m.declareFunction("refcnt", {I, {T::Ptr}}), {p});
                b.last().ownership = Ownership::Observe;
            }
            if (c == Case::Branch) {
                auto next = b.block(); b.jump(next); b.at(next);
            }
            ref(c == Case::Reverse, b.emit(Op::Copy, T::Ptr, {p}));
        }
        b.ret();
        verify(m);
        const bool safe = c == Case::Pair || c == Case::Self;
        auto before = f.get(f.entry).instructions.size();
        PassStats stats;
        require(optimizeArc(f, stats) == int(safe), "unsafe ARC pair elimination");
        require(before - f.get(f.entry).instructions.size() == (c == Case::Self ? 3u : safe ? 2u : 0u),
                "incorrect ARC instruction count");
        verify(m);
    }
}
} // namespace memory_tests

static void memoryTests() {
    memory_tests::pointers();
    memory_tests::fields();
    memory_tests::merges();
    memory_tests::arc();
}
