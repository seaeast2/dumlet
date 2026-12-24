#include "../../stdafx.h"
#include "Compute.h"
#include "../Tools.h"
#include <set>
#include <sstream>

namespace dumlet::backend {
namespace {
using std::string;
using std::to_string;
using T = ValueType;
string v(ValueId id) { return "v"+to_string(id.index); }
string s(SlotId id) { return "s"+to_string(id.index); }
[[noreturn]] void reject(SourceSpan span, const string& reason) {
    throw DumletSemaException(span,"COMPUTE: "+reason);
}

// The generated shader never dereferences a device address. The high bit names
// binding 1. The other bits encode a byte offset within the storage buffer.
struct Generator {
    const Module& m;
    std::map<SymbolId,const Function*> functions;
    std::set<SymbolId> active, emitted;
    std::ostringstream out;
    int stride = 0;
    std::vector<string> fields;
    explicit Generator(const Module& module) : m(module) {
        for (auto& f : m.functions) functions[f.symbol] = &f;
    }
    string expr(const Function& f, const Instruction& i) {
        auto x = i.args.empty() ? "0u" : v(i.args[0]);
        auto y = i.args.size()<2 ? "0u" : v(i.args[1]);
        auto binary = [&](string op) {
            if (i.type == T::F32)
                return "floatBitsToUint(uintBitsToFloat("+x+")"+op+"uintBitsToFloat("+y+"))";
            return x+op+y;
        };
        switch (i.op) {
        case Op::ConstI32: case Op::ConstF32: return to_string(uint32_t(i.bits))+"u";
        case Op::LoadSlot: return s(i.slot);
        case Op::StoreSlot: return s(i.slot)+"="+x;
        case Op::Load: return "readWord("+x+")";
        case Op::Store: return "writeWord("+x+","+y+")";
        case Op::Add: case Op::PtrAdd: return binary("+");
        case Op::Sub: return binary("-");
        case Op::Mul: return binary("*");
        case Op::Div: case Op::Rem:
            if (i.type == T::F32) return binary("/");
            return "uint(int("+x+")"+(i.op == Op::Div ? "/" : "%")+"int("+y+"))";
        case Op::Neg: return i.type == T::F32 ? "floatBitsToUint(-uintBitsToFloat("+x+"))" : "0u-"+x;
        case Op::And: return binary("&");
        case Op::Or: return binary("|");
        case Op::Xor: return binary("^");
        case Op::Not: return "~"+x;
        case Op::Shl: return binary("<<");
        case Op::Shr: return "uint(int("+x+")>>"+y+")";
        case Op::IntToFloat: return "floatBitsToUint(float(int("+x+")))";
        case Op::FloatToInt: return "uint(int(uintBitsToFloat("+x+")))";
        case Op::Compare: {
            const char* ops[] = {"==","!=","<","<=",">",">="};
            string cast = f.type(i.args[0]) == T::F32 ? "uintBitsToFloat" : "int";
            return "uint("+cast+"("+x+")"+ops[int(i.pred)]+cast+"("+y+"))";
        }
        case Op::Call: {
            string call = "fn"+to_string(i.symbol.index)+"(";
            for (size_t a=0; a<i.args.size(); ++a) call += (a ? "," : "") + v(i.args[a]);
            return call+")";
        }
        default: reject(i.span,string("unsupported operation ")+name(i.op));
        }
    }

    void emit(SymbolId id, SourceSpan site) {
        if (emitted.count(id)) return;
        if (!active.insert(id).second) reject(site,"recursive call");
        auto& sym = m.get(id);
        if (!functions.count(id) || (id != m.kernel && sym.role != AsyncRole::None))
            reject(site,"unsupported call to "+sym.name);
        auto& f = *functions.at(id);
        bool entry = id == m.kernel, frames = entry && m.frameKernel;
        auto live = suspensionFields(f);
        std::map<const Instruction*,int> resume;
        std::map<string,int> offset;
        for (auto& block : f.blocks) if (!block.removed) {
            ValueId next;
            for (auto& i : block.instructions) {
                if (i.op == Op::Call && frames && m.get(i.symbol).role == AsyncRole::NextFrame) {
                    next = i.result;
                    continue;
                }
                if (i.op == Op::Call) emit(i.symbol,i.span);
                if (i.op == Op::Await) {
                    if (!frames || !next || i.args[0] != next) reject(i.span,"only await nextFrame() is supported");
                    auto& point = live.at(&i);
                    int state = int(f.blocks.size()+resume.size());
                    resume[&i] = state;
                    for (auto slot : point.slots) offset.emplace(s(slot),0);
                    for (auto value : point.values) offset.emplace(v(value),0);
                } else if (next) reject(i.span,"nextFrame must be awaited directly");
                next = {};
            }
            if (next) reject(site,"unawaited frame operation");
        }
        if (frames) {
            stride = 3;
            for (auto& [key,index] : offset) { index = stride++; fields.push_back(key); }
        }
        out << "uint fn" << id.index << "(";
        for (size_t p=0; p<f.params.size(); ++p) out << (p ? "," : "") << "uint " << v(f.params[p]);
        out << ") {\n";
        for (size_t i=f.params.size(); i<f.values.size(); ++i) out << "uint v" << i << ";\n";
        for (size_t i=0; i<f.slots.size(); ++i) out << "uint s" << i << ";\n";
        out << "uint step=0u;\n";
        if (frames) {
            out << "uint base=gl_GlobalInvocationID.x*" << stride << "u;\n"
                   "if(state[base+2u]!=0u || (state[base]!=0u && pc.frame<=state[base+1u]))return 0u;\n"
                   "step=state[base];\n";
        }
        out << "for(;;) { switch(step) {\n";
        for (auto& block : f.blocks) if (!block.removed) {
            out << "case " << block.id.index << "u:\n";
            for (auto& i : block.instructions) {
                if (i.op == Op::Call && m.get(i.symbol).role == AsyncRole::NextFrame) continue;
                if (i.op == Op::Await) {
                    auto& point = live.at(&i);
                    std::vector<string> save;
                    for (auto slot : point.slots) save.push_back(s(slot));
                    for (auto value : point.values) save.push_back(v(value));
                    for (auto& key : save) out << "state[base+" << offset[key] << "u]=" << key << ";\n";
                    out << "state[base]=" << resume[&i] << "u;state[base+1u]=pc.frame;return 0u;\n"
                        << "case " << resume[&i] << "u:\n";
                    for (auto& key : save) out << key << "=state[base+" << offset[key] << "u];\n";
                } else {
                    if (i.result) out << v(i.result) << "=";
                    out << expr(f,i) << ";\n";
                }
            }
            auto& term = block.term;
            if (term.op == Op::Jump) out << "step=" << term.yes.index << "u;break;\n";
            else if (term.op == Op::Branch)
                out << "step=" << v(term.args[0]) << "!=0u?" << term.yes.index << "u:" << term.no.index << "u;break;\n";
            else {
                if (frames) out << "state[base+2u]=1u;\n";
                out << "return " << (term.args.empty() ? "0u" : v(term.args[0])) << ";\n";
            }
        }
        out << "default:return 0u;\n} }\n}\n";
        active.erase(id);
        emitted.insert(id);
    }

    Shader generate() {
        if (!m.kernel) throw std::invalid_argument("missing @compute or @computeFrames kernel");
        out << R"glsl(#version 450
layout(local_size_x=64) in;
layout(set=0,binding=0,std430) readonly buffer InputData { uint inputData[]; };
layout(set=0,binding=1,std430) buffer OutputData { uint outputData[]; };
layout(push_constant) uniform Dimensions { uint count; uint frame; uint start; } pc;
uint readWord(uint address) {
    uint index=(address&0x7fffffffu)/4u;
    if(index>=pc.count) return 0u;
    if((address&0x80000000u)==0u) return inputData[pc.start+index];
    if(index!=gl_GlobalInvocationID.x) return 0u;
    return outputData[pc.start+index];
}
void writeWord(uint address,uint value) {
    uint index=(address&0x7fffffffu)/4u;
    if((address&0x80000000u)!=0u && index==gl_GlobalInvocationID.x && index<pc.count)
        outputData[pc.start+index]=value;
}
)glsl";
        if (m.frameKernel) out << "layout(set=0,binding=2,std430) buffer StateData {uint state[];};\n";
        emit(m.kernel,m.get(m.kernel).source);
        out << "void main(){uint i=gl_GlobalInvocationID.x;if(i<pc.count)fn" << m.kernel.index
            << "(0u,0x80000000u,i,pc.count);}\n";
        std::ostringstream layout;
        layout << "{\"entry\":\"main\",\"localSize\":64,\"bindings\":[0,1" << (stride ? ",2" : "")
               << "],\"elementBytes\":4,\"pushBytes\":12,\"stateWords\":" << stride << ",\"fields\":[";
        if (stride) layout << "\"pc\",\"wakeFrame\",\"done\"";
        for (auto& key : fields) layout << ",\"" << key << "\"";
        layout << "]}\n";
        Scratch tmp;
        tmp.save("shader.comp",out.str());
        auto file = (tmp.dir/"shader.spv").string();
        runTool({setting("DUMLET_GLSLANG","glslangValidator"),"--quiet","-V","--target-env","vulkan1.2",
                 "-o",file,(tmp.dir/"shader.comp").string()});
        runTool({setting("DUMLET_SPIRV_VAL","spirv-val"),"--target-env","vulkan1.2",file});
        return {out.str(),tmp.read("shader.spv"),layout.str()};
    }
};
}
Shader emitSpirv(const Module& m) { return Generator(m).generate(); }
}
