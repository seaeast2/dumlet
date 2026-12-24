#include "stdafx.h"
#include "Source.h"
#include "ASTContext.h"
#include "Sema.h"
#include "frontend/FrontendSession.h"
#include <charconv>
#include <filesystem>

#include "frontend/AstLifetime.h"

namespace dumlet::jit {
using namespace backend;
namespace {
uint64_t number(const std::string& text) {
    uint64_t n = 0;
    auto end = text.data() + text.size();
    auto r = std::from_chars(text.data(), end, n);
    if (r.ec != std::errc() || r.ptr != end) throw std::invalid_argument("invalid unsigned number: " + text);
    return n;
}
}

void Settings::parse(int argc, const char *const *argv) {
    compiler.level = 2;
    compiler.linear = true;
    for (int i=0;i<argc;i++) {
        if (!argv[i] || !*argv[i]) throw std::invalid_argument("empty argument");
        std::string arg(argv[i]);
        auto pos = arg.find('=');
        auto key = arg.substr(0,pos);
        const auto value = pos == std::string::npos ? "" : arg.substr(pos+1);
        if (arg[0]!='-') {
            if (std::filesystem::path(arg).extension() != ".dum")
                throw std::invalid_argument("expected .dum input");
            inputs.push_back(arg);
        } else if (arg=="-I") {
            if (++i>=argc || !argv[i] || !*argv[i]) throw std::invalid_argument("-I requires a directory");
            includes.emplace_back(argv[i]);
        } else if (arg=="-r") { compiler.unique(arg); arc=true; }
        else if (arg=="-init_once") { compiler.unique(arg); initOnce=true; }
        else if (key=="--jit" || key.find("--jit-")==0) {
            compiler.unique(key);
            if (key=="--jit" && (value=="auto" || value=="off" || value=="profile" ||
                                 value=="background" || value=="eager")) mode=value;
            else if (key=="--jit-calls") calls=number(value);
            else if (key=="--jit-backedges") backedges=number(value);
            else if (key=="--jit-budget") budget=number(value);
            else if (key=="--jit-depth") depth=number(value);
            else if (key=="--jit-max-functions") maxFunctions=number(value);
            else if (key=="--jit-code-bytes") codeLimit=number(value);
            else if (key=="--jit-ir-bytes") irLimit=number(value);
            else if (key=="--jit-llvm-opt" && (value=="0" || value=="2")) llvm.optimize=value=="2";
            else if (key=="--jit-fault" && (value=="init" || value=="verify" || value=="link" ||
                        value=="lookup" || value=="bind" || value=="alloc")) llvm.fault=value;
            else throw std::invalid_argument("invalid JIT option " + arg);
        } else compiler.parse(arg);
    }
    if (inputs.empty()) throw std::invalid_argument("missing .dum input");
    if (!depth || depth>512) throw std::invalid_argument("depth must be in [1,512]");
    if (compiler.target!=TargetKind::Dvm) throw std::invalid_argument("JIT runner requires DVM target");
    if (compiler.debug || compiler.roundtrip) {
        if (!compiler.seen.count("--opt")) compiler.level=0;
        if (!compiler.seen.count("--regalloc")) compiler.linear=false;
    }
    compiler.validate();
    llvm.limited=budget!=0;
    llvm.dump=compiler.dump;
}

void Source::capture(const Module& m, uint64_t limit) {
    auto start = now();
    // Charge all IR storage before retaining the snapshot. Include node and
    // container overhead conservatively, and avoid copying unrelated data.
    uint64_t size = sizeof(Module);
    for (auto& s : m.symbols)
        size += sizeof(Symbol) + s.name.size() + s.signature.params.size()*sizeof(ValueType)
              + (s.taskParams.size()+s.managedParams.size())*96;
    for (auto& f : m.functions) {
        size += sizeof(Function) + f.values.size()*sizeof(ValueType) + f.params.size()*sizeof(ValueId)
              + (f.tasks.size()+f.taskSlots.size()+f.managedValues.size()+f.manualObjects.size())*96;
        for (auto& s : f.slots) size+=sizeof(Slot)+s.name.size();
        for (auto& b : f.blocks) {
            size += sizeof(BasicBlock) + b.term.args.size()*sizeof(ValueId);
            for (auto& p : b.phis) size+=sizeof(Phi)+p.inputs.size()*96;
            for (auto& i : b.instructions)
                size += sizeof(Instruction)+i.args.size()*sizeof(ValueId)+i.signature.params.size()*sizeof(ValueType);
        }
    }
    if (size>limit) disabled="JIT_LIMIT: retained IR";
    else {
        irBytes=size;
        ssa.symbols=m.symbols;
        ssa.functions=m.functions;
    }
    captureNs=now()-start;
}

void Source::rebase() {
    std::map<const SourceFile*,const SourceFile*> owned;
    auto keep=[&](SourceSpan& s) {
        if (!s.file) return;
        auto& replacement=owned[s.file];
        if (!replacement) {
            // Column() counts UTF-8 code points from the start of the line.
            // Keeping offsets without the source bytes would invalidate spans.
            replacement=&files.emplace_back(*s.file);
        }
        s.file=replacement;
    };
    for (auto& s : ssa.symbols) keep(s.source);
    for (auto& f : ssa.functions) {
        for (auto& s : f.slots) keep(s.declaration);
        for (auto& b : f.blocks) {
            for (auto& p : b.phis) keep(p.span);
            for (auto& i : b.instructions) keep(i.span);
            keep(b.term.span);
        }
    }
    for (auto& s : map.positions) keep(s);
}

void Source::compile(const Settings& settings) {
    auto& o=settings.compiler;
    AstLifetime lifetime;
    ASTContext context;
    for (auto& path : settings.includes) context.AddImportPath(path);
    context.set_arc_enabled(settings.arc);
    context.set_debug_enabled(o.debug);
    FrontendSession session(context,false);
    if (settings.mode=="off") disabled="off";
    else if (o.debug) disabled="debug";
    else if (settings.arc) disabled="ARC";
    else if (o.level!=2 || !o.linear) disabled="requires O2 and linear registers";
    try {
        if (!session.Parse(settings.inputs)) throw std::runtime_error("parse failed");
        Sema sema(&context);
        if (!prepareProgram(context,sema,settings.initOnce)) throw std::runtime_error("semantic analysis failed");
        if (context.asyncRoot) disabled="async";
        std::function<void(const Module&)> save;
        if (disabled.empty()) save=[this,&settings](const Module& m){ capture(m,settings.irLimit); };
        auto product=compileProgram(sema,o,save,o.debug ? nullptr : &map);
        bytes=std::move(product.bytes);
        auto before=now();
        rebase();
        if (irBytes) {
            for (const auto& f : files)
                irBytes+=sizeof(SourceFile)+f.name.size()+f.contents.size()+f.lineStarts.size()*sizeof(size_t);
            if (irBytes>settings.irLimit) {
                disabled="JIT_LIMIT: retained source and IR";
                ssa={};
                irBytes=0;
            }
            captureNs+=now()-before;
        }
    } catch (const DumletException& error) {
        error.Report();
        throw std::runtime_error("Dumlet frontend failed");
    }
}
}
