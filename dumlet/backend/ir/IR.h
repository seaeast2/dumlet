#pragma once
#include "../../frontend/SourceManager.h"

#include <cstdint>
#include <deque>
#include <map>
#include <ostream>
#include <set>
#include <string>
#include <variant>
#include <vector>

namespace dumlet::backend {

// Indices are append-only. Including the declaring function in each local ID
// catches accidental cross-function uses even when the indices coincide.
template<class Tag> struct Id {
    int index = -1;
    int owner = -1;
    explicit operator bool() const { return index >= 0; }
    bool operator==(Id x) const { return index == x.index && owner == x.owner; }
    bool operator!=(Id x) const { return !(*this == x); }
    bool operator<(Id x) const { return owner == x.owner ? index < x.index : owner < x.owner; }
};
using ValueId = Id<struct ValueTag>;
using BlockId = Id<struct BlockTag>;
using SymbolId = Id<struct SymbolTag>;
using SlotId = Id<struct SlotTag>;

enum class ValueType { Void, I32, F32, Ptr };
enum class Predicate { Eq, Ne, Lt, Le, Gt, Ge };
// Only the lowerer can attest to compiler-generated ownership operations.
// Calls with ordinary user names never acquire this authority by matching text.
enum class Ownership {
    None, Allocate, Retain, Release, Pin, Unpin, InitVtable, DefaultCtor,
    RegisterArray, Collect, Delete, Free, Manual, Observe
};
enum class SlotOwnership { Unknown, Owned, Borrowed, Manual };
enum class Op {
    Invalid, ConstI32, ConstF32, Null, SymbolAddr, Copy,
    Add, Sub, Mul, Div, Rem, Neg, And, Or, Xor, Not, Shl, Shr,
    Compare, IntToFloat, FloatToInt, BitCast,
    LoadSlot, StoreSlot, AddressOfSlot, PtrAdd, Load, Store,
    Call, CallIndirect, TaskCreate, Await, Jump, Branch, Return, TaskComplete
};

inline bool terminator(Op op) {
    return op == Op::Jump || op == Op::Branch || op == Op::Return || op == Op::TaskComplete;
}
enum class AsyncRole { None, Factory, Body, Delay, NextFrame, WaitKey, WaitAnimation, Submit, Resume, Driver };
struct Signature {
    ValueType result = ValueType::Void;
    std::vector<ValueType> params;
    bool operator==(const Signature& x) const { return result == x.result && params == x.params; }
};
struct Symbol {
    std::string name;
    Signature signature;
    bool isFunction = false;
    bool external = false;
    AsyncRole role = AsyncRole::None;
    SymbolId body;
    ValueType taskResult = ValueType::Void;
    std::map<int, ValueType> taskParams;
    std::map<int, int> managedParams;
    int managedResult = 0;
    int frameFields = 0;
    SourceSpan source;
};
struct Relocation { SymbolId symbol; int offset = 0; };
// A string contains decoded bytes, without its implicit trailing zero.
// Integer words also carry the bit patterns of floating point initializers.
using Initializer = std::variant<int32_t, std::string, Relocation>;
struct DataObject {
    SymbolId symbol;
    std::vector<Initializer> items;
    int alignment = 4;
    bool exported = true;
};

struct Effects {
    bool readsMemory = false, writesMemory = false, mayTrap = false, hasSideEffects = false;
};
struct Instruction {
    Op op = Op::Invalid;
    ValueType type = ValueType::Void;
    ValueId result;
    std::vector<ValueId> args;
    SlotId slot;
    SymbolId symbol;
    int32_t bits = 0;
    Predicate pred = Predicate::Eq;
    Signature signature; // CallIndirect has the table slot address before its arguments.
    BlockId yes, no;
    SourceSpan span;
    bool breakpoint = false;
    int width = 4, alignment = 4;
    Ownership ownership = Ownership::None;
    int stackBytes = 0; // nonzero only for a source-proven plain ARC allocation
    // Preserve array provenance before the DVM path erases shape and scales
    // indices to byte offsets. Never infer an element count from wrapped bytes.
    int jitArrayCount = 0;
    int32_t jitIndex = 0;
    bool jitArrayElement = false, jitLiteralIndex = false;
    Effects effects() const;
};

struct Phi {
    ValueId result;
    SlotId slot;
    std::map<BlockId, ValueId> inputs;
    SourceSpan span;
};
using Copies = std::vector<std::pair<ValueId, ValueId>>; // destination, source
struct BasicBlock {
    BlockId id;
    bool removed = false;
    std::vector<Phi> phis;
    std::vector<Instruction> instructions;
    Instruction term;
    Copies entryCopies, exitCopies; // Machine boundary only, after SSA verification.
    bool forbidUnroll = false; // source loop contains an early exit or continue
};
struct Slot {
    ValueType type;
    std::string name;
    bool pinned = false, exposed = false, promoted = false;
    int size = 4, alignment = 4;
    SourceSpan declaration;
    SlotOwnership ownership = SlotOwnership::Unknown;
    bool frameObject = false;
    bool text = false;
    bool manualObject = false;
};
struct Function {
    SymbolId symbol;
    std::vector<ValueId> params;
    BlockId entry;
    std::vector<BasicBlock> blocks;
    std::vector<Slot> slots;
    std::vector<ValueType> values;
    std::map<ValueId, ValueType> tasks;
    std::map<SlotId, ValueType> taskSlots;
    std::map<ValueId,int> managedValues;
    std::set<ValueId> manualObjects;
    int codeGrowth = 0; // shared by inlining and unrolling
    ValueType type(ValueId) const;
    ValueId value(ValueType);
    BlockId addBlock();
    BasicBlock& get(BlockId);
    const BasicBlock& get(BlockId) const;
};
// IDs are one-based positions. Bases and implemented interfaces precede users.
struct RuntimeType {
    std::string name;
    char kind;
    int parent = 0;
    std::vector<int> interfaces;
};
struct Module {
    std::vector<RuntimeType> runtimeTypes;
    std::vector<Symbol> symbols;
    std::vector<DataObject> data;
    std::deque<Function> functions;
    SymbolId asyncRoot, asyncCleanup, kernel, syncRoot;
    // Source-level kinds distinguish strings, arrays and objects after erasure to Ptr.
    struct External { std::string name, signature; };
    std::map<SymbolId, External> nativeExternals;
    bool frameKernel = false;
    std::string debugJson;
    std::vector<std::string> files;
    SymbolId declareFunction(const std::string&, Signature);
    SymbolId declareData(const std::string&);
    Function& define(SymbolId);
    const Symbol& get(SymbolId) const;
private:
    std::map<std::string, SymbolId> names;
    SymbolId declare(Symbol);
};

class IRBuilder {
    const Module& module;
    Function& f;
    BlockId insertion;
    Instruction make(Op, ValueType, std::vector<ValueId>);
    Instruction& end(Op, std::vector<ValueId>);
public:
    SourceSpan span;
    bool breakpoint = false;
    IRBuilder(const Module& m, Function& function)
        : module(m), f(function), insertion(f.entry) {}
    BlockId block() { return f.addBlock(); }
    BlockId current() const { return insertion; }
    void at(BlockId id) { f.get(id); insertion = id; }
    bool terminated() const { return f.get(insertion).term.op != Op::Invalid; }
    SlotId slot(ValueType, std::string name = {}, bool pinned = false);
    ValueId emit(Op, ValueType, std::vector<ValueId> args = {});
    Instruction& last() { return f.get(insertion).instructions.back(); }
    ValueId integer(int32_t);
    ValueId floating(float);
    ValueId null() { return emit(Op::Null, ValueType::Ptr); }
    ValueId address(SymbolId);
    ValueId load(SlotId);
    void store(SlotId, ValueId);
    ValueId compare(Predicate, ValueId, ValueId);
    ValueId call(SymbolId, std::vector<ValueId>);
    ValueId indirect(ValueId, Signature, std::vector<ValueId>);
    void jump(BlockId);
    void branch(ValueId, BlockId, BlockId);
    void ret(ValueId = {});
};

struct ControlFlow {
    std::vector<std::vector<BlockId>> pred, succ, children, frontier;
    std::vector<BlockId> rpo, idom;
    std::vector<int> rank, pre, post;
    explicit ControlFlow(const Function&);
    bool dominates(BlockId a, BlockId b) const;
    bool reachable(BlockId id) const { return rank.at(id.index) >= 0; }
};
struct SuspendPoint {
    std::vector<ValueId> values;
    std::vector<SlotId> slots;
};
std::map<const Instruction*, SuspendPoint> suspensionFields(const Function&);
std::string lowerAsync(Module&);
void redirect(Instruction& term, BlockId from, BlockId to);
const char* name(Op);
const char* name(ValueType);
const char* name(Ownership);
std::uint64_t analysisFingerprint(const Function&);
void verify(const Module&, const std::string& stage = "verify");
void dump(const Module&, std::ostream&);

} // namespace dumlet::backend
