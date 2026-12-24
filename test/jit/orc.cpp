#include "jit/Engine.h"
#include <cassert>
#include <cstdio>
#include <fstream>
#include <iostream>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

using namespace dumlet::backend;
using namespace dumlet::jit;
using T = ValueType;
extern "C" int orc_check_entry(JitEntry);

static std::string permissions(JitEntry entry) {
#if defined(_WIN32)
    MEMORY_BASIC_INFORMATION page{};
    assert(VirtualQuery(reinterpret_cast<const void*>(entry), &page, sizeof(page)));
    if (page.State == MEM_COMMIT) return page.Protect == PAGE_EXECUTE_READ ? "r-x" : "other";
#elif defined(__linux__)
    std::ifstream maps("/proc/self/maps");
    assert(maps);
    auto where = reinterpret_cast<uintptr_t>(entry);
    std::string line;
    while (std::getline(maps, line)) {
        unsigned long lo, hi;
        char perm[5];
        if (sscanf(line.c_str(), "%lx-%lx %4s", &lo, &hi, perm) == 3 && lo <= where && where < hi)
            return perm;
    }
#endif
    return {};
}

static void check(bool ok, const std::string& message) {
    if (!ok) {
        std::cerr << message << '\n';
        std::exit(1);
    }
}

static void lifetime(Engine& engine) {
    std::string error;
    Module m;
    auto& f = m.define(m.declareFunction("increment.ii", {T::I32, {T::I32}}));
    IRBuilder b(m, f);
    b.ret(b.emit(Op::Add, T::I32, {f.params[0], b.integer(1)}));
    verify(m);
    Code code;
    Options options;
    for (auto stage : {"verify", "link", "lookup"}) {
        options.fault = stage;
        assert(!engine.compile(m, f, options, code, error));
        assert(!code.entry && error.find(stage) != std::string::npos);
        if (options.fault == "link") assert(error.find("getpid") != std::string::npos);
    }
    options.fault.clear();
    for (bool optimize : {false, true}) {
        options.optimize = optimize;
        check(engine.compile(m, f, options, code, error), error);
        assert(code.entry && code.bytes && orc_check_entry(code.entry));
        JitEntry entry = code.entry;
#if defined(__linux__) || defined(_WIN32)
        assert(permissions(entry).substr(0, 3) == "r-x");
#endif
        check(engine.remove(code, error), error);
        assert(!code.entry && !code.bytes && permissions(entry).empty());
    }
}

struct Heap {
    uint32_t words[4]{};
    unsigned allocations = 0;
    unsigned releases = 0;
};

static uint32_t allocate(void* user, uint32_t bytes, uint32_t** out) {
    auto& h = *static_cast<Heap*>(user);
    assert(h.allocations == h.releases && bytes == sizeof(h.words));
    ++h.allocations;
    *out = h.words;
    return 32;
}

static void release(void* user, uint32_t address) {
    auto& h = *static_cast<Heap*>(user);
    assert(h.allocations == h.releases + 1 && address == 32);
    ++h.releases;
}

enum class ArrayCase { Valid, Alias, EarlyReturn, AfterFree, Exposed, Escape, NoProvenance };

static void array(Engine& engine, ArrayCase test) {
    Module m;
    auto acquire = m.declareFunction("vmalloc", {T::Ptr, {T::I32, T::I32}});
    auto drop = m.declareFunction("vmfree", {T::Void, {T::Ptr}});
    auto& f = m.define(m.declareFunction("array.ii", {T::I32, {T::I32}}));
    IRBuilder b(m, f);
    auto slot = b.slot(T::Ptr);
    f.slots[slot.index].exposed = test == ArrayCase::Exposed;
    auto object = b.call(acquire, {b.integer(16), b.integer(0)});
    if (test != ArrayCase::NoProvenance) b.last().ownership = Ownership::Allocate;
    b.last().jitArrayCount = 4;
    b.store(slot, object);
    auto access = slot;
    if (test == ArrayCase::Alias) {
        access = b.slot(T::Ptr);
        b.store(access, b.load(slot));
    }
    if (test == ArrayCase::EarlyReturn) {
        auto next = b.block(), skip = b.block();
        b.branch(f.params[0], next, skip);
        b.at(skip);
        b.ret(b.integer(0));
        b.at(next);
    }
    auto offset = b.emit(Op::Mul, T::I32, {f.params[0], b.integer(4)});
    auto address = b.emit(Op::PtrAdd, T::Ptr, {b.load(access), offset});
    b.last().jitArrayElement = true;
    b.emit(Op::Store, T::Void, {address, b.integer(32)});
    auto value = b.emit(Op::Load, T::I32, {address});
    auto answer = b.emit(Op::Div, T::I32, {value, f.params[0]});
    if (test == ArrayCase::Escape) answer = b.emit(Op::BitCast, T::I32, {address});
    b.call(drop, {b.load(slot)});
    b.last().ownership = Ownership::Free;
    if (test == ArrayCase::AfterFree) answer = b.emit(Op::Load, T::I32, {address});
    b.ret(answer);
    // Every variant is well-formed SSA. The JIT must independently prove
    // ownership on every path before granting access to the VM callbacks.
    verify(m);
    std::string error;
    Code code;
    Options opts;
    opts.limited = true;
    if (test != ArrayCase::Valid) {
        auto reason = eligibility(m, f);
        assert(!reason.empty());
        assert(!engine.compile(m, f, opts, code, error));
        assert(error == reason && !code.entry && !code.bytes && code.symbol.empty());
        return;
    }
    check(engine.compile(m, f, opts, code, error), error);
    Heap h;
    JitCall c{JIT_CALL_ABI, 3, 0, UINT32_MAX, UINT64_MAX, 1, 0, &h, allocate, release};
    assert(code.entry(&c) == JIT_OK && c.result == 10 && c.remaining == UINT64_MAX);
    assert(h.words[3] == 32 && h.releases == 1);
    for (auto n : {0u, 4u, UINT32_MAX, 1u << 30}) {
        c.arg = n;
        auto before = h.allocations;
        assert(code.entry(&c) == (n ? JIT_MEMORY : JIT_NUMERIC));
        assert(c.result == 10 && c.location < code.locations.size());
        assert(h.allocations == before + 1 && h.allocations == h.releases);
    }
    c.remaining = 0;
    assert(code.entry(&c) == JIT_LIMIT && h.allocations == 5);
    check(engine.remove(code, error), error);
}

template<class Emit>
static void sample(Engine& engine, Emit emit, const std::vector<std::pair<uint32_t, int64_t>>& cases) {
    Module m;
    auto& f = m.define(m.declareFunction("probe.ii", {T::I32, {T::I32}}));
    IRBuilder b(m, f);
    b.ret(emit(b, f.params[0]));
    verify(m);
    std::string error;
    for (bool opt : {false, true}) {
        Code code;
        Options options;
        options.optimize = opt;
        check(engine.compile(m, f, options, code, error), error);
        for (auto [input, expected] : cases) {
            JitCall c{};
            c.abi = JIT_CALL_ABI;
            c.arg = input;
            c.depth = 8;
            c.result = 1234;
            int result = code.entry(&c);
            if (expected < 0) {
                assert(result == expected && c.result == 1234 && c.location < code.locations.size());
            } else assert(result == JIT_OK && c.result == expected);
        }
        check(engine.remove(code, error), error);
    }
}

static void numeric(Engine& engine) {
    sample(engine, [](IRBuilder& b, ValueId n) {
        return b.emit(Op::Div, T::I32, {b.integer(INT32_MIN), n});
    }, {{0, JIT_NUMERIC}, {UINT32_MAX, JIT_NUMERIC}, {1, 0x80000000u}, {3, uint32_t(-715827882)}});
    sample(engine, [](IRBuilder& b, ValueId n) {
        return b.emit(Op::Rem, T::I32, {b.integer(INT32_MIN), n});
    }, {{0, JIT_NUMERIC}, {UINT32_MAX, JIT_NUMERIC}, {3, uint32_t(-2)}});
    sample(engine, [](IRBuilder& b, ValueId n) {
        return b.emit(Op::Shr, T::I32, {b.integer(INT32_MIN), n});
    }, {{0, 0x80000000u}, {31, UINT32_MAX}, {32, JIT_NUMERIC}, {UINT32_MAX, JIT_NUMERIC}});
    sample(engine, [](IRBuilder& b, ValueId n) {
        return b.emit(Op::Shl, T::I32, {b.integer(1), n});
    }, {{0, 1}, {31, 0x80000000u}, {32, JIT_NUMERIC}, {UINT32_MAX, JIT_NUMERIC}});
    sample(engine, [](IRBuilder& b, ValueId n) {
        auto x = b.emit(Op::BitCast, T::F32, {n});
        return b.emit(Op::FloatToInt, T::I32, {x});
    }, {{0x80000000, 0}, {0x7f800000, JIT_NUMERIC}, {0xff800000, JIT_NUMERIC},
        {0x7fc01234, JIT_NUMERIC}, {0xcf000000, 0x80000000u}, {0x4f000000, JIT_NUMERIC},
        {0x4effffff, 0x7fffff80u}, {0xcf000001, JIT_NUMERIC}, {1, 0}});
    sample(engine, [](IRBuilder& b, ValueId n) {
        auto x = b.emit(Op::BitCast, T::F32, {n});
        auto zero = b.floating(0);
        auto result = b.integer(0);
        for (int i = 0; i < 6; ++i) {
            auto test = b.compare(Predicate(i), x, zero);
            auto bit = b.emit(Op::Shl, T::I32, {test, b.integer(i)});
            result = b.emit(Op::Or, T::I32, {result, bit});
        }
        return result;
    }, {{0x7fc00000, 14}, {0x80000000, 41}, {0, 41}, {1, 50}, {0xff800000, 14}});
}

int main() {
    std::string error;
    auto engine = Engine::create(error);
    check(bool(engine), error);
    lifetime(*engine);
    numeric(*engine);
    for (auto test : {ArrayCase::Alias, ArrayCase::EarlyReturn, ArrayCase::AfterFree,
                      ArrayCase::Exposed, ArrayCase::Escape, ArrayCase::NoProvenance,
                      ArrayCase::Valid})
        array(*engine, test);
    std::cout << "ORC C ABI, code permissions, teardown, fault, numeric and array checks passed\n";
}
