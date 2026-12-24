#include "../../stdafx.h"
#include "Native.h"
#include "ArrayAccess.h"
#include "../ir/FrameObjects.h"
#include <algorithm>
#include <sstream>

namespace dumlet::backend {
namespace {
using T = ValueType;
using O = Ownership;
using std::string;
using std::to_string;

// No source identifiers become C identifiers. Quote names byte by byte,
// including paths with non-ASCII bytes or trigraphs.
string quotedBytes(const string& s) {
    string r = "\"";
    for (unsigned char ch : s) {
        if (ch >= 32 && ch < 127 && ch != '"' && ch != '\\' && ch != '?') r += char(ch);
        else {
            r += '\\';
            r += char('0'+(ch>>6));
            r += char('0'+((ch>>3)&7));
            r += char('0'+(ch&7));
        }
    }
    return r+'"';
}

string kind(const Signature& sig) {
    auto code = [](T t) { return t == T::Void ? 'v' : t == T::Ptr ? 'p' : t == T::F32 ? 'f' : 'i'; };
    string result(1,code(sig.result));
    for (auto p : sig.params) result += code(p);
    return result;
}

struct Writer {
    const Module& m;
    bool arc;
    const CompileOptions& options;
    std::ostream& layout;
    std::ostringstream out;
    SymbolId entry;
    bool printing = false, dynamic = false, passFrames = false;
    size_t maxArgs = 0;
    std::map<string,std::pair<int,string>> bindings;
    std::map<SymbolId,int> data;
    std::set<SymbolId> targets;
    std::set<int> addressed;
    std::set<string> requirements;
    SourceSpan origin;

    [[noreturn]] void unsupported(SourceSpan span, const string& why) const {
        throw DumletSemaException(span ? span : origin, "native-c NC_UNSUPPORTED (portable backend): " + why);
    }
    string location(SourceSpan span) const {
        if (!span) span = origin;
        return span ? quotedBytes(span.Filename())+","+to_string(span.Line())+","+to_string(span.Column())
                    : "\"\",0,0";
    }
    string var(ValueId v) const {
        return dynamic ? "v["+to_string(v.index)+"]" : "v"+to_string(v.index);
    }
    string slot(int n) const {
        return dynamic ? "s["+to_string(n)+"]" : "s"+to_string(n);
    }
    string address(SymbolId id, SourceSpan span) const {
        if (m.get(id).isFunction) {
            if (m.get(id).external) unsupported(span,"unresolved function address "+m.get(id).name);
            return to_string(id.index+1)+"u";
        }
        if (!data.count(id)) unsupported(span,"unresolved data "+m.get(id).name);
        return "c->data["+to_string(data.at(id))+"]";
    }
    string args(const Instruction& i, size_t start=0) const {
        string result;
        for (size_t n = start; n < i.args.size(); ++n) {
            if (n != start) result += ',';
            result += var(i.args[n]);
        }
        return result;
    }
    bool enabled(const string& pass) const {
        return options.level == 2 && !options.disabled.count(pass);
    }
    string direct(SymbolId id, const Instruction& i, size_t start=0) const {
        return "dn_f"+to_string(id.index)+"(c"+(passFrames ? ",depth,used" : "")+(i.args.size() > start ? ","+args(i,start) : "")+")";
    }
    string external(const Instruction& i) {
        const auto& callee = m.get(i.symbol);
        const auto& sym = callee.name;
        const auto& sig = callee.signature;
        const auto ir = kind(sig);
        auto actual = m.nativeExternals.find(i.symbol);
        auto reject = [&] { unsupported(i.span,"unsupported external "+sym+" ("+ir+")"); };
        if (sig.params.size() != i.args.size() || sig.result != i.type) reject();
        requirements.insert(sym+" "+ir+" "+name(i.ownership));
        string op = sym;
        if (actual != m.nativeExternals.end()) {
            const auto& x = actual->second;
            op = x.name;
            const auto& types = x.signature;
            if (types.size() != ir.size()) reject();
            if (op == "printf") {
                if (types.compare(0,2,"vs") || types.find_first_not_of("ifs",2) != string::npos) reject();
                printing = true;
                return "dn_print(c,"+quotedBytes(types.substr(1))+",(const uint32_t[]){"+args(i)+"})";
            }
            static const std::map<string,std::pair<string,O>> imported = {
                {"setref",{"vo",O::Manual}}, {"refcnt",{"io",O::Observe}}, {"vtnum",{"io",O::Observe}},
                {"incref",{"vo",O::Manual}}, {"decref",{"vo",O::Manual}}, {"deadmem",{"o",O::Manual}},
                {"reg_deadmem",{"v",O::Manual}}, {"ds_builder",{"i",O::None}}, {"ds_append",{"iis",O::None}},
                {"ds_reserve",{"iii",O::None}}, {"ds_clear",{"vi",O::None}}, {"ds_snapshot",{"si",O::None}},
                {"ds_dispose",{"vi",O::None}}, {"ds_error",{"vs",O::None}}
            };
            if (auto it = imported.find(op); it != imported.end()) {
                if (it->second.first != types ||
                    (it->second.second != i.ownership && !(op == "incref" && i.ownership == O::Retain))) reject();
            } else {
                if (!options.nativeAllow.count(op) || i.ownership != O::None || types.find_first_not_of("vifsb") != string::npos ||
                    types[0] == 'b' || types.size() > 33) reject();
                auto binding = bindings.emplace(op,std::make_pair(int(bindings.size()),types));
                const auto& [index, signature] = binding.first->second;
                if (signature != types) reject();
                maxArgs = std::max(maxArgs, i.args.size());
                return "dn_host(c,"+to_string(index)+","+quotedBytes(types)+","+
                    (i.args.empty() ? "NULL" : "(const uint32_t[]){"+args(i)+"}")+")";
            }
        } else {
            if (sym == "da_v1" && m.asyncRoot && ir == "iiiii") return "dn_task(c,"+args(i)+")";
            if (sym == "$native.size" && ir == "iii") return "dn_array_size(&c->mem,"+args(i)+")";
            if (sym == "$native.index" && ir == "ipiii") return "dn_array_index(&c->mem,"+args(i)+")";
            if (sym.find("$native.shape.") == 0 && i.args.size() >= 3 &&
                ir == "vp"+string(i.args.size()-1,'i'))
                return "dn_array_shape(&c->mem,"+var(i.args[0])+","+to_string(i.args.size()-1)+
                       ",(const uint32_t[]){"+args(i,1)+"})";
            if (sym == "dr_type" && ir == "ipp") return "dn_actual(c,"+var(i.args[0])+")";
            if (!m.runtimeTypes.empty()) {
                if (sym == "dr_is" && ir == "ipi") return "dn_is(c,"+args(i)+")";
                if (sym == "dr_name" && ir == "pi") return "dn_name(c,"+args(i)+")";
            }
            static const std::map<string,std::pair<string,O>> memory = {
                {"vmalloc",{"pii",O::Allocate}}, {"dr_alloc",{"piii",O::Allocate}}, {"vmfree",{"vp",O::Free}},
                {"vtnum",{"ip",O::Observe}}, {"refcnt",{"ip",O::Observe}}, {"incref",{"vp",O::Retain}},
                {"decref",{"vp",O::Release}}, {"arc_pin",{"vp",O::Pin}}, {"arc_unpin",{"vp",O::Unpin}},
                {"arc_delete",{"ip",O::Delete}}, {"arc_array",{"vpi",O::RegisterArray}}
            };
            static const std::map<string,string> text = {
                {"ds_take","pp"},{"ds_mark","i"},{"ds_drain","vi"},{"ds_hold","pp"},{"ds_retain","vp"},
                {"ds_release","vp"},{"ds_store","vpp"},{"ds_concat","ppp"},{"ds_equal","ipp"},{"ds_bytes","ip"},
                {"ds_length","ip"},{"ds_empty","ip"},{"ds_sub","ppii"},{"ds_at","ipi"},{"ds_index","ipp"},
                {"ds_contains","ipp"},{"ds_starts","ipp"},{"ds_ends","ipp"},{"ds_replace","pppp"},
                {"ds_trim","pp"},{"ds_int","pi"},{"ds_bool","pi"},{"ds_float","pf"},{"ds_identity","pp"},
                {"ds_box_keep","vp"},{"ds_box_drop","vp"}
            };
            if (auto it = memory.find(sym); it != memory.end()) {
                if (it->second.first != ir || it->second.second != i.ownership) reject();
            } else if (!text.count(sym) || text.at(sym) != ir || i.ownership != O::None) reject();
        }
        string result = "dn_builtin(&c->mem,"+quotedBytes(op);
        for (unsigned n = 0; n < 4; ++n) result += ","+(i.args.size()>n ? var(i.args[n]) : "0");
        return result+")";
    }
    string expression(const Function& f, const Instruction& i) {
        string x = i.args.empty() ? "0" : var(i.args[0]);
        string y = i.args.size()<2 ? "0" : var(i.args[1]);
        auto fp = [](const string& a){ return "dn_float("+a+")"; };
        auto binary = [&](const string& op) {
            if (i.type == T::F32) return "dn_word("+fp(x)+op+fp(y)+")";
            return x+op+y;
        };
        switch (i.op) {
        case Op::ConstI32: case Op::ConstF32: return to_string(uint32_t(i.bits))+"u";
        case Op::Null: return "0";
        case Op::Copy: case Op::BitCast: return x;
        case Op::Add: return binary("+");
        case Op::Sub: return binary("-");
        case Op::Mul: return binary("*");
        case Op::And: return binary("&");
        case Op::Or: return binary("|");
        case Op::Xor: return binary("^");
        case Op::Neg: return i.type == T::F32 ? "dn_word(-"+fp(x)+")" : "0u-"+x;
        case Op::Not: return "~"+x;
        case Op::Shl: case Op::Shr:
            return "dn_shift(c,"+x+","+y+","+(i.op == Op::Shr ? "1)" : "0)");
        case Op::Div: case Op::Rem:
            if (i.type == T::F32) return binary("/");
            return "dn_div(c,(int32_t)"+x+",(int32_t)"+y+","+(i.op == Op::Rem ? "1)" : "0)");
        case Op::IntToFloat: return "dn_word((float)(int32_t)"+x+")";
        case Op::FloatToInt: return "dn_to_int(c,"+fp(x)+")";
        case Op::Compare: {
            const char* ops[] = {"==","!=","<","<=",">",">="};
            string op = ops[int(i.pred)];
            auto type = f.type(i.args[0]);
            if (type == T::F32) {
                // DVM compares set EQ and GT. Both flags are clear on unordered operands.
                if (i.pred == Predicate::Lt) return "!("+fp(x)+">="+fp(y)+")";
                if (i.pred == Predicate::Le) return "!("+fp(x)+">"+fp(y)+")";
                return fp(x)+op+fp(y);
            }
            if (type == T::Ptr) return x+op+y;
            return "(int32_t)"+x+op+"(int32_t)"+y;
        }
        case Op::LoadSlot:
            return addressed.count(i.slot.index) ? "dn_load(&c->mem,"+slot(i.slot.index)+")" : slot(i.slot.index);
        case Op::StoreSlot:
            return addressed.count(i.slot.index) ? "dn_store(&c->mem,"+slot(i.slot.index)+","+x+")" : slot(i.slot.index)+" = "+x;
        case Op::AddressOfSlot: return slot(i.slot.index);
        case Op::SymbolAddr: return address(i.symbol,i.span);
        case Op::PtrAdd: return "dn_ptr(&c->mem,"+x+",(int32_t)"+y+")";
        case Op::Load: return "dn_load(&c->mem,"+x+")";
        case Op::Store: return "dn_store(&c->mem,"+x+","+y+")";
        case Op::Call: return m.get(i.symbol).external ? external(i) : direct(i.symbol,i);
        default: unsupported(i.span,string("unsupported operation ")+name(i.op));
        }
    }
    void signature(const Function& f) {
        out << "static uint32_t dn_f" << f.symbol.index << "(dn_instance *c";
        if (passFrames) out << ", uint32_t depth, uint32_t used";
        for (size_t n=0; n<f.params.size(); ++n) out << ", uint32_t a" << n;
        out << ")";
    }
    void copies(const Copies& group) {
        // Snapshot all sources before the first write (cycles on SSA edges).
        size_t n = 0;
        for (auto [to,from] : group) out << "    tmp[" << n++ << "] = " << var(from) << ";\n";
        n = 0;
        for (auto [to,from] : group) out << "    " << var(to) << " = tmp[" << n++ << "];\n";
    }
    void guard(SourceSpan span) {
        out << "    if (dn_failed(c)) { dn_site(c," << location(span) << "); goto done; }\n";
    }
    void instruction(const Function& f, const Instruction& i) {
        if (i.op == Op::CallIndirect) {
            out << "    { uint32_t id = dn_load(&c->mem," << var(i.args.at(0)) << ");\n";
            guard(i.span);
            out << "      switch (id) {\n";
            for (auto target : targets) if (m.get(target).signature == i.signature) {
                out << "      case " << target.index+1 << ": ";
                if (i.result) out << var(i.result) << " = ";
                out << direct(target,i,1) << "; break;\n";
            }
            out << "      default: dn_fail(c,DN_CALL,\"invalid indirect call target or signature\");\n"
                   "      }\n    }\n";
            guard(i.span);
            return;
        }
        if ((i.op == Op::Load || i.op == Op::Store) && (i.width != 4 || i.alignment != 4))
            unsupported(i.span,"invalid memory width or alignment");
        auto expr = expression(f,i);
        out << "    ";
        if (i.result) out << var(i.result) << " = ";
        out << expr << ";\n";
        if (i.op == Op::Call || i.op == Op::PtrAdd || i.op == Op::Load || i.op == Op::Store ||
            (i.slot && addressed.count(i.slot.index)) || (i.op == Op::Div && i.type != T::F32) ||
            i.op == Op::Rem || i.op == Op::FloatToInt || i.op == Op::Shl || i.op == Op::Shr)
            guard(i.span);
    }
    void function(const Function& f) {
        verifyFrameObjects(f);
        auto source = m.get(f.symbol).source;
        addressed.clear();
        size_t scratch = 0;
        for (auto& block : f.blocks) if (!block.removed) {
            if (!block.phis.empty()) unsupported(source,"unresolved phi");
            scratch = std::max({scratch, block.entryCopies.size(), block.exitCopies.size()});
            for (auto& i : block.instructions) if (i.op == Op::AddressOfSlot) addressed.insert(i.slot.index);
        }
        size_t words = f.values.size()+f.slots.size()+scratch;
        size_t bytes = 4*(words+1);
        for (int id : addressed) {
            const auto& s = f.slots.at(id);
            if (s.size <= 0 || s.alignment != 4 || s.size % 4) unsupported(s.declaration,"invalid addressable slot");
            bytes += size_t(s.size);
        }
        if (bytes > UINT32_MAX || f.params.size()>128) unsupported(source,"excessive function frame");
        dynamic = words > 128;
        layout << "frame " << m.get(f.symbol).name << " id=" << f.symbol.index << " bytes=" << bytes << " addressed=" << addressed.size()
               << (dynamic ? " dynamic" : " local") << '\n';
        signature(f);
        out << " {\n    uint32_t result = 0;\n";
        if (passFrames)
            out << "    if (!dn_frame(c,depth,used," << bytes << ")) { dn_site(c," << location(source)
                << "); return 0; }\n    ++depth; used += " << bytes << ";\n";
        else
            out << "    if (!dn_enter(c," << bytes << ")) { dn_site(c," << location(source) << "); return 0; }\n";
        if (dynamic) {
            out << "    uint32_t *v = calloc(" << words << ",sizeof *v);\n"
                << "    if (!v) { dn_fail(c,DN_FRAME,\"frame allocation failed\"); dn_site(c," << location(source)
                << "); goto leave; }\n";
            if (!f.slots.empty()) out << "    uint32_t *s = v+" << f.values.size() << ";\n";
            if (scratch) out << "    uint32_t *tmp = v+" << words-scratch << ";\n";
        } else {
            for (size_t n=0; n<f.values.size(); ++n) out << "    uint32_t v" << n << " = 0;\n";
            for (size_t n=0; n<f.slots.size(); ++n) out << "    uint32_t s" << n << " = 0;\n";
            if (scratch) out << "    uint32_t tmp[" << scratch << "];\n";
        }
        for (int id : addressed) {
            out << "    " << slot(id) << " = dn_segment(&c->mem," << f.slots[id].size << ",0);\n";
            guard(f.slots[id].declaration);
        }
        for (size_t n=0; n<f.params.size(); ++n) out << "    " << var(f.params[n]) << " = a" << n << ";\n";
        out << "    goto b" << f.entry.index << ";\n";
        ArrayAccess array(m,f);
        for (const auto& block : f.blocks) if (!block.removed) {
            SourceSpan span = block.term.span;
            for (auto& i : block.instructions) if (i.span) { span = i.span; break; }
            layout << "  B" << block.id.index << " source=" << location(span) << '\n';
            out << "b" << block.id.index << ":\n"
                << "    if (!c->remaining) { dn_fail(c,DN_LIMIT,\"instruction limit\"); dn_site(c,"
                << location(span) << "); goto done; }\n    --c->remaining;\n";
            copies(block.entryCopies);
            const auto& list = block.instructions;
            for (size_t n=0; n<list.size(); ++n) {
                const auto& i = list[n];
                if (enabled("native-index") && array.match(list,n)) {
                    const auto& access = list[n+2];
                    layout << "    checked array word " << location(i.span) << '\n';
                    requirements.insert("$native.index ipiii none");
                    out << "    { unsigned char *element = dn_element(&c->mem," << args(i) << ");\n"
                        << "      if (!element) { dn_site(c," << location(i.span) << "); goto done; }\n";
                    if (access.op == Op::Load) out << "      " << var(access.result) << " = dn_read32(element);\n";
                    else out << "      dn_write32(element," << var(access.args[1]) << ");\n";
                    out << "    }\n";
                    n += 2;
                } else instruction(f,i);
            }
            copies(block.exitCopies);
            auto& t = block.term;
            if (t.op == Op::Return) {
                if (!t.args.empty()) out << "    result = " << var(t.args[0]) << ";\n";
                out << "    goto done;\n";
            } else {
                if (t.op == Op::Branch) out << "    if (!" << var(t.args.at(0)) << ") goto b" << t.no.index << ";\n";
                else if (t.op != Op::Jump) unsupported(t.span,"unresolved terminator");
                out << "    goto b" << t.yes.index << ";\n";
            }
        }
        out << "done:\n";
        for (int id : addressed) out << "    if (" << slot(id) << ") dn_drop_segment(&c->mem," << slot(id) << ");\n";
        if (dynamic) out << "    free(v);\nleave:\n";
        if (!passFrames) out << "    --c->depth;\n    c->bytes -= " << bytes << ";\n";
        out << "    return result;\n}\n\n";
    }
    void reflection() {
        if (m.runtimeTypes.empty()) {
            // A null-only GetType() still has to trap at its source site.
            for (auto& s : m.symbols) if (s.external && s.name == "dr_type") {
                out << "static inline uint32_t dn_actual(dn_instance *c,uint32_t p) {\n"
                       "    return dn_fail(c,DN_TYPE,p ? \"unknown type ID\" : \"GetType on null\");\n}\n";
                break;
            }
            return;
        }
        // Types are already topologically ordered. Compute each ancestry set
        // once, so queries allocate no scratch storage or recursive C frames.
        std::vector<std::set<int>> ancestors(1);
        out << "static const char *const dn_names[] = {NULL,\n";
        int id = 0;
        for (auto& type : m.runtimeTypes) {
            ++id;
            std::set<int> ids{id};
            auto include = [&](int base) {
                if (base <= 0 || base >= id) unsupported(origin,"invalid reflection metadata");
                ids.insert(ancestors[base].begin(),ancestors[base].end());
            };
            if (type.parent) include(type.parent);
            for (int base : type.interfaces) include(base);
            ancestors.push_back(std::move(ids));
            out << "    " << quotedBytes(type.name) << ",\n";
            layout << "type " << id << " " << type.kind << " " << type.name << " parent=" << type.parent << '\n';
        }
        out << R"C(};
static inline int dn_valid(uint32_t id) { return id && id < sizeof dn_names / sizeof *dn_names; }
static inline uint32_t dn_name(dn_instance *c, uint32_t id) {
    if (!dn_valid(id)) return dn_fail(c,DN_TYPE,"unknown type ID");
    return dn_copy_text(&c->mem,dn_names[id],strlen(dn_names[id]));
}
static inline uint32_t dn_actual(dn_instance *c, uint32_t p) {
    if (!p) return dn_fail(c,DN_TYPE,"GetType on null");
    uint32_t id = dn_type(&c->mem,p);
    if (!dn_valid(id)) return dn_fail(c,DN_TYPE,"unknown type ID");
    return id;
}
static inline uint32_t dn_is(dn_instance *c, uint32_t p, uint32_t target) {
    if (!dn_valid(target)) return dn_fail(c,DN_TYPE,"unknown type ID");
    if (!p) return 0;
    switch (dn_actual(c,p)) {
)C";
        for (int i=1; i<=id; ++i) {
            out << "    case " << i << ": return ";
            bool first = true;
            for (int base : ancestors[i]) {
                out << (first ? "" : " || ") << "target==" << base;
                first = false;
            }
            out << ";\n";
        }
        out << "    default: return 0;\n    }\n}\n";
    }
    void setup() {
        out << "static int dn_setup(dn_instance *c) {\n";
        for (auto& [key, info] : bindings) {
            layout << "binding " << key << " " << info.second << '\n';
            out << "    if (!dn_bind(c," << info.first << "," << quotedBytes(key) << ","
                << quotedBytes(info.second) << ")) return 0;\n";
        }
        // Allocate every segment before resolving addresses, including forward references.
        for (auto& d : m.data) {
            auto literal = d.items.size() == 1 ? std::get_if<string>(&d.items[0]) : nullptr;
            bool readonly = literal || std::any_of(d.items.begin(),d.items.end(),
                [](auto& x){return std::holds_alternative<Relocation>(x);});
            size_t size = literal ? literal->size()+1 : 4*d.items.size();
            if (size > INT32_MAX || (d.alignment != 1 && d.alignment != 4)) unsupported(origin,"invalid data layout");
            layout << "data " << m.get(d.symbol).name << " bytes=" << size << " readonly=" << readonly << '\n';
            out << "    " << address(d.symbol,origin) << " = dn_segment(&c->mem," << size << "," << readonly << ");\n";
        }
        for (auto& d : m.data) {
            string base = address(d.symbol,origin);
            for (size_t n=0; n<d.items.size(); ++n) {
                auto& item = d.items[n];
                if (auto* literal = std::get_if<string>(&item)) {
                    if (d.items.size() != 1) unsupported(origin,"mixed string initializer");
                    out << "    { static const unsigned char bytes[] = {";
                    size_t col = 0;
                    for (unsigned char ch : *literal) {
                        if (col++ % 32 == 0) out << "\n        ";
                        out << int(ch) << ",";
                    }
                    out << "0}; dn_init_literal(&c->mem," << base << ",bytes," << literal->size() << "); }\n";
                } else {
                    string value;
                    if (auto* reloc = std::get_if<Relocation>(&item)) {
                        value = address(reloc->symbol,origin);
                        if (reloc->offset) {
                            if (m.get(reloc->symbol).isFunction) unsupported(origin,"function relocation offset");
                            const auto& row = m.data.at(data.at(reloc->symbol));
                            if (reloc->offset < 0 || reloc->offset % 4 ||
                                size_t(reloc->offset/4) >= row.items.size())
                                unsupported(origin,"misaligned or invalid data relocation");
                            value = "dn_ptr(&c->mem,"+value+","+to_string(reloc->offset)+")";
                        }
                    } else value = to_string(uint32_t(std::get<int32_t>(item)))+"u";
                    out << "    dn_init_word(&c->mem," << base << "+" << n*4 << "," << value << ");\n";
                }
            }
        }
        out << "    return !dn_failed(c);\n}\n";
    }
    string generate() {
        entry = m.syncRoot;
        int fields = 1;
        for (auto& f : m.functions) {
            auto& s = m.get(f.symbol);
            // Keep the compact ABI for modules without direct recursion.
            // Recursive modules pass counters along all call edges so callbacks,
            // virtual calls and ordinary callees see one consistent depth.
            if (enabled("native-frame"))
                for (auto& b : f.blocks) if (!b.removed)
                    for (auto& i : b.instructions)
                        if (i.op == Op::Call && i.symbol == f.symbol) passFrames = true;
            if (s.role == AsyncRole::Driver) entry = f.symbol;
            if (s.role == AsyncRole::Resume) fields = std::max(fields,s.frameFields);
        }
        if (!entry || m.get(entry).external || !m.get(entry).signature.params.empty())
            throw std::invalid_argument("native-c NC_ENTRY: invalid entry point");
        origin = m.get(m.asyncRoot ? m.asyncRoot : entry).source;
        layout << "target native-c v2 mode=" << (m.asyncRoot ? "async" : "sync")
               << " entry=" << m.get(entry).name << " arc=" << arc << " frame-args=" << passFrames << '\n';
        for (auto& d : m.data) {
            data.emplace(d.symbol,int(data.size()));
            for (auto& item : d.items)
                if (auto* r = std::get_if<Relocation>(&item); r && m.get(r->symbol).isFunction) targets.insert(r->symbol);
        }
        reflection();
        for (auto& f : m.functions) { signature(f); out << ";\n"; }
        for (auto& f : m.functions) function(f);
        for (auto& requirement : requirements) layout << "external " << requirement << '\n';
        setup();
        out << "static uint32_t dn_entry(dn_instance *c) { return dn_f" << entry.index << (passFrames ? "(c,0,0)" : "(c)") << "; }\n";
        if (m.asyncRoot) {
            out << "const uint32_t dumlet_layout[][2] = {";
            for (auto& f : m.functions) if (m.get(f.symbol).role == AsyncRole::Resume)
                out << "{" << f.symbol.index << "," << m.get(f.symbol).frameFields << "},";
            out << "{0,0}};\n";
        }
        std::ostringstream preamble;
        preamble << "/* Dumlet Native C v2: " << (m.asyncRoot ? "async" : "sync") << " */\n"
                 << "#define DN_ASYNC " << int(bool(m.asyncRoot)) << "\n#define DN_ARC " << arc
                 << "\n#define DN_MAX_FIELDS " << fields << "\n#define DN_DATA_COUNT " << data.size()
                 << "\n#define DN_BINDINGS " << bindings.size() << "\n#define DN_MAX_ARGS " << maxArgs
                 << "\n#define DN_PRINTF " << printing << "\n#include \"native/dn_runtime.h\"\n\n";
        return preamble.str()+out.str();
    }
};
} // namespace

std::string emitC(const Module& m, bool arc, const CompileOptions& options, std::ostream& layout) {
    return Writer{m,arc,options,layout}.generate();
}
} // namespace dumlet::backend
