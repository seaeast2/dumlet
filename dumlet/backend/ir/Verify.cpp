#include "IR.h"
#include "FrameObjects.h"
#include <set>
#include <sstream>
#include <stdexcept>

namespace dumlet::backend {
using T = ValueType;

const char* name(Op op) {
    static constexpr const char* names[] = {
        "Invalid","ConstI32","ConstF32","Null","SymbolAddr","Copy",
        "Add","Sub","Mul","Div","Rem","Neg","And","Or","Xor","Not","Shl","Shr",
        "Compare","IntToFloat","FloatToInt","BitCast",
        "LoadSlot","StoreSlot","AddressOfSlot","PtrAdd","Load","Store",
        "Call","CallIndirect","TaskCreate","Await","Jump","Branch","Return","TaskComplete"
    };
    return names[static_cast<int>(op)];
}
const char* name(T t) {
    static constexpr const char* names[] = {"Void","I32","F32","Ptr"};
    return names[static_cast<int>(t)];
}
const char* name(Ownership kind) {
    static constexpr const char* names[] = {
        "none","allocate","retain","release","pin","unpin","init-vtable","default-ctor",
        "register-array","collect","delete","free","manual","observe"
    };
    return names[static_cast<int>(kind)];
}

// Analyses are short-lived. Include the actual operands, edges and layout in
// their verification stamp, even when an edit did not change the IR size.
std::uint64_t analysisFingerprint(const Function& f) {
    std::uint64_t hash = 14695981039346656037ULL;
    auto add = [&](auto n) { hash = (hash ^ static_cast<std::uint64_t>(n)) * 1099511628211ULL; };
    auto id = [&](auto x) { add(x.index); add(x.owner); };
    auto instruction = [&](const Instruction& i) {
        add(i.op); add(i.type); id(i.result); id(i.slot); id(i.symbol);
        add(i.bits); add(i.pred); add(i.width); add(i.alignment);
        add(i.ownership); add(i.stackBytes); add(i.breakpoint); id(i.yes); id(i.no);
        add(i.jitArrayCount); add(i.jitArrayElement); add(i.jitLiteralIndex); add(i.jitIndex);
        add(i.signature.result); add(i.signature.params.size());
        for (auto t : i.signature.params) add(t);
        add(i.args.size());
        for (auto v : i.args) id(v);
    };
    id(f.symbol); id(f.entry); add(f.params.size()); add(f.values.size()); add(f.slots.size());
    for (auto [v,t] : f.tasks) { id(v); add(t); }
    for (auto [s,t] : f.taskSlots) { id(s); add(t); }
    for (auto v : f.params) id(v);
    for (auto t : f.values) add(t);
    for (auto& s : f.slots) {
        add(s.type); add(s.pinned); add(s.exposed); add(s.promoted);
        add(s.size); add(s.alignment); add(s.ownership); add(s.frameObject);
    }
    for (auto& b : f.blocks) if (!b.removed) {
        id(b.id); add(b.phis.size()); add(b.instructions.size());
        for (auto& p : b.phis) {
            id(p.result); id(p.slot); add(p.inputs.size());
            for (auto [from,v] : p.inputs) { id(from); id(v); }
        }
        for (auto& i : b.instructions) instruction(i);
        instruction(b.term);
    }
    return hash;
}

namespace {
void location(std::ostream& out, SourceSpan span) {
    if (span) out << " @" << span.file->id << ':' << span.Filename() << ':'
                  << span.Line() << ':' << span.Column() << " [" << span.begin << ',' << span.end << ')';
}
void check(bool ok, const std::string& what) {
    if (!ok) throw std::logic_error(what);
}
void expect(T type, T wanted) {
    if (type != wanted) throw std::logic_error(std::string("expected ") + name(wanted) + ", got " + name(type));
}
void checkTypes(const Module& m, const Function& f, const Instruction& i) {
    auto count = [&](size_t n){ check(i.args.size() == n,"operand count"); };
    auto arg = [&](size_t n){ return f.type(i.args.at(n)); };
    auto binary = [&](T t){ count(2); expect(arg(0),t); expect(arg(1),t); };
    auto slot = [&]() {
        check(i.slot && i.slot.owner == f.symbol.index,"invalid slot");
        auto& s = f.slots.at(i.slot.index);
        check(!s.promoted,"access to promoted slot");
        check(!s.frameObject || i.op == Op::AddressOfSlot,"scalar access to frame object");
        return s.type;
    };
    auto result = [&](T t){ expect(i.type,t); };
    auto nonVoid = [&](){ check(i.type != T::Void,"Void result"); };
    auto numeric = [&](){ check(i.type == T::I32 || i.type == T::F32,"expected numeric type"); };
    auto memory = [&](){
        check(i.width == 4 && (i.alignment == 1 || i.alignment == 2 || i.alignment == 4),"memory access");
    };
    check(bool(i.result) == (i.type != T::Void),"wrong result ID");
    if (i.ownership != Ownership::None) {
        check(i.ownership == Ownership::InitVtable ? i.op == Op::Store : i.op == Op::Call,
              "invalid ownership operation");
        if (i.ownership == Ownership::Allocate) result(T::Ptr);
        if (i.ownership == Ownership::Retain || i.ownership == Ownership::Release ||
            i.ownership == Ownership::Pin || i.ownership == Ownership::Unpin) {
            count(1); expect(arg(0),T::Ptr); result(T::Void);
        }
    }
    check(!i.stackBytes || (i.ownership == Ownership::Allocate && i.stackBytes > 0 &&
          i.stackBytes % 4 == 0),"invalid allocation layout");
    if (i.result) expect(f.type(i.result),i.type);
    switch (i.op) {
    case Op::ConstI32: count(0); result(T::I32); break;
    case Op::ConstF32: count(0); result(T::F32); break;
    case Op::Null: count(0); result(T::Ptr); break;
    case Op::SymbolAddr: count(0); m.get(i.symbol); result(T::Ptr); break;
    case Op::Copy: count(1); result(arg(0)); break;
    case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: numeric(); binary(i.type); break;
    case Op::Rem: case Op::And: case Op::Or: case Op::Xor: case Op::Shl: case Op::Shr:
        result(T::I32); binary(T::I32); break;
    case Op::Neg: numeric(); count(1); result(arg(0)); break;
    case Op::Not: count(1); result(T::I32); expect(arg(0),T::I32); break;
    case Op::Compare:
        check(i.pred >= Predicate::Eq && i.pred <= Predicate::Ge,"invalid comparison predicate");
        count(2); expect(arg(0),arg(1)); result(T::I32); break;
    case Op::IntToFloat: count(1); expect(arg(0),T::I32); result(T::F32); break;
    case Op::FloatToInt: count(1); expect(arg(0),T::F32); result(T::I32); break;
    case Op::BitCast: count(1); nonVoid(); break;
    case Op::LoadSlot: count(0); memory(); result(slot()); break;
    case Op::StoreSlot: count(1); memory(); result(T::Void); expect(arg(0),slot()); break;
    case Op::AddressOfSlot: count(0); slot(); result(T::Ptr); break;
    case Op::PtrAdd: count(2); expect(arg(0),T::Ptr); expect(arg(1),T::I32); result(T::Ptr); break;
    case Op::Load: count(1); memory(); expect(arg(0),T::Ptr); nonVoid(); break;
    case Op::Store: count(2); memory(); expect(arg(0),T::Ptr); result(T::Void); break;
    case Op::Call: case Op::CallIndirect: {
        const bool indirect = i.op == Op::CallIndirect;
        if (!indirect) check(m.get(i.symbol).isFunction,"called data");
        const auto& sig = indirect ? i.signature : m.get(i.symbol).signature;
        count(sig.params.size()+indirect);
        if (indirect) expect(arg(0),T::Ptr);
        for (size_t a=0; a<sig.params.size(); ++a) expect(arg(a+indirect),sig.params[a]);
        result(sig.result);
        break;
    }
    case Op::TaskCreate: {
        auto& factory = m.get(f.symbol);
        auto& body = m.get(i.symbol);
        check(factory.role == AsyncRole::Factory && factory.body == i.symbol &&
              body.role == AsyncRole::Body && !body.external, "invalid TaskCreate body");
        check(f.tasks.count(i.result) && f.tasks.at(i.result) == body.signature.result && factory.taskResult == body.signature.result,
              "TaskCreate result mismatch");
        result(T::I32);
        count(body.signature.params.size());
        for (size_t n = 0; n < i.args.size(); ++n) {
            expect(arg(n),body.signature.params[n]);
            bool handle = body.taskParams.count(int(n));
            check(handle == bool(f.tasks.count(i.args[n])) &&
                  (!handle || f.tasks.at(i.args[n]) == body.taskParams.at(int(n))), "TaskCreate argument");
        }
        break;
    }
    case Op::Await:
        count(1); expect(arg(0),T::I32);
        check(m.get(f.symbol).role == AsyncRole::Body && f.tasks.count(i.args[0]), "invalid Await");
        result(f.tasks.at(i.args[0]));
        break;
    case Op::Branch: count(1); expect(arg(0),T::I32); result(T::Void); break;
    case Op::Jump: count(0); result(T::Void); break;
    case Op::TaskComplete:
        check(m.get(f.symbol).role == AsyncRole::Body, "TaskComplete outside body");
        [[fallthrough]];
    case Op::Return: {
        check(i.op == Op::TaskComplete || m.get(f.symbol).role != AsyncRole::Body, "ordinary return in body");
        auto type = m.get(f.symbol).signature.result;
        count(type == T::Void ? 0 : 1);
        if (type != T::Void) expect(arg(0),type);
        result(T::Void);
        break;
    }
    default: throw std::logic_error("invalid operation");
    }
}

void verifyFunction(const Module& m, const Function& f) {
    BlockId block;
    int index = 0;
    SourceSpan span;
    try {
        auto& sig = m.get(f.symbol).signature;
        check(sig.params.size() == f.params.size(),"parameter count");
        for (auto& s : f.slots) {
            check(s.type != T::Void && s.alignment == 4,"invalid slot layout");
            if (!s.frameObject) check(s.size == 4,"invalid slot size");
        }
        struct Definition { BlockId block; int index = 0; };
        std::vector<Definition> defs(f.values.size());
        auto define = [&](ValueId v, BlockId at, int pos) {
            check(f.type(v) != T::Void,"Void value");
            check(!defs[v.index].block,"duplicate definition");
            defs[v.index] = {at,pos};
        };
        for (size_t a=0; a<f.params.size(); ++a) {
            define(f.params[a],f.entry,-2);
            expect(f.type(f.params[a]),sig.params[a]);
        }
        for (auto& b : f.blocks) if (!b.removed) {
            block = b.id;
            check(&f.get(block) == &b,"block identity");
            check(b.entryCopies.empty() && b.exitCopies.empty(),"copies before SSA elimination");
            index = -1;
            for (auto& p : b.phis) define(p.result,block,-1);
            index = 0;
            for (auto& i : b.instructions) {
                span = i.span;
                check(!terminator(i.op),"terminator in body");
                if (i.result) define(i.result,block,index);
                ++index;
            }
            span = b.term.span;
            check(terminator(b.term.op),"missing terminator");
            if (b.term.op == Op::Branch || b.term.op == Op::Jump) f.get(b.term.yes);
            else check(!b.term.yes && !b.term.no, "successor after return");
            if (b.term.op == Op::Branch) f.get(b.term.no);
        }
        ControlFlow cfg(f);
        auto use = [&](ValueId v, BlockId where, int pos) {
            auto t = f.type(v);
            const auto d = defs[v.index];
            check(bool(d.block),"undefined value v"+std::to_string(v.index));
            if (cfg.reachable(where)) {
                if (d.block == where) check(d.index < pos,"use before definition");
                else check(cfg.dominates(d.block,where),"non-dominating definition");
            }
            return t;
        };
        for (auto& b : f.blocks) if (!b.removed) {
            block = b.id;
            index = -1;
            for (auto& p : b.phis) {
                span = p.span;
                if (p.slot) {
                    check(p.slot.owner == f.symbol.index,"foreign Phi slot");
                    expect(f.slots.at(p.slot.index).type,f.type(p.result));
                }
                auto& preds = cfg.pred[block.index];
                check(block != f.entry && !preds.empty() && preds.size() == p.inputs.size(),"Phi predecessor count");
                for (auto from : preds) {
                    check(p.inputs.count(from) == 1,"Phi missing edge");
                    expect(use(p.inputs.at(from),from,int(f.get(from).instructions.size())), f.type(p.result));
                }
            }
            auto visit = [&](const Instruction& i) {
                ++index;
                span = i.span;
                for (auto v : i.args) use(v,block,index);
                checkTypes(m,f,i);
            };
            for (auto& i : b.instructions) visit(i);
            visit(b.term);
        }
        verifyFrameObjects(f);
    } catch (const std::exception& e) {
        std::ostringstream out;
        out << m.get(f.symbol).name << " B" << block.index << " #" << index;
        location(out,span);
        throw std::logic_error(out.str()+": "+e.what());
    }
}
} // namespace

void verify(const Module& m, const std::string& stage) {
    try {
        std::set<std::string> names;
        std::set<SymbolId> defined;
        for (auto& s : m.symbols) {
            check(!s.name.empty() && names.insert(s.name).second,"duplicate symbol");
            for (auto p : s.signature.params) check(p != T::Void,"Void parameter");
        }
        for (auto& d : m.data) {
            check(!m.get(d.symbol).isFunction && defined.insert(d.symbol).second,"invalid data symbol");
            check(d.alignment > 0 && !(d.alignment & (d.alignment-1)),"invalid data alignment");
            for (auto& item : d.items)
                if (auto r = std::get_if<Relocation>(&item)) m.get(r->symbol);
        }
        for (auto& f : m.functions) {
            check(m.get(f.symbol).isFunction && !m.get(f.symbol).external &&
                  defined.insert(f.symbol).second,"invalid function symbol");
            verifyFunction(m,f);
        }
        for (int i=0; i<int(m.symbols.size()); ++i)
            if (!m.symbols[i].external && !defined.count(SymbolId{i}))
                throw std::logic_error("undefined symbol "+m.symbols[i].name);
    } catch (const std::exception& e) { throw std::logic_error(stage+": "+e.what()); }
}

void dump(const Module& m, std::ostream& out) {
    for (auto& d : m.data) {
        out << "data " << m.get(d.symbol).name;
        for (auto& x : d.items) {
            if (auto w=std::get_if<int32_t>(&x)) out << " " << *w;
            else if (auto s=std::get_if<std::string>(&x)) {
                out << " bytes";
                for (unsigned char ch : *s) out << ' ' << int(ch);
                out << " 0";
            } else {
                auto r = std::get<Relocation>(x);
                out << " &" << m.get(r.symbol).name << '+' << r.offset;
            }
        }
        out << '\n';
    }
    for (auto& f : m.functions) {
        auto& s = m.get(f.symbol);
        if (s.role == AsyncRole::Body || s.role == AsyncRole::Factory)
            out << (s.role == AsyncRole::Body ? "async body " : "async factory ") << name(s.taskResult) << ' ';
        out << "function " << s.name << '(';
        for (auto v : f.params) out << " v" << v.index << ':' << name(f.type(v));
        out << ") -> " << name(s.signature.result) << '\n';
        int n = 0;
        for (auto& slot : f.slots) {
            out << "  s" << n++ << ':' << name(slot.type) << ' ' << slot.name
                << (slot.promoted ? " promoted" : "");
            if (slot.frameObject) out << " frameObject=" << slot.size;
            if (slot.ownership == SlotOwnership::Owned) out << " owned";
            if (slot.ownership == SlotOwnership::Borrowed) out << " borrowed";
            if (slot.ownership == SlotOwnership::Manual) out << " manual";
            out << '\n';
        }
        auto copies = [&](const Copies& group) {
            if (group.empty()) return;
            out << "  ParallelCopy";
            for (auto [to,from] : group) out << " v" << to.index << "<-v" << from.index;
            out << '\n';
        };
        auto write = [&](const Instruction& i) {
            out << "  ";
            if (i.result) out << 'v' << i.result.index << ':' << name(i.type) << " = ";
            out << name(i.op);
            if (i.op == Op::Compare) out << '.' << int(i.pred);
            if (i.op == Op::ConstI32 || i.op == Op::ConstF32) out << ' ' << i.bits;
            if (i.symbol) out << ' ' << m.get(i.symbol).name;
            if (i.slot) out << " s" << i.slot.index;
            for (auto a : i.args) out << " v" << a.index;
            if (i.yes) out << " B" << i.yes.index;
            if (i.no) out << " B" << i.no.index;
            if (i.ownership != Ownership::None) out << " ownership=" << name(i.ownership);
            if (i.stackBytes) out << " stackBytes=" << i.stackBytes;
            location(out,i.span);
            out << (i.breakpoint ? " breakpoint\n" : "\n");
        };
        for (auto& b : f.blocks) if (!b.removed) {
            out << 'B' << b.id.index << ":\n";
            for (auto& p : b.phis) {
                out << "  v" << p.result.index << ':' << name(f.type(p.result)) << " = Phi";
                for (auto [edge,v] : p.inputs) out << " [B" << edge.index << ":v" << v.index << ']';
                out << '\n';
            }
            copies(b.entryCopies);
            for (auto& i : b.instructions) write(i);
            copies(b.exitCopies);
            write(b.term);
        }
    }
}
} // namespace dumlet::backend
