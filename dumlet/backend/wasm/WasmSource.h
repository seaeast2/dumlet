#pragma once
// Freestanding wasm32 emitter. Keep the two-import ABI independent of the hosted C runtime.
#include "../ir/IR.h"
#include <sstream>

namespace dumlet::backend {
namespace {
using T = ValueType;
using std::string;
using std::to_string;
string var(ValueId v) { return "v[" + to_string(v.index) + "]"; }

struct Writer {
    const Module& m;
    std::ostringstream out;
    [[noreturn]] void unsupported(SourceSpan span, const string& reason) {
        throw DumletSemaException(span, "portable backend: " + reason);
    }
    void signature(const Function& f) {
        out << "static uintptr_t fn" << f.symbol.index << "(";
        if (f.params.empty()) out << "void";
        for (size_t n = 0; n < f.params.size(); ++n)
            out << (n ? ", " : "") << "uintptr_t a" << n;
        out << ")";
    }
    void copies(const Copies& group) {
        if (group.empty()) return;
        out << "  { uintptr_t copy[] = {";
        for (auto [to,from] : group) out << var(from) << ",";
        out << "};\n";
        int n = 0;
        for (auto [to,from] : group) out << "    " << var(to) << " = copy[" << n++ << "];\n";
        out << "  }\n";
    }
    string expression(const Function& f, const Instruction& i) {
        string x = i.args.empty() ? "0" : var(i.args[0]);
        string y = i.args.size() < 2 ? "0" : var(i.args[1]);
        auto u = [](string a){ return "(uint32_t)" + a; };
        auto s = [](string a){ return "(int32_t)(uint32_t)" + a; };
        auto fp = [](string a){ return "as_float(" + a + ")"; };
        auto binary = [&](const string& op) {
            if (i.type == T::F32) return "as_word(" + fp(x) + op + fp(y) + ")";
            return u(x) + op + u(y);
        };
        switch (i.op) {
        case Op::ConstI32: case Op::ConstF32: return to_string(uint32_t(i.bits)) + "u";
        case Op::Null: return "0";
        case Op::Copy: return x;
        case Op::BitCast:
            if (i.type == T::Ptr || f.type(i.args.front()) == T::Ptr)
                unsupported(i.span,"cannot convert a native pointer to a 32-bit word");
            return x;
        case Op::Add: return binary("+");
        case Op::Sub: return binary("-");
        case Op::Mul: return binary("*");
        case Op::And: return binary("&");
        case Op::Or: return binary("|");
        case Op::Xor: return binary("^");
        case Op::Neg: return i.type == T::F32 ? "as_word(-" + fp(x) + ")" : "0u-" + u(x);
        case Op::Not: return "~" + u(x);
        case Op::Shl: case Op::Shr:
            return "shift_word(" + x + "," + y + "," + (i.op == Op::Shr ? "1)" : "0)");
        case Op::Div: case Op::Rem:
            if (i.type == T::F32) return binary("/");
            return "divide_word(" + x + "," + y + "," + (i.op == Op::Rem ? "1)" : "0)");
        case Op::IntToFloat: return "as_word((float)" + s(x) + ")";
        case Op::FloatToInt: return "to_int(" + fp(x) + ")";
        case Op::Compare: {
            const char* ops[] = {"==","!=","<","<=",">",">="};
            string op = ops[int(i.pred)];
            auto t = f.type(i.args[0]);
            if (t == T::F32) return fp(x) + op + fp(y);
            if (t == T::Ptr) return x + op + y;
            return s(x) + op + s(y);
        }
        case Op::LoadSlot: return "slots[" + to_string(i.slot.index) + "]";
        case Op::StoreSlot: return "slots[" + to_string(i.slot.index) + "] = " + x;
        case Op::SymbolAddr:
            if (m.get(i.symbol).isFunction) unsupported(i.span,"function address");
            return "(uintptr_t)&data" + to_string(i.symbol.index);
        case Op::Load: return "load_word(" + x + ")";
        case Op::Store: return "store_word(" + x + "," + y + ")";
        case Op::Call: {
            const auto& callee = m.get(i.symbol);
            string call = "fn" + to_string(i.symbol.index) + "(";
            if (callee.external) {
                if (callee.name == "da_v1") call = "da_invoke(pool,";
                else if (callee.name == "printf.vsi" && i.args.size() == 2)
                    return "write_int(" + x + "," + s(y) + ")";
                else unsupported(i.span,"unsupported external " + callee.name);
            }
            for (size_t n = 0; n < i.args.size(); ++n)
                call += (n ? "," : "") + var(i.args[n]);
            return call + ")";
        }
        default: unsupported(i.span, string("unsupported operation ") + name(i.op));
        }
    }
    void function(const Function& f) {
        signature(f);
        out << " {\n  uintptr_t v[" << f.values.size()+1 << "] = {0}, slots["
            << f.slots.size()+1 << "] = {0};\n";
        for (size_t n = 0; n < f.params.size(); ++n)
            out << "  " << var(f.params[n]) << " = a" << n << ";\n";
        out << "  goto b" << f.entry.index << ";\n";
        for (auto& block : f.blocks) if (!block.removed) {
            out << "b" << block.id.index << ":\n  if (!budget--) { failed = 2; return 0; }\n";
            copies(block.entryCopies);
            for (auto& i : block.instructions) {
                out << "  ";
                if (i.result) out << var(i.result) << " = ";
                out << expression(f,i) << ";\n";
                if (i.op == Op::Call || i.op == Op::Div || i.op == Op::Rem || i.op == Op::FloatToInt ||
                    i.op == Op::Shl || i.op == Op::Shr)
                    out << "  if (failed || da_error(pool)) return 0;\n";
            }
            copies(block.exitCopies);
            auto& term = block.term;
            if (term.op == Op::Return) out << "  return " << (term.args.empty() ? "0" : var(term.args[0])) << ";\n";
            else {
                if (term.op == Op::Branch)
                    out << "  if (!" << var(term.args[0]) << ") goto b" << term.no.index << ";\n";
                out << "  goto b" << term.yes.index << ";\n";
            }
        }
        out << "}\n\n";
    }
    string generate() {
        SymbolId driver;
        if (!m.asyncRoot) throw std::invalid_argument("portable backend requires async Task main()");
        out << R"c(/* Generated from Dumlet IR. Link with dvm_task.c and a host. */
#include "dumlet_native.h"
#include <string.h>
static da_pool *pool;
static uint32_t budget, generation;
static int failed, running, finished;
static uint32_t as_word(float f) { uint32_t u; memcpy(&u,&f,4); return u; }
static float as_float(uint32_t u) { float f; memcpy(&f,&u,4); return f; }
static uint32_t to_int(float f) {
    if (!(f >= -2147483648.0f && f < 2147483648.0f)) { failed=1; return 0; }
    return (uint32_t)(int32_t)f;
}
static uint32_t divide_word(int32_t a, int32_t b, int mod) {
    if (!b || (a == INT32_MIN && b == -1)) { failed=1; return 0; }
    return mod ? a%b : a/b;
}
static uint32_t shift_word(uint32_t a, uint32_t n, int right) {
    if (n >= 32) { failed=1; return 0; }
    if (!right) return a << n;
    return a >> 31 ? ~(~a >> n) : a >> n;
}
static uint32_t load_word(uintptr_t p) { uint32_t v; memcpy(&v,(void*)p,4); return v; }
static void store_word(uintptr_t p, uint32_t v) { memcpy((void*)p,&v,4); }
static void write_int(uintptr_t fmt, int32_t value) {
    if (strcmp((const char*)fmt,"%d")) { failed=1; return; }
    dumlet_output(value);
}
static void trace(void *user,uint64_t frame,uint64_t ms,const char *event,
                  uint32_t h,uint32_t kind,uint32_t pc) {
    (void)user;
    dumlet_trace(frame,ms,event[0]=='c'?1:event[0]=='r'?2:event[0]=='w'?3:4,h,kind,pc);
}
)c";
        std::ostringstream reset;
        for (auto& data : m.data) {
            auto id = data.symbol.index;
            if (data.items.size() != 1) unsupported(m.get(m.asyncRoot).source,"aggregate data");
            if (auto* text = std::get_if<string>(&data.items[0])) {
                out << "static const unsigned char data" << id << "[]={";
                for (unsigned char c : *text) out << int(c) << ",";
                out << "0};\n";
            } else if (auto* word = std::get_if<int32_t>(&data.items[0])) {
                out << "static uint32_t data" << id << ";\n";
                reset << "    data" << id << "=" << uint32_t(*word) << "u;\n";
            } else unsupported(m.get(m.asyncRoot).source,"relocation");
        }
        for (auto& f : m.functions) {
            if (m.get(f.symbol).role == AsyncRole::Driver) driver = f.symbol;
            signature(f);
            out << ";\n";
        }
        for (auto& f : m.functions) function(f);
        if (!driver) throw std::logic_error("missing tick driver");
        int largest = 1;
        out << "const uint32_t dumlet_layout[][2] = {";
        for (auto& f : m.functions) {
            auto& sym = m.get(f.symbol);
            if (sym.role != AsyncRole::Resume) continue;
            if (largest < sym.frameFields) largest = sym.frameFields;
            out << "{" << f.symbol.index << "," << sym.frameFields << "},";
        }
        out << "{0,0}};\n#define MAX_FIELDS " << largest << "\n";
        out << R"c(
int dumlet_init(void) {
    if (pool || running || generation==UINT32_MAX) return 0;
    failed=finished=0;
#ifdef DUMLET_TASK_LIMIT
    const da_limits limit={DUMLET_TASK_LIMIT,16u<<20,DUMLET_TASK_LIMIT,DUMLET_TASK_LIMIT};
    pool=da_new(++generation,&limit);
#else
    pool=da_new(++generation,NULL);
#endif
    if (!pool) return 0;
#ifdef DUMLET_FIXED_POOL
    if(!da_reserve(pool,MAX_FIELDS)) { da_free(pool); pool=NULL; return 0; }
#endif
    da_set_trace(pool,trace,NULL);
)c" << reset.str() << R"c(    return 1;
}
int dumlet_tick(uint64_t frame,uint64_t ms) {
    if (!pool || running || failed || finished || !da_begin(pool,frame,ms)) return -1;
    running=1;
    budget=1000000;
    fn)c" << driver.index << R"c(();
    running=0;
    finished=failed ? -1 : da_end(pool);
    return finished;
}
uint64_t dumlet_request(uint32_t key) {
    da_token t;
    if (!da_request(pool,key,&t) || t.request>UINT32_MAX) return 0;
    return ((uint64_t)generation<<32) | t.request;
}
int dumlet_post_event(uint64_t token,int success,uint32_t value) {
    da_token t={token>>32,(uint32_t)token};
    return da_post(pool,t,success,value);
}
const char *dumlet_error(void) {
    const char *error=da_error(pool);
    if (error) return error;
    if (failed==2) return "instruction limit";
    return failed ? "invalid scalar operation" : "";
}
da_stats dumlet_stats(void) { return da_inspect(pool); }
void dumlet_destroy(void) {
    if (!running) { da_free(pool); pool=NULL; }
}
)c";
        return out.str();
    }
};
}
static std::string emitWasmSource(const Module& m) { return Writer{m}.generate(); }
}
