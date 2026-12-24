#include "Dvm.h"
#include "Machine.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>

namespace dumlet::backend {
namespace dvm {
namespace {

struct InstructionLine {
    Code code;
    Operand src, dst;
    SourceSpan span;
};

const char* mnemonic(Code code) {
    constexpr const char* names[] = {
        "parameters", "parallel-copy", "load-slot", "store-slot", "load", "store", "compare", "compare-branch", "branch", "return",
        "label", ".loc", "push", "leave", "ret", "lea", "movi", "movf", "i2f", "f2i", "neg", "not",
        "addi", "subi", "muli", "divi", "addf", "subf", "mulf", "divf", "modi", "rem", "and", "or", "xor", "shl", "shr",
        "cmpi", "cmpf", "je", "jne", "jl", "jle", "jg", "jge", "jmp", "call"
    };
    static_assert(std::size(names) == size_t(Code::Call) + 1);
    return names[size_t(code)];
}

const char* registerName(Reg r) {
    constexpr const char* names[] = {
        "", "%eax", "%ebx", "%ecx", "%edx", "%esi", "%edi", "%esp", "%ebp", "%r8", "%r9", "%r10", "%r11",
        "%r12", "%r13", "%r14", "%r15", "%xmm0", "%xmm1", "%xmm2", "%xmm3", "%xmm4", "%xmm5", "%xmm6",
        "%xmm7", "%xmm8", "%xmm9", "%xmm10", "%xmm11", "%xmm12", "%xmm13", "%xmm14", "%xmm15"
    };
    static_assert(std::size(names) == size_t(Reg::Xmm15) + 1);
    if (r == Reg::None || size_t(r) >= std::size(names))
        throw std::runtime_error("DVM invalid physical register");
    return names[size_t(r)];
}

Code jumpIf(Predicate pred) {
    switch (pred) {
    case Predicate::Eq: return Code::Je;
    case Predicate::Ne: return Code::Jne;
    case Predicate::Lt: return Code::Jl;
    case Predicate::Le: return Code::Jle;
    case Predicate::Gt: return Code::Jg;
    case Predicate::Ge: return Code::Jge;
    }
    throw std::runtime_error("DVM invalid comparison");
}

std::string basename(const std::string& path) {
    return path.substr(path.find_last_of("/\\") + 1);
}

std::string location(SourceSpan where) {
    if (!where) return {};
    return where.Filename() + ":" + std::to_string(where.Line()) + ":" + std::to_string(where.Column());
}

void fail(SourceSpan where, const std::string& message) {
    throw std::runtime_error(location(where) + " DVM: " + message);
}

// The DVM lexer allows 71 bytes including the colon of a label. It also
// classifies an unqualified opcode as an instruction in operand position.
void checkName(const std::string& name) {
    const std::string first = "_abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ.";
    const std::string all = first + "$0123456789";
    if (name.empty() || name.size() > 70 || first.find(name[0]) == std::string::npos ||
        name.find_first_not_of(all) != std::string::npos)
        fail({}, "unrepresentable symbol '" + name + "'");
    for (int i = int(Code::Push); i <= int(Code::Call); ++i)
        if (name == mnemonic(Code(i))) fail({}, "reserved DVM name '" + name + "'");
    static const std::set<std::string> reserved = {
        "int", "nop", "pushf", "popf", "inc", "dec", "prn", "jz", "jnz", "jb", "jbe", "ja", "jae", "loc", "pop",
        ".text", ".globl", ".type", ".size", ".data", ".section", ".byte", ".int", ".quad", ".ascii", ".balign",
        ".p2align", ".rodata", ".end", ".file", ".loc"
    };
    if (reserved.count(name)) fail({}, "reserved DVM name '" + name + "'");
}

void checkCalls(const Module& module, const Function& f) {
    // A literal format may not read beyond the fixed register arrays in
    // dvm_ffi.c, even if its overload declares too few arguments.
    std::map<int, const std::string*> strings;
    for (const auto& data : module.data)
        if (!data.items.empty())
            if (auto text = std::get_if<std::string>(&data.items.front()))
                strings[data.symbol.index] = text;
    std::map<int, const std::string*> formats;
    for (const auto& block : f.blocks)
        if (!block.removed)
            for (const auto& ir : block.instructions)
                if (ir.op == Op::SymbolAddr && strings.count(ir.symbol.index))
                    formats[ir.result.index] = strings.at(ir.symbol.index);
    for (const auto& block : f.blocks) {
        if (block.removed) continue;
        for (const auto& ir : block.instructions) {
            if (ir.op != Op::Call) continue;
            const auto& callee = module.get(ir.symbol);
            if (!callee.external) continue;
            int ni = 0, nf = 0;
            for (ValueId arg : ir.args)
                if (f.type(arg) == ValueType::F32) ++nf; else ++ni;
            if (ni > 6 || nf > 8)
                fail(ir.span, callee.name + " FFI argument limit exceeded (integer " +
                     std::to_string(ni) + ", float " + std::to_string(nf) + ")");
            if (callee.name.substr(0, callee.name.find('.')) != "printf" || ir.args.empty()) continue;
            auto format = formats.find(ir.args[0].index);
            if (format == formats.end()) continue;
            int ints = 0, floats = 0;
            auto& text = *format->second;
            for (size_t i = 0; i < text.size() && text[i]; ++i) {
                if (text[i] != '%') continue;
                if (++i == text.size() || !text[i]) fail(ir.span, "incomplete printf format");
                if (text[i] == 'f') ++floats;
                else if (text[i] == 'c' || text[i] == 'd' || text[i] == 's') ++ints;
            }
            if (ints > 5 || floats > 5)
                fail(ir.span, "printf format exceeds the five integer or five float argument limit");
        }
    }
}

bool commutativeInteger(Code code) {
    return code == Code::Addi || code == Code::Muli || code == Code::And ||
           code == Code::Or || code == Code::Xor;
}

class Rewriter {
    MachineFunction& mf;
    bool debug, optimize, fold, forwardResult;
    int nextLabel;
    SourceSpan current;
    std::vector<InstructionLine> lines;

    Operand home(int v) const { return mf.intervals.at(v).home; }
    bool floating(int v) const { return mf.types.at(v) == ValueType::F32; }

    void emit(Code code, Operand src = {}, Operand dst = {}) {
        if (optimize && !lines.empty()) {
            const auto& previous = lines.back();
            if (code == Code::Label && previous.code == Code::Jmp && previous.src == src)
                lines.pop_back();
            else if ((code == Code::Movi || code == Code::Movf) && previous.code == code &&
                     src.kind == Kind::Register && dst.kind == Kind::Register &&
                     ((src == previous.src && dst == previous.dst) || (src == previous.dst && dst == previous.src)))
                return;
        }
        lines.push_back({code, src, dst, current});
    }

    // Memory-to-memory transfers use a different temporary from the one
    // holding an indirect call target and the one breaking copy cycles.
    void move(Operand from, Operand to, bool fp = false, Reg scratch = Reg::Eax) {
        if (from == to) return;
        Code code = fp ? Code::Movf : Code::Movi;
        if (from.memory() && to.memory()) {
            Operand work = reg(fp ? Reg::Xmm1 : scratch);
            emit(code, from, work);
            from = work;
        }
        emit(code, from, to);
    }

    void copies(std::vector<Move> moves) {
        for (auto m : resolveParallelCopies(std::move(moves)))
            move(m.from, m.to, m.floating, Reg::Eax);
    }

    void enter() {
        const auto& frame = mf.frame;
        emit(Code::Push, reg(Reg::Ebp));
        emit(Code::Movi, reg(Reg::Esp), reg(Reg::Ebp));
        if (frame.bytes()) emit(Code::Subi, imm(frame.bytes()), reg(Reg::Esp));
        for (int i = 0; i < int(frame.saved.size()); ++i)
            emit(Code::Movi, reg(frame.saved[i]), frame.savedSlot(i));
    }

    void leave() {
        const auto& frame = mf.frame;
        for (int i = int(frame.saved.size()) - 1; i >= 0; --i)
            emit(Code::Movi, frame.savedSlot(i), reg(frame.saved[i]));
        emit(Code::Leave);
        emit(Code::Ret);
    }

    void call(const MachineInstr& ins, bool keepResult = false) {
        Operand target = ins.operand;
        auto values = ins.uses;
        if (target.kind != Kind::Symbol) {
            // Protect the table slot before shuffling argument registers.
            // The VM's indirect CALL itself dereferences the slot exactly once.
            move(home(values.at(0)), reg(Reg::Eax));
            values.erase(values.begin());
            target = mem(Reg::Eax);
        }
        DvmAbi abi(mf.types, values, false);
        // Stack arguments must be written before register shuffles. Eax is
        // reserved for the indirect target, so use Ecx before populating it.
        std::vector<Move> moves;
        for (size_t i = 0; i < values.size(); ++i) {
            int v = values[i];
            if (abi.args[i].memory()) move(home(v), abi.args[i], floating(v), Reg::Ecx);
            else moves.push_back({home(v), abi.args[i], floating(v)});
        }
        copies(std::move(moves));
        emit(Code::Call, target);
        if (!keepResult && !ins.defs.empty()) {
            int v = ins.defs.front();
            move(reg(DvmAbi::result(mf.types.at(v))), home(v), floating(v));
        }
    }

    // A returned call may feed one final two-address operation. No value
    // escapes this block after RET, so keep the result in EAX or XMM0.
    bool returnCall(const std::vector<MachineInstr>& code, size_t i) {
        const auto& invoke = code[i];
        if (invoke.defs.empty() || code.back().code != Code::Return) return false;
        const auto& ret = code.back();
        if (i + 2 == code.size() && invoke.defs == ret.uses) {
            call(invoke, true);
        } else if (i + 3 == code.size()) {
            const auto& op = code[i+1];
            if (op.defs != ret.uses || op.uses.empty() ||
                !((op.code >= Code::Addi && op.code <= Code::Divf) ||
                  (op.code >= Code::And && op.code <= Code::Shr))) return false;
            int result = invoke.defs.front();
            Operand acc = reg(DvmAbi::result(mf.types[result]));
            Operand rhs = op.operand;
            if (op.uses.front() == result) {
                if (op.uses.size() == 2)
                    rhs = op.uses[1] == result ? acc : home(op.uses[1]);
            } else if (commutativeInteger(op.code) && op.uses.size() == 2 && op.uses[1] == result) {
                rhs = home(op.uses.front());
            } else return false;
            call(invoke, true);
            current = op.span;
            emit(op.code, rhs, acc);
        } else return false;
        current = ret.span;
        leave();
        return true;
    }

    void rewrite(const MachineInstr& ins, const MachineBlock& block) {
        const auto& uses = ins.uses;
        const auto& defs = ins.defs;
        Operand a = uses.empty() ? Operand{} : home(uses.front());
        Operand b = uses.size() < 2 ? ins.operand : home(uses[1]);
        Operand dst = defs.empty() ? Operand{} : home(defs.front());
        bool fp = !defs.empty() && floating(defs.front());
        Operand work = dst.memory() ? reg(fp ? Reg::Xmm0 : Reg::Eax) : dst;
        switch (ins.code) {
        case Code::Parameters: {
            DvmAbi abi(mf.types, defs, true);
            std::vector<Move> moves;
            for (size_t i = 0; i < defs.size(); ++i)
                moves.push_back({abi.args[i], home(defs[i]), floating(defs[i])});
            // Register sources have to be drained before a stack-to-stack
            // transfer is allowed to use an incoming register as scratch.
            auto sequence = resolveParallelCopies(std::move(moves));
            for (auto m : sequence)
                if (!(m.from.memory() && m.to.memory())) move(m.from, m.to, m.floating);
            for (auto m : sequence)
                if (m.from.memory() && m.to.memory()) move(m.from, m.to, m.floating);
            break;
        }
        case Code::ParallelCopy: {
            std::vector<Move> moves;
            for (size_t i = 0; i < defs.size(); ++i)
                moves.push_back({home(uses.at(i)), home(defs[i]), floating(defs[i])});
            copies(std::move(moves));
            break;
        }
        case Code::Movf: case Code::Movi:
            move(uses.empty() ? ins.operand : a, dst, ins.code == Code::Movf);
            break;
        case Code::Lea:
            emit(Code::Lea, ins.operand, work);
            move(work, dst);
            break;
        case Code::LoadSlot:
            move(ins.operand, dst, fp);
            break;
        case Code::StoreSlot:
            move(a, ins.operand, floating(uses.front()));
            break;
        case Code::Load: case Code::Store: {
            Operand base = reg(Reg::Ecx);
            if (fold && a.kind == Kind::Register) {
                base = a;
                ++mf.transforms["dvm-move"].applied;
            } else move(a, base);
            if (ins.code == Code::Load) move(mem(base.reg), dst, fp);
            else move(b, mem(base.reg), floating(uses[1]));
            break;
        }
        case Code::I2f: case Code::F2i:
            emit(ins.code, a, work);
            move(work, dst, fp);
            break;
        case Code::Compare: case Code::CompareBranch: {
            bool fcmp = floating(uses.front());
            if (a.memory()) {
                auto scratch = reg(fcmp ? Reg::Xmm0 : Reg::Eax);
                move(a, scratch, fcmp);
                a = scratch;
            }
            emit(fcmp ? Code::Cmpf : Code::Cmpi, b, a);
            if (ins.code == Code::CompareBranch) {
                current = block.branchSpan;
                emit(jumpIf(ins.pred), label(ins.yes));
                emit(Code::Jmp, label(ins.no));
                break;
            }
            auto yes = label(nextLabel++);
            auto done = label(nextLabel++);
            emit(jumpIf(ins.pred), yes);
            move(imm(0), dst);
            emit(Code::Jmp, done);
            emit(Code::Label, yes);
            move(imm(1), dst);
            emit(Code::Label, done);
            break;
        }
        case Code::Call:
            call(ins);
            break;
        case Code::Jmp:
            emit(Code::Jmp, label(ins.yes));
            break;
        case Code::Branch:
            emit(Code::Cmpi, imm(0), a);
            emit(Code::Jne, label(ins.yes));
            emit(Code::Jmp, label(ins.no));
            break;
        case Code::Return:
            if (!uses.empty())
                move(a, reg(DvmAbi::result(mf.types[uses.front()])), floating(uses.front()));
            leave();
            break;
        default:
            // Two-address arithmetic writes the left operand first. If
            // linear scan reused the right operand, keep it until read.
            if (b == work && a != work) {
                if (fold && commutativeInteger(ins.code)) {
                    std::swap(a, b);
                    ++mf.transforms["dvm-move"].applied;
                } else work = reg(fp ? Reg::Xmm0 : Reg::Eax);
            }
            move(a, work, fp);
            if (ins.code == Code::Neg || ins.code == Code::Not)
                emit(ins.code, work);
            else {
                emit(ins.code, b, work);
                if (ins.code == Code::Modi) emit(Code::Rem, work);
            }
            move(work, dst, fp);
            break;
        }
    }

public:
    Rewriter(MachineFunction& f, bool debug, bool optimize, bool fold, bool forwardResult)
        : mf(f), debug(debug), optimize(optimize), fold(fold), forwardResult(forwardResult),
          nextLabel(int(f.blocks.size())) {}

    std::vector<InstructionLine> run() {
        enter();
        SourceSpan previous;
        for (int id : mf.order) {
            current = {};
            emit(Code::Label, label(id));
            const auto& code = mf.blocks[id].instructions;
            for (size_t i = 0; i < code.size(); ++i) {
                const auto& ins = code[i];
                current = ins.span;
                if (forwardResult && ins.code == Code::Call) {
                    auto& stats = mf.transforms["dvm-call"];
                    if (returnCall(code, i)) {
                        ++stats.applied;
                        break;
                    }
                    ++stats.rejected["not-returned"];
                }
                if (debug && current && ins.breakpoint &&
                    (previous.file != current.file || previous.Line() != current.Line())) {
                    emit(Code::Location);
                    previous = current;
                }
                rewrite(ins, mf.blocks[id]);
            }
        }
        return std::move(lines);
    }
};

void verifyLines(MachineFunction& mf, const std::vector<InstructionLine>& lines) {
    const auto& frame = mf.frame;
    const int firstSpill = frame.firstSpill();
    std::set<int> labels;
    for (auto& line : lines)
        if (line.code == Code::Label && !labels.insert(line.src.number).second)
            fail(line.span, "duplicate block label");
    Code previous = Code::Location;
    for (auto& line : lines) {
        auto code = line.code;
        if (code < Code::Label) fail(line.span, "unresolved machine instruction");
        if (code >= Code::Je && code <= Code::Jmp &&
            (line.src.kind != Kind::Label || !labels.count(line.src.number)))
            fail(line.span, "unresolved branch destination");
        if (code >= Code::Je && code <= Code::Jge && previous != Code::Cmpi && previous != Code::Cmpf)
            fail(line.span, "conditional jump without flags");
        if ((previous == Code::Modi) != (code == Code::Rem))
            fail(line.span, "unpaired remainder result");
        if (code == Code::Ret && previous != Code::Leave) fail(line.span, "ret without leave");
        if (line.src.memory() && line.dst.memory()) fail(line.span, "unresolved memory transfer");
        if (code >= Code::Push && code != Code::Leave && code != Code::Ret && line.src.kind == Kind::None)
            fail(line.span, "missing operand");
        if (code >= Code::Lea && code <= Code::Cmpf && code != Code::Rem &&
            code != Code::Neg && code != Code::Not && line.dst.kind == Kind::None)
            fail(line.span, "missing destination");
        for (Operand x : {line.src, line.dst}) {
            if (!x.memory()) continue;
            frame.checkFrameAccess(x, code == Code::Lea && x == line.src);
            if (x.reg == Reg::Esp && (x.number < 0 || x.number >= frame.outgoingBytes || x.number % 4))
                fail(line.span, "outgoing argument out of bounds");
        }
        if (line.src.memory() && line.src.reg == Reg::Ebp && line.src.number < -4 * firstSpill &&
            line.src.number >= -4 * (firstSpill + frame.spillWords))
            ++mf.reloads;
        previous = code;
    }
}

void printString(std::ostream& out, const std::string& data) {
    // The VM decodes only \n and \r, copies into a 512-byte buffer and
    // scans preprocessing directives even inside strings. Pack other cases
    // into little-endian words so embedded zeros and quotes round-trip.
    std::string escaped;
    bool literal = data.find("%include") == std::string::npos && data.find("%define") == std::string::npos;
    for (unsigned char c : data) {
        if (c == '\n') escaped += "\\n";
        else if (c == '\r') escaped += "\\r";
        else {
            if (!c || c == '"' || c == '\\' || c >= 128 || c == 26) literal = false;
            escaped += char(c);
        }
    }
    if (literal && escaped.size() < 510) {
        out << "\t.ascii \"" << escaped << "\"\n\t.byte 0\n";
        return;
    }
    const size_t padded = ((escaped.size() + 2 + 3) & ~size_t(3)) + 4;
    for (size_t n = 0; n < padded; n += 4) {
        uint32_t bits = 0;
        for (size_t k = 0; k < 4 && n + k < data.size(); ++k)
            bits |= uint32_t(static_cast<unsigned char>(data[n + k])) << (8 * k);
        out << "\t.int " << bits << "\n";
    }
}

void printData(const Module& module, std::ostream& out) {
    std::set<int> defined;
    for (const auto& f : module.functions) defined.insert(f.symbol.index);
    for (const auto& data : module.data) {
        const auto& name = module.get(data.symbol).name;
        out << ".data\n.balign " << data.alignment << "\n" << name << ":\n";
        if (data.items.empty()) fail({}, "empty data object " + name);
        for (const auto& item : data.items) {
            if (auto bits = std::get_if<int32_t>(&item)) {
                // The parser retains a minus sign until the next label.
                out << "\t.int " << uint32_t(*bits) << "\n";
            } else if (auto text = std::get_if<std::string>(&item)) {
                printString(out, *text);
            } else {
                auto relocation = std::get<Relocation>(item);
                const auto& target = module.get(relocation.symbol).name;
                if (relocation.offset != 0 || !defined.count(relocation.symbol.index))
                    fail({}, "unsupported or unresolved relocation " + name + " -> " + target);
                out << "\t.int " << target << "+0\n";
            }
        }
        if (!defined.insert(data.symbol.index).second) fail({}, "duplicate data " + name);
    }
    out << ".section .end\n";
}

struct Stats {
    int64_t bytes = 0, spills = 0, reloads = 0, spillBytes = 0;
    int64_t objectBytes = 0;
    int peakLive = 0, peakFrameBytes = 0;

    void add(const MachineFunction& f) {
        bytes += f.frame.bytes();
        objectBytes += f.frame.objectBytes();
        peakFrameBytes = std::max(peakFrameBytes, f.frame.bytes());
        spills += f.spills;
        reloads += f.reloads;
        spillBytes += f.frame.spillWords * 4;
        peakLive = std::max(peakLive, f.peakLive);
    }

    void print(std::ostream& out) const {
        out << " frameBytes=" << bytes << " spills=" << spills << " reloads=" << reloads
            << " peakLive=" << peakLive << " spillBytes=" << spillBytes;
        if (objectBytes) out << " objectBytes=" << objectBytes << " peakFrameBytes=" << peakFrameBytes;
        out << "\n";
    }
};

class Printer {
    const Module& module;
    std::ostringstream out;
    std::map<std::string, int> files;
    std::set<std::string> names;
    std::map<int, std::string> labels;
    int function = 0;

    std::string operand(Operand x) {
        switch (x.kind) {
        case Kind::Register: return registerName(x.reg);
        case Kind::Memory:
            return (x.number ? std::to_string(x.number) : std::string()) + "(" + registerName(x.reg) + ")";
        case Kind::Immediate: return "$" + std::to_string(x.number);
        case Kind::Symbol: return module.symbols.at(x.number).name;
        case Kind::Label: {
            auto& name = labels[x.number];
            if (name.empty()) {
                name = ".Ld" + std::to_string(function) + "_" + std::to_string(x.number);
                while (!names.insert(name).second) name += "_";
                checkName(name);
            }
            return name;
        }
        default: fail({}, "missing physical operand"); return {};
        }
    }

    void printLocation(SourceSpan span) {
        auto file = files.find(basename(span.Filename()));
        if (file == files.end()) fail(span, "debug file missing from module");
        out << "\t.loc " << file->second << " " << span.Line() << " " << span.Column() << "\n";
    }

public:
    Printer(const Module& m, bool debug) : module(m) {
        // Keep .type for function symbols. The length-delimited prefix is
        // consumed before the legacy instruction lexer and uses logical LF.
        if (!m.runtimeTypes.empty()) {
            std::ostringstream records;
            int id = 0;
            for (auto& type : m.runtimeTypes) {
                records << ++id << ' ' << type.kind << ' ' << type.parent << ' ' << type.interfaces.size();
                for (auto iface : type.interfaces) records << ' ' << iface;
                records << ' ' << type.name << '\n';
            }
            auto body = records.str();
            out << ".reflection 1 " << id << ' ' << body.size() << '\n' << body;
        }
        for (const auto& sym : module.symbols) {
            checkName(sym.name);
            if (!names.insert(sym.name).second) fail({}, "duplicate symbol " + sym.name);
        }
        if (debug) {
            for (auto& file : module.files) {
                auto name = basename(file);
                if (name.empty() || name.find_first_of("\"\n\r") != std::string::npos ||
                    name.find("%include") != std::string::npos || name.find("%define") != std::string::npos)
                    fail({}, "invalid debug file " + file);
                if (files.count(name)) continue;
                int index = int(files.size()) + 1;
                files.emplace(name, index);
                out << ".file " << index << " \"" << name << "\"\n";
            }
        }
    }

    void print(const std::string& name, const std::vector<InstructionLine>& lines, std::ostream* dump) {
        ++function;
        labels.clear();
        out << ".text\n.globl " << name << "\n" << name << ":\n";
        if (dump) *dump << "physical " << name << "\n";
        for (const auto& line : lines) {
            if (line.code == Code::Label) {
                out << operand(line.src) << ":\n";
                if (dump) *dump << operand(line.src) << ":\n";
            } else if (line.code == Code::Location) {
                printLocation(line.span);
            } else {
                std::string text = mnemonic(line.code);
                if (line.src.kind != Kind::None) text += " " + operand(line.src);
                if (line.dst.kind != Kind::None) text += ", " + operand(line.dst);
                out << '\t' << text << "\n";
                if (dump) *dump << "  " << text << "  " << location(line.span) << "\n";
            }
        }
        out << ".type " << name << ", @function\n.size " << name << ", .-" << name << "\n";
    }

    void printAllocation(const MachineFunction& mf, const std::string& name, std::ostream& stream) {
        stream << "function " << name;
        Stats stats;
        stats.add(mf);
        stats.print(stream);
        for (const auto& [pass, result] : mf.transforms) {
            int count = result.applied;
            for (const auto& item : result.rejected) count += item.second;
            stream << "  pass " << pass << " candidates=" << count << " applied=" << result.applied;
            for (const auto& [reason, n] : result.rejected) stream << " reject-" << reason << "=" << n;
            stream << "\n";
        }
        for (size_t i = 0; i < mf.intervals.size(); ++i) {
            const auto& interval = mf.intervals[i];
            if (interval.end == 0) continue;
            stream << "  v" << i << " [" << interval.begin << "," << interval.end << ") "
                   << operand(interval.home) << (interval.crossesCall ? " across-call" : "") << "\n";
        }
    }

    void printMachine(const MachineFunction& mf, const std::string& name, std::ostream& stream) {
        stream << "machine " << name << "\n";
        for (int id : mf.order) {
            auto& block = mf.blocks[id];
            stream << "B" << id << " in";
            for (int v : block.liveIn) stream << " v" << v;
            stream << " out";
            for (int v : block.liveOut) stream << " v" << v;
            stream << "\n";
            for (auto& ins : block.instructions) {
                stream << "  " << ins.position << ":";
                for (int d : ins.defs) stream << " v" << d;
                if (!ins.defs.empty()) stream << " =";
                stream << " " << mnemonic(ins.code);
                if (ins.code == Code::CompareBranch) stream << "." << mnemonic(jumpIf(ins.pred));
                if (ins.operand.kind != Kind::None) stream << " " << operand(ins.operand);
                for (int v : ins.uses) stream << " v" << v;
                if (ins.yes >= 0) stream << " B" << ins.yes;
                if (ins.no >= 0) stream << " B" << ins.no;
                stream << "  " << location(ins.span) << "\n";
            }
        }
    }

    std::string finish() {
        printData(module, out);
        return out.str();
    }
};

} // namespace
} // namespace dvm

std::string emitDvm(const Module& module, bool debug, bool linear, int opt,
                    std::ostream* allocationDump, std::ostream* machineDump,
                    const std::set<std::string>& disabled, DvmMap* map) {
    dvm::Printer printer(module, debug);
    if (map) *map = {};
    dvm::Stats totals;
    const bool optimize = opt == 2 && !debug;
    for (const auto& function : module.functions) {
        auto& name = module.get(function.symbol).name;
        try {
            dvm::checkCalls(module, function);
            auto mf = dvm::selectInstructions(function);
            if (optimize && !disabled.count("dvm-branch")) dvm::combineBranches(mf);
            const bool fold = optimize && !disabled.count("dvm-move");
            if (fold) dvm::foldMoves(mf);
            dvm::AllocationOptions allocation;
            allocation.reuseOperands = optimize && !disabled.count("dvm-regalloc");
            allocation.preferAbi = optimize && !disabled.count("dvm-call");
            dvm::allocate(mf, linear, opt == 2, INT_MAX, allocation);
            if (machineDump) printer.printMachine(mf, name, *machineDump);
            auto lines = dvm::Rewriter(mf, debug, optimize, fold, allocation.preferAbi).run();
            dvm::verifyLines(mf, lines);
            // Only map final, verified lines. verifyLines enforces adjacent
            // compare/jump and modi/rem, so FLAGS and remainder cannot cross
            // calls. The allocator keeps live-across-call values in saved homes.
            if (map && !debug) {
                const int entry = int(map->positions.size());
                for (const auto& line : lines) {
                    if (line.code == dvm::Code::Label) continue;
                    if (line.code == dvm::Code::Call && line.src.kind == dvm::Kind::Symbol) {
                        SymbolId target{line.src.number};
                        if (!module.get(target).external)
                            map->sites.push_back({int(map->positions.size()),function.symbol,target});
                    }
                    map->positions.push_back(line.span);
                }
                const auto& sig = module.get(function.symbol).signature;
                const bool scalar = sig.result == ValueType::I32 && sig.params.size() == 1 &&
                    sig.params[0] == ValueType::I32 &&
                    dvm::DvmAbi(sig.params, {0}, true).args.front() == dvm::reg(dvm::Reg::Edi) &&
                    dvm::DvmAbi::result(sig.result) == dvm::Reg::Eax;
                map->functions.push_back({function.symbol,entry,int(map->positions.size()),mf.frame.bytes(),scalar});
            }
            if (allocationDump) printer.printAllocation(mf, name, *allocationDump);
            printer.print(name, lines, machineDump);
            totals.add(mf);
        } catch (const std::exception& e) {
            throw std::runtime_error("DVM function " + name + ": " + e.what());
        }
    }
    if (allocationDump) {
        *allocationDump << "total";
        totals.print(*allocationDump);
    }
    return printer.finish();
}

} // namespace dumlet::backend
