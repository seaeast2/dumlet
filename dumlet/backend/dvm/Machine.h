#pragma once

#include "../ir/IR.h"

#include <climits>
#include <map>
#include <set>
#include <vector>

namespace dumlet::backend::dvm {

// Register names describe the VM instruction language, not an enum in the VM.
enum class Reg {
    None, Eax, Ebx, Ecx, Edx, Esi, Edi, Esp, Ebp, R8, R9, R10, R11, R12, R13, R14, R15,
    Xmm0, Xmm1, Xmm2, Xmm3, Xmm4, Xmm5, Xmm6, Xmm7,
    Xmm8, Xmm9, Xmm10, Xmm11, Xmm12, Xmm13, Xmm14, Xmm15
};

enum class Kind { None, Register, Memory, Immediate, Symbol, Label };
struct Operand {
    Kind kind = Kind::None;
    Reg reg = Reg::None;
    int number = 0; // byte displacement, immediate bits, symbol or label ID

    bool operator==(Operand other) const {
        return kind == other.kind && reg == other.reg && number == other.number;
    }
    bool operator!=(Operand other) const { return !(*this == other); }
    bool memory() const { return kind == Kind::Memory; }
};

inline Operand reg(Reg r) { return {Kind::Register, r}; }
inline Operand mem(Reg r, int displacement = 0) { return {Kind::Memory, r, displacement}; }
inline Operand imm(int bits) { return {Kind::Immediate, Reg::None, bits}; }
inline Operand label(int n) { return {Kind::Label, Reg::None, n}; }
inline Operand symbol(int id) { return {Kind::Symbol, Reg::None, id}; }

struct DvmAbi {
    std::vector<Operand> args;
    int outgoingBytes = 0;
    DvmAbi(const std::vector<ValueType>& types, const std::vector<int>& values, bool incoming);
    static Reg result(ValueType type);
    static bool preserved(Reg r);
};

struct Move {
    Operand from, to;
    bool floating = false;
};

std::vector<Move> resolveParallelCopies(std::vector<Move> moves);

enum class Code {
    Parameters, ParallelCopy, LoadSlot, StoreSlot, Load, Store, Compare, CompareBranch, Branch, Return,
    Label, Location, Push, Leave, Ret, Lea, Movi, Movf, I2f, F2i, Neg, Not,
    Addi, Subi, Muli, Divi, Addf, Subf, Mulf, Divf, Modi, Rem, And, Or, Xor, Shl, Shr,
    Cmpi, Cmpf, Je, Jne, Jl, Jle, Jg, Jge, Jmp, Call
};

struct MachineInstr {
    Code code;
    std::vector<int> uses, defs; // read together before any write
    Operand operand; // optional immediate, symbol, or frame slot
    Predicate pred = Predicate::Eq;
    int yes = -1, no = -1;
    SourceSpan span;
    bool breakpoint = false;
    int position = 0;
};

struct MachineBlock {
    int id = -1;
    std::vector<MachineInstr> instructions;
    std::vector<int> successors, predecessors;
    std::set<int> liveIn, liveOut;
    SourceSpan branchSpan; // Original terminator when paired with its comparison.
};

struct Interval {
    int begin = INT_MAX;
    int end = 0;
    bool crossesCall = false;
    Operand home;
};

struct FrameLayout {
    int locals = 0, spillWords = 0, outgoingBytes = 0;
    std::vector<Reg> saved;
    // EBP downwards: ordinary locals, contiguous objects, spills, saved
    // registers, alignment padding, outgoing arguments.
    std::vector<int> objectSizes;
    int objectBytes() const;
    int firstSpill() const;
    Operand objectBase(int index) const;
    void checkFrameAccess(Operand x, bool address) const;
    int bytes() const;
    Operand savedSlot(int index) const;
};

struct TransformStats {
    int applied = 0;
    std::map<std::string,int> rejected;
};

struct MachineFunction {
    std::vector<ValueType> types;
    std::vector<MachineBlock> blocks;
    std::vector<int> order;
    std::vector<Interval> intervals;
    FrameLayout frame;
    std::map<std::string,TransformStats> transforms;
    int peakLive = 0, spills = 0, reloads = 0;
};

MachineFunction selectInstructions(const Function& function);
void combineBranches(MachineFunction& function);
void foldMoves(MachineFunction& function);
struct AllocationOptions {
    bool reuseOperands = false;
    bool preferAbi = false;
};
void allocate(MachineFunction& function, bool linear, bool reuseSlots, int registerLimit = INT_MAX,
              AllocationOptions options = {});
void verifyAllocation(const MachineFunction& function);

} // namespace dumlet::backend::dvm
