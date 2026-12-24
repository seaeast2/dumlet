#include "Machine.h"
#include "../ir/FrameObjects.h"
#include <algorithm>
#include <deque>
#include <stdexcept>
#include <tuple>

namespace dumlet::backend::dvm {

namespace {
constexpr Reg integers[] = {Reg::Edi, Reg::Esi, Reg::Edx, Reg::Ecx, Reg::R8, Reg::R9};
constexpr Reg floats[] = {Reg::Xmm0, Reg::Xmm1, Reg::Xmm2, Reg::Xmm3, Reg::Xmm4, Reg::Xmm5, Reg::Xmm6, Reg::Xmm7};

// Eax/Xmm0 hold arithmetic results and returns. Ecx/Xmm1 are reserved for
// address calculation or the second operand. R11/Xmm15 break copy cycles.
const std::vector<Reg> generalPool = {
    Reg::R10, Reg::Edi, Reg::Esi, Reg::Edx, Reg::R8, Reg::R9,
    Reg::Ebx, Reg::R12, Reg::R13, Reg::R14, Reg::R15
};
const std::vector<Reg> floatPool = {
    Reg::Xmm8, Reg::Xmm9, Reg::Xmm10, Reg::Xmm11, Reg::Xmm12, Reg::Xmm13, Reg::Xmm14,
    Reg::Xmm2, Reg::Xmm3, Reg::Xmm4, Reg::Xmm5, Reg::Xmm6, Reg::Xmm7
};

void require(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

const std::vector<Reg>& pool(ValueType type) {
    return type == ValueType::F32 ? floatPool : generalPool;
}

Operand frameSlot(int index) {
    require(index >= 0 && index < INT_MAX / 4, "DVM frame slot overflow");
    return mem(Reg::Ebp, -4 * (index + 1));
}
} // namespace

DvmAbi::DvmAbi(const std::vector<ValueType>& types, const std::vector<int>& values, bool incoming) {
    size_t i = 0, f = 0;
    for (int value : values) {
        bool fp = types.at(value) == ValueType::F32;
        if (fp && f < std::size(floats)) args.push_back(reg(floats[f++]));
        else if (!fp && i < std::size(integers)) args.push_back(reg(integers[i++]));
        else {
            // Ordinary displacements are bytes, but CALL and PUSH each decrement
            // ESP by ONE and save a word in the VM's separate indexed stack.
            require(outgoingBytes < INT_MAX - 6, "DVM argument area overflow");
            args.push_back(incoming ? mem(Reg::Ebp, 2 + outgoingBytes) : mem(Reg::Esp, outgoingBytes));
            outgoingBytes += 4;
        }
    }
}

Reg DvmAbi::result(ValueType type) {
    return type == ValueType::F32 ? Reg::Xmm0 : Reg::Eax;
}

bool DvmAbi::preserved(Reg r) {
    return r == Reg::Ebx || (r >= Reg::R12 && r <= Reg::R15);
}

int FrameLayout::objectBytes() const {
    int total = 0;
    for (int size : objectSizes) {
        require(size > 0 && size <= maxObjectBytes && size % 4 == 0, "DVM invalid object size");
        total += size;
        require(total <= maxFunctionObjectBytes, "DVM frame object budget exceeded");
    }
    return total;
}

int FrameLayout::firstSpill() const {
    require(locals >= 0 && locals <= INT_MAX / 4, "DVM invalid local count");
    return locals + objectBytes() / 4;
}

Operand FrameLayout::objectBase(int index) const {
    require(index >= 0 && index < int(objectSizes.size()), "DVM unknown frame object");
    int end = firstSpill();
    for (int i = index + 1; i < int(objectSizes.size()); ++i) end -= objectSizes[i] / 4;
    return frameSlot(end - 1);
}

void FrameLayout::checkFrameAccess(Operand x, bool address) const {
    if (!x.memory() || x.reg != Reg::Ebp || x.number >= 0) return;
    require(x.number >= -bytes() + outgoingBytes && x.number % 4 == 0, "DVM frame slot out of bounds");
    if (x.number >= -4 * firstSpill() && x.number < -4 * locals) {
        if (address)
            for (int i = 0; i < int(objectSizes.size()); ++i)
                if (x == objectBase(i)) return;
        throw std::runtime_error("DVM frame object overlap");
    }
}

int FrameLayout::bytes() const {
    require(spillWords >= 0 && outgoingBytes >= 0 && outgoingBytes % 4 == 0, "DVM invalid frame area");
    int64_t size = 4LL * (int64_t(firstSpill()) + spillWords + int64_t(saved.size())) + outgoingBytes;
    require(size >= 0 && size <= INT_MAX - 15, "DVM frame size overflow");
    // The initial ESP is MAX_MEMORY_SIZE / 4 - 1 (dvm_reset_stack).
    require(size <= 512 * 1024 / 4 - 16, "DVM function frame exceeds VM stack");
    return (int(size) + 15) & ~15;
}

Operand FrameLayout::savedSlot(int index) const {
    require(index >= 0 && index < int(saved.size()), "DVM unknown saved register");
    bytes();
    return frameSlot(firstSpill() + spillWords + index);
}

std::vector<Move> resolveParallelCopies(std::vector<Move> moves) {
    auto checkOverlap = [](Operand a, Operand b) {
        if (a.memory() && b.memory() && a.reg == b.reg) {
            int64_t distance = int64_t(a.number) - b.number;
            require(distance == 0 || distance <= -4 || distance >= 4,
                    "DVM partially overlapping parallel copy operands");
        }
    };
    std::vector<Move> pending, result;
    for (auto move : moves) {
        require(move.to.memory() || move.to.kind == Kind::Register, "DVM invalid copy destination");
        checkOverlap(move.from, move.to);
        for (auto previous : pending) {
            require(previous.to != move.to, "DVM conflicting parallel copy destinations");
            checkOverlap(previous.to, move.to);
            checkOverlap(previous.from, move.to);
            checkOverlap(previous.to, move.from);
        }
        pending.push_back(move);
    }
    pending.erase(std::remove_if(pending.begin(), pending.end(),
        [](Move m) { return m.from == m.to; }), pending.end());

    while (!pending.empty()) {
        auto ready = std::find_if(pending.begin(), pending.end(), [&](Move move) {
            return std::none_of(pending.begin(), pending.end(), [&](Move other) {
                return move.to == other.from;
            });
        });
        if (ready != pending.end()) {
            result.push_back(*ready);
            pending.erase(ready);
            continue;
        }
        // Break one cycle, including all uses of the saved value.
        Move first = pending.front();
        Operand temp = reg(first.floating ? Reg::Xmm15 : Reg::R11);
        result.push_back({first.to, temp, first.floating});
        for (auto& move : pending)
            if (move.from == first.to) move.from = temp;
    }
    return result;
}

namespace {
MachineInstr select(const Instruction& ir, const std::vector<Operand>& slots) {
    MachineInstr ins{Code::Movi};
    ins.span = ir.span;
    ins.breakpoint = ir.breakpoint;
    ins.pred = ir.pred;
    ins.yes = ir.yes.index;
    ins.no = ir.no.index;
    for (auto arg : ir.args) ins.uses.push_back(arg.index);
    if (ir.result) ins.defs.push_back(ir.result.index);
    if (ir.slot) ins.operand = slots.at(ir.slot.index);
    if (ir.symbol) ins.operand = symbol(ir.symbol.index);
    bool fp = ir.type == ValueType::F32;
    switch (ir.op) {
    case Op::ConstI32: case Op::ConstF32: case Op::Null:
        ins.operand = imm(ir.bits);
        break;
    case Op::SymbolAddr: case Op::AddressOfSlot: ins.code = Code::Lea; break;
    case Op::Copy: ins.code = fp ? Code::Movf : Code::Movi; break;
    case Op::BitCast: ins.code = Code::Movi; break;
    case Op::IntToFloat: ins.code = Code::I2f; break;
    case Op::FloatToInt: ins.code = Code::F2i; break;
    case Op::LoadSlot: ins.code = Code::LoadSlot; break;
    case Op::StoreSlot: ins.code = Code::StoreSlot; break;
    case Op::Load: ins.code = Code::Load; break;
    case Op::Store: ins.code = Code::Store; break;
    case Op::PtrAdd: case Op::Add: ins.code = fp ? Code::Addf : Code::Addi; break;
    case Op::Sub: ins.code = fp ? Code::Subf : Code::Subi; break;
    case Op::Mul: ins.code = fp ? Code::Mulf : Code::Muli; break;
    case Op::Div: ins.code = fp ? Code::Divf : Code::Divi; break;
    case Op::Neg:
        ins.code = fp ? Code::Mulf : Code::Neg;
        if (fp) ins.operand = imm(-1082130432); // -1.0f
        break;
    case Op::Not: ins.code = Code::Not; break;
    case Op::Rem: ins.code = Code::Modi; break; // MODI + REM are inseparable
    case Op::And: ins.code = Code::And; break;
    case Op::Or: ins.code = Code::Or; break;
    case Op::Xor: ins.code = Code::Xor; break;
    case Op::Shl: ins.code = Code::Shl; break;
    case Op::Shr: ins.code = Code::Shr; break;
    case Op::Compare: ins.code = Code::Compare; break;
    case Op::Call: case Op::CallIndirect: ins.code = Code::Call; break;
    case Op::Jump: ins.code = Code::Jmp; break;
    case Op::Branch: ins.code = Code::Branch; break;
    case Op::Return: ins.code = Code::Return; break;
    default: throw std::runtime_error("DVM invalid IR operation");
    }
    return ins;
}

void selectCopies(MachineBlock& block, const Copies& copies) {
    if (copies.empty()) return;
    MachineInstr ins{Code::ParallelCopy};
    for (const auto& copy : copies) {
        ins.defs.push_back(copy.first.index);
        ins.uses.push_back(copy.second.index);
    }
    block.instructions.push_back(std::move(ins));
}

std::vector<int> callArgs(const MachineInstr& ins) {
    if (ins.operand.kind == Kind::Symbol) return ins.uses;
    require(!ins.uses.empty(), "DVM missing indirect target");
    return {ins.uses.begin() + 1, ins.uses.end()};
}
} // namespace

MachineFunction selectInstructions(const Function& function) {
    verifyFrameObjects(function);
    MachineFunction mf;
    mf.types = function.values;
    mf.blocks.resize(function.blocks.size());
    std::vector<Operand> slots(function.slots.size());
    for (size_t i = 0; i < function.slots.size(); ++i) {
        const auto& slot = function.slots[i];
        if (slot.frameObject) mf.frame.objectSizes.push_back(slot.size);
        else if (!slot.promoted) slots[i] = frameSlot(mf.frame.locals++);
    }
    int object = 0;
    for (size_t i = 0; i < function.slots.size(); ++i)
        if (function.slots[i].frameObject) slots[i] = mf.frame.objectBase(object++);

    ControlFlow cfg(function);
    for (BlockId id : cfg.rpo) {
        const auto& source = function.get(id);
        require(source.phis.empty(), "DVM Phi survived SSA destruction");
        auto& block = mf.blocks.at(id.index);
        block.id = id.index;
        mf.order.push_back(id.index);
        for (BlockId s : cfg.succ.at(id.index)) {
            block.successors.push_back(s.index);
            mf.blocks.at(s.index).predecessors.push_back(id.index);
        }

        if (id == function.entry && !function.params.empty()) {
            MachineInstr parameters{Code::Parameters};
            for (ValueId value : function.params) parameters.defs.push_back(value.index);
            block.instructions.push_back(std::move(parameters));
        }
        selectCopies(block, source.entryCopies);
        for (const auto& ir : source.instructions) {
            auto ins = select(ir, slots);
            if (ins.code == Code::Call) {
                DvmAbi abi(mf.types, callArgs(ins), false);
                mf.frame.outgoingBytes = std::max(mf.frame.outgoingBytes, abi.outgoingBytes);
            }
            block.instructions.push_back(std::move(ins));
        }
        selectCopies(block, source.exitCopies);
        block.instructions.push_back(select(source.term, slots));
    }
    return mf;
}

namespace {
// Include definitions on predecessor edges after SSA destruction.
struct References { int uses = 0, defs = 0; };
std::vector<References> references(const MachineFunction& mf) {
    std::vector<References> refs(mf.types.size());
    for (int id : mf.order)
        for (const auto& ins : mf.blocks[id].instructions) {
            for (int v : ins.uses) ++refs.at(v).uses;
            for (int v : ins.defs) ++refs.at(v).defs;
        }
    return refs;
}
}

void combineBranches(MachineFunction& mf) {
    const auto refs = references(mf);
    auto& stats = mf.transforms["dvm-branch"];
    for (int id : mf.order) {
        auto& code = mf.blocks[id].instructions;
        if (code.empty() || code.back().code != Code::Branch) continue;
        auto& branch = code.back();
        if (code.size() < 2 || code[code.size()-2].code != Code::Compare) {
            ++stats.rejected["not-adjacent"];
            continue;
        }
        auto& cmp = code[code.size()-2];
        int result = cmp.defs.at(0);
        if (branch.uses.at(0) != result || refs[result].uses != 1 || refs[result].defs != 1) {
            ++stats.rejected["value-needed"];
            continue;
        }
        cmp.code = Code::CompareBranch;
        cmp.defs.clear();
        cmp.yes = branch.yes;
        cmp.no = branch.no;
        mf.blocks[id].branchSpan = branch.span;
        code.pop_back();
        ++stats.applied;
    }
}

void foldMoves(MachineFunction& mf) {
    auto& stats = mf.transforms["dvm-move"];
    auto refs = references(mf);
    std::vector<Operand> constants(mf.types.size());
    for (int id : mf.order) {
        auto& code = mf.blocks[id].instructions;
        for (size_t n = 0; n < code.size(); ++n) {
            auto& ins = code[n];
            if (ins.code != Code::Movi && ins.code != Code::Movf) continue;
            int v = ins.defs.front();
            if (refs[v].defs != 1) continue;
            if (ins.operand.kind == Kind::Immediate) {
                constants[v] = ins.operand;
            } else if (n + 1 < code.size() && code[n+1].code == ins.code &&
                       code[n+1].uses == ins.defs && refs[v].uses == 1 &&
                       mf.types[v] == mf.types[ins.uses.front()] &&
                       mf.types[v] == mf.types[code[n+1].defs.front()]) {
                code[n+1].uses = ins.uses;
                refs[v].uses = 0;
            }
        }
    }
    // Only immutable, single-definition literals can cross blocks or
    // calls. Keep the definition when an edge copy or call still uses it.
    for (int id : mf.order)
        for (auto& ins : mf.blocks[id].instructions) {
            if (ins.uses.size() != 2 || ins.operand.kind != Kind::None) continue;
            if (ins.code != Code::Compare && ins.code != Code::CompareBranch &&
                !(ins.code >= Code::Addi && ins.code <= Code::Shr)) continue;
            int right = ins.uses.back();
            if (constants[right].kind != Kind::Immediate) continue;
            ins.operand = constants[right];
            ins.uses.pop_back();
            --refs[right].uses;
            ++stats.applied; // Operand substitution, independent of dead moves.
        }
    for (int id : mf.order) {
        auto& code = mf.blocks[id].instructions;
        code.erase(std::remove_if(code.begin(), code.end(), [&](const MachineInstr& ins) {
            if (ins.code != Code::Movi && ins.code != Code::Movf) return false;
            const auto& ref = refs[ins.defs.front()];
            if (ref.uses || ref.defs != 1) {
                ++stats.rejected[ref.defs == 1 ? "value-needed" : "multiple-definitions"];
                return false;
            }
            ++stats.applied;
            return true;
        }), code.end());
    }
}

namespace {
using Live = std::set<int>;

void liveness(MachineFunction& mf) {
    std::vector<Live> uses(mf.blocks.size()), defs(mf.blocks.size());
    int time = 0;
    for (int id : mf.order) {
        auto& block = mf.blocks[id];
        block.liveIn.clear();
        block.liveOut.clear();
        for (auto& ins : block.instructions) {
            ins.position = time;
            time += 2;
            for (int value : ins.uses)
                if (!defs[id].count(value)) uses[id].insert(value);
            defs[id].insert(ins.defs.begin(), ins.defs.end());
        }
    }

    std::deque<int> queue(mf.order.rbegin(), mf.order.rend());
    std::vector<bool> queued(mf.blocks.size(), true);
    while (!queue.empty()) {
        int id = queue.front();
        queue.pop_front();
        queued[id] = false;
        auto& block = mf.blocks[id];
        Live in = uses[id];
        for (int s : block.successors)
            for (int value : mf.blocks[s].liveIn) {
                block.liveOut.insert(value);
                if (!defs[id].count(value)) in.insert(value);
            }
        if (in == block.liveIn) continue;
        block.liveIn.swap(in);
        for (int p : block.predecessors)
            if (!queued[p]) {
                queue.push_back(p);
                queued[p] = true;
            }
    }

    mf.intervals.assign(mf.types.size(), Interval{});
    auto touch = [&](int v, int pos) {
        auto& interval = mf.intervals.at(v);
        interval.begin = std::min(interval.begin, pos);
        interval.end = std::max(interval.end, pos + 1);
    };
    for (int id : mf.order) {
        const auto& block = mf.blocks[id];
        Live live = block.liveOut;
        for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
            const auto& ins = *it;
            for (int v : live) touch(v, ins.position + 1);
            for (int v : ins.defs) {
                touch(v, ins.position + 1);
                live.erase(v);
            }
            if (ins.code == Code::Call)
                for (int v : live) mf.intervals.at(v).crossesCall = true;
            live.insert(ins.uses.begin(), ins.uses.end());
            for (int v : live) touch(v, ins.position);
            mf.peakLive = std::max(mf.peakLive, int(live.size()));
        }
        require(live == block.liveIn, "DVM inconsistent block liveness");
    }
}

void scan(MachineFunction& mf, const std::vector<int>& sorted, int limit) {
    auto& intervals = mf.intervals;
    std::vector<int> active;
    for (int v : sorted) {
        auto& current = intervals[v];
        active.erase(std::remove_if(active.begin(), active.end(),
            [&](int a) { return intervals[a].end <= current.begin; }), active.end());

        const auto& candidates = pool(mf.types[v]);
        int victim = v;
        for (int i = 0; i < std::min(limit, int(candidates.size())); ++i) {
            Reg r = candidates[i];
            if (current.crossesCall && !DvmAbi::preserved(r)) continue;
            auto owner = std::find_if(active.begin(), active.end(),
                [&](int a) { return intervals[a].home == reg(r); });
            if (owner == active.end()) {
                current.home = reg(r);
                break;
            }
            if (intervals[*owner].end > intervals[victim].end) victim = *owner;
        }
        if (current.home.kind == Kind::None && victim != v) {
            std::swap(current.home, intervals[victim].home);
            active.erase(std::find(active.begin(), active.end(), victim));
        }
        if (current.home.kind == Kind::Register) active.push_back(v);
    }
}

// Linear scan uses a contiguous interval even for a value carried on a
// backedge. Look for holes where an instruction can overwrite its last
// input in place. The live sets, not the linear positions, decide safety.
void improveAssignments(MachineFunction& mf, AllocationOptions options, int limit) {
    std::vector<std::vector<int>> conflicts(mf.types.size());
    for (int id : mf.order) {
        const auto& block = mf.blocks[id];
        Live live = block.liveOut;
        for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
            // All destinations of a parallel copy must be distinct, even
            // if one result is dead. Bound work on very wide instructions.
            if (live.size() + it->defs.size() > 128) {
                if (options.reuseOperands) ++mf.transforms["dvm-regalloc"].rejected["pressure"];
                if (options.preferAbi) ++mf.transforms["dvm-call"].rejected["pressure"];
                return;
            }
            for (int v : it->defs) {
                for (int w : live) if (w != v) {
                    conflicts[v].push_back(w);
                    conflicts[w].push_back(v);
                }
                live.insert(v);
            }
            for (int v : it->defs) live.erase(v);
            live.insert(it->uses.begin(), it->uses.end());
        }
    }

    auto prefer = [&](int dst, Operand target, TransformStats& stats) {
        auto& value = mf.intervals[dst];
        if (target == value.home) return;
        if (target.kind != Kind::Register || value.home.kind != Kind::Register ||
            (value.crossesCall && !DvmAbi::preserved(target.reg))) {
            ++stats.rejected["ineligible"];
            return;
        }
        for (int other : conflicts[dst]) {
            if (mf.intervals[other].home == target) {
                ++stats.rejected["interference"];
                return;
            }
        }
        value.home = target;
        ++stats.applied;
    };
    if (options.reuseOperands) {
        auto& stats = mf.transforms["dvm-regalloc"];
        auto reuse = [&](int dst, int src) {
            if (mf.types[src] == mf.types[dst]) prefer(dst, mf.intervals[src].home, stats);
        };
        for (int id : mf.order) {
            for (const auto& ins : mf.blocks[id].instructions) {
                if (ins.code == Code::ParallelCopy) {
                    for (size_t i = 0; i < ins.defs.size(); ++i)
                        reuse(ins.defs[i], ins.uses[i]);
                } else if ((ins.code >= Code::Neg && ins.code <= Code::Shr) ||
                           ((ins.code == Code::Movi || ins.code == Code::Movf) && !ins.uses.empty())) {
                    reuse(ins.defs.front(), ins.uses.front());
                }
            }
        }
    }
    if (!options.preferAbi) return;
    auto& stats = mf.transforms["dvm-call"];
    for (int id : mf.order) {
        for (const auto& ins : mf.blocks[id].instructions) {
            bool incoming = ins.code == Code::Parameters;
            if (!incoming && ins.code != Code::Call) continue;
            auto values = incoming ? ins.defs : callArgs(ins);
            DvmAbi abi(mf.types, values, incoming);
            for (size_t i = 0; i < values.size(); ++i) {
                // ECX and XMM0/1 are ABI registers but reserved by the rewriter.
                const auto& regs = pool(mf.types[values[i]]);
                auto end = regs.begin() + std::min(limit, int(regs.size()));
                if (std::find(regs.begin(), end, abi.args[i].reg) != end)
                    prefer(values[i], abi.args[i], stats);
                else ++stats.rejected["stack-or-reserved"];
            }
        }
    }
}
} // namespace

void allocate(MachineFunction& mf, bool linear, bool reuseSlots, int registerLimit, AllocationOptions options) {
    registerLimit = std::max(registerLimit, 0);
    mf.spills = mf.reloads = mf.peakLive = mf.frame.spillWords = 0;
    mf.frame.saved.clear();
    liveness(mf);
    std::vector<int> sorted;
    for (int v = 0; v < int(mf.types.size()); ++v)
        if (mf.intervals[v].end) sorted.push_back(v);
    std::sort(sorted.begin(), sorted.end(), [&](int a, int b) {
        const auto& x = mf.intervals[a];
        const auto& y = mf.intervals[b];
        return std::tie(x.begin, x.end, a) < std::tie(y.begin, y.end, b);
    });
    if (linear) scan(mf, sorted, registerLimit);
    if (linear && (options.reuseOperands || options.preferAbi))
        improveAssignments(mf, options, registerLimit);

    std::vector<int> slotEnds;
    std::set<Reg> saved;
    for (int v : sorted) {
        auto& range = mf.intervals[v];
        if (range.home.kind == Kind::Register) {
            if (DvmAbi::preserved(range.home.reg)) saved.insert(range.home.reg);
            continue;
        }
        // Don't alias values read/written in the same parallel copy, even
        // though the half-open intervals touch only at the write position.
        int slot = int(slotEnds.size());
        if (linear && reuseSlots)
            for (int i = 0; i < slot; ++i)
                if (slotEnds[i] < range.begin) { slot = i; break; }
        if (slot == int(slotEnds.size())) slotEnds.push_back(0);
        slotEnds[slot] = range.end;
        range.home = frameSlot(mf.frame.firstSpill() + slot);
        ++mf.spills;
    }
    mf.frame.saved.assign(saved.begin(), saved.end());
    mf.frame.spillWords = int(slotEnds.size());
    verifyAllocation(mf);
}

void verifyAllocation(const MachineFunction& mf) {
    const auto& frame = mf.frame;
    require(frame.bytes() % 16 == 0, "DVM unaligned frame");
    const int firstSpill = frame.firstSpill();
    auto check = [&](const Live& live, bool acrossCall) {
        std::set<Reg> registers;
        std::set<int> offsets;
        for (int value : live) {
            auto loc = mf.intervals.at(value).home;
            if (loc.memory()) {
                require(loc.reg == Reg::Ebp && loc.number % 4 == 0 &&
                        loc.number < -4 * firstSpill && loc.number >= -4 * (firstSpill + frame.spillWords),
                        "DVM spill outside frame");
                require(offsets.insert(loc.number).second, "DVM overlapping spills");
            } else {
                const auto& valid = pool(mf.types.at(value));
                require(loc.kind == Kind::Register &&
                        std::find(valid.begin(), valid.end(), loc.reg) != valid.end(),
                        "DVM reserved or invalid register");
                require(registers.insert(loc.reg).second, "DVM overlapping registers");
                if (DvmAbi::preserved(loc.reg))
                    require(std::find(frame.saved.begin(), frame.saved.end(), loc.reg) != frame.saved.end(),
                            "DVM unsaved callee register");
                else require(!acrossCall, "DVM caller register live across call");
            }
        }
    };
    for (int id : mf.order) {
        const auto& block = mf.blocks.at(id);
        Live live = block.liveOut;
        for (auto it = block.instructions.rbegin(); it != block.instructions.rend(); ++it) {
            frame.checkFrameAccess(it->operand, it->code == Code::Lea);
            // Even a dead result writes its assigned location.
            live.insert(it->defs.begin(), it->defs.end());
            check(live, false);
            for (int d : it->defs) live.erase(d);
            if (it->code == Code::Call) check(live, true);
            live.insert(it->uses.begin(), it->uses.end());
            check(live, false);
        }
    }
}

} // namespace dumlet::backend::dvm
