#include "stdafx.h"
#include "ASTContext.h"
#include "Sema.h"
#include "ASTPrinter.h"
#include "backend/CompileOptions.h"
#include "backend/lowering/AstLowerer.h"
#include "backend/passes/Passes.h"
#include "backend/dvm/Dvm.h"
#include "backend/native/Native.h"
#include "backend/wasm/Wasm.h"
#include "backend/spirv/Compute.h"
#include <cstring>
#include <filesystem>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#include <strings.h>
#define _getpid getpid
#define _stricmp strcasecmp
#endif
#include "frontend/FrontendSession.h"
#include "frontend/AstDump.h"

namespace fs = std::filesystem;
using namespace dumlet::backend;

static void writeFile(const fs::path& path, const std::string& text) {
    std::ofstream file(path, std::ios::binary);
    file.write(text.data(), text.size());
    file.close();
    if (!file) throw std::runtime_error("cannot write " + path.string());
}

// Stage both files in the destination directory. If the final rename fails,
// restore the previous debug file so that it still matches the previous VM.
static void publish(fs::path target, const std::string& program, bool debug, const std::string& json,
                    const char* sidecar = ".obj.json") {
    if (program.empty() || (debug && json.empty())) throw std::runtime_error("empty compiler output");
    auto obj = target;
    obj.replace_extension(sidecar);
    const auto suffix = ".tmp." + std::to_string(_getpid());
    const fs::path vmTemp = target.string()+suffix, objTemp = obj.string()+suffix;
    const fs::path backup = objTemp.string()+".bak";
    bool saved = false, installed = false;
    try {
        if ((fs::exists(target) && !fs::is_regular_file(target)) ||
            (debug && fs::exists(obj) && !fs::is_regular_file(obj)))
            throw std::runtime_error("cannot write output file " + target.string());
        writeFile(vmTemp,program);
        if (debug) {
            writeFile(objTemp,json);
            if (fs::exists(obj)) {
                fs::rename(obj,backup);
                saved = true;
            }
            fs::rename(objTemp,obj);
            installed = true;
        }
        fs::rename(vmTemp,target);
    } catch (...) {
        std::error_code ec;
        fs::remove(vmTemp,ec);
        fs::remove(objTemp,ec);
        if (installed) fs::remove(obj,ec);
        if (saved) fs::rename(backup,obj);
        throw;
    }
    std::error_code ec;
    if (saved) fs::remove(backup,ec);
}

static void compile(dumlet::Sema& sema, const dumlet::CompileOptions& options, const fs::path& output) {
    if (_stricmp(output.extension().string().c_str(), ".ssa") == 0)
        throw std::invalid_argument("use -o out.vm for DVM output");
    const bool native = options.target == dumlet::TargetKind::NativeC;
    auto module = lower(sema,options.debug,native);
    if (sema.context_->has_error()) throw std::runtime_error("lowering failed");
    verify(module,"lowered");
    PassOptions passes;
    passes.level = options.level;
    passes.roundtrip = options.roundtrip;
    passes.verifyEach = options.verify;
    passes.disabled = options.disabled;
    passes.unrollFactor = options.unrollFactor;
    std::ostringstream allocations, machine, stats, timings, memory;
    auto save = [&](const std::string& stage,const std::string& contents) {
        writeFile(fs::path(options.dump)/(stage+".txt"),contents);
    };
    if (!options.dump.empty()) {
        fs::create_directories(options.dump);
        passes.stats = &stats;
        passes.timings = &timings;
        passes.memoryDump = &memory;
        passes.snapshot = [&](const std::string& stage, const Module& m) {
            std::ostringstream text;
            dump(m,text);
            save(stage,text.str());
        };
    }
    if (options.target == dumlet::TargetKind::Spirv) {
        if (sema.context_->arc_enabled()) throw std::invalid_argument("compute shaders do not support ARC");
        auto shader = emitSpirv(module);
        if (passes.snapshot) save("compute",shader.source);
        publish(output,shader.binary,true,shader.layout,".layout.json");
        return;
    }
    if (module.kernel) throw std::invalid_argument("compute functions require --backend=spirv");
    if (module.asyncRoot) {
        if (passes.snapshot) passes.snapshot("async-before",module);
        auto frames = lowerAsync(module);
        if (passes.snapshot) {
            save("async-frames",frames);
            passes.snapshot("async-after",module);
        }
    }
    if (passes.snapshot) passes.snapshot("lowered",module);
    optimize(module,passes);
    if (options.target != dumlet::TargetKind::Dvm) {
        std::ostringstream layout;
        if (native && passes.snapshot) passes.snapshot("native-input",module);
        auto program = native ? emitC(module,sema.context_->arc_enabled(),options,layout) : emitWasm(module);
        if (passes.snapshot) {
            if (native) save("native-layout",layout.str());
            save("stats",stats.str());
            save("timings",timings.str());
            if (!memory.str().empty()) save("memory-ssa",memory.str());
        }
        publish(output,program,false,{});
        return;
    }
    auto program = emitDvm(module,options.debug,options.linear,options.level,
                           passes.stats ? &allocations : nullptr, passes.stats ? &machine : nullptr,
                           options.disabled);
    if (sema.context_->arc_enabled()) program.insert(0, "!arc_v2\n");
    if (module.asyncRoot) program.insert(0, "!async_v1\n");
    if (passes.stats) {
        save("machine",machine.str());
        save("allocated",allocations.str());
        save("stats",stats.str());
        if (!memory.str().empty()) save("memory-ssa",memory.str());
        save("timings",timings.str());
        save("final",program);
    }
    publish(output,program,options.debug,module.debugJson);
}

int main(int argc, char** argv) try {
    dumlet::CompileOptions options;
    dumlet::ASTContext context;
    bool verbose = false, init_once = false;
    bool parse_only = false, dump_ast = false, dump_tokens = false;
    std::vector<std::string> inputs;
    std::string output, depfile;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--help") {
            std::cout << "dumlet [-I dir] [-r] [-d] [-init_once] [-v] [--backend=dvm|native-c|wasm|spirv] "
                         "[--opt=0|1|2] [--regalloc=stack|linear] [--verify-ir] [--depfile path] "
                         "[--native-allow=name] [--dump-ir=dir] [--disable-pass=name] [--unroll-factor=2|4] -o out.vm file.dum ...\n";
            return 0;
        }
        if (arg == "-o" || arg == "-r" || arg == "-v" || arg == "-init_once" ||
            arg == "--dump-ast" || arg == "--dump-tokens" || arg == "--parse-only") options.unique(arg);
        if (arg == "-o" || arg == "-I" || arg == "--depfile") {
            if (++i == argc || !*argv[i]) {
                std::cerr << "Error: missing argument for " << arg << '\n';
                return 1;
            }
            if (arg == "-o") output = argv[i];
            else if (arg == "--depfile") depfile = argv[i];
            else context.AddImportPath(argv[i]);
        } else if (arg == "-v") verbose = true;
        else if (arg == "-init_once") init_once = true;
        else if (arg == "-d") { options.parse(arg); context.set_debug_enabled(true); }
        else if (arg == "-r") context.set_arc_enabled(true);
        else if (arg == "--parse-only") parse_only = true;
        else if (arg == "--dump-ast") dump_ast = true;
        else if (arg == "--dump-tokens") dump_tokens = true;
        else if (!arg.empty() && arg.front() == '-') {
            options.parse(arg);
        } else inputs.push_back(arg);
    }
    options.validate();
    if (inputs.empty() || (dump_tokens && (inputs.size() != 1 || dump_ast || parse_only))) {
        std::cerr << "Usage: dumlet [-I dir] [-r] [-d] [-init_once] [-v] "
                     "(-o out.vm | --parse-only | --dump-ast) file.dum ...\n"
                     "       dumlet --dump-tokens file.dum\n";
        return 1;
    }

    // Spans in the AST and its clones refer to files owned by this session.
    dumlet::FrontendSession frontend(context, parse_only || dump_ast);
    try {
        if (dump_tokens) return frontend.DumpTokens(inputs.front()) ? 0 : 1;
        if (!frontend.Parse(inputs)) return 1;
        if (dump_ast) dumlet::DumpAst(context, std::cout);
        if (parse_only || dump_ast) return 0;

        if (output.empty()) {
            std::cerr << "Error: no output file specified\n";
            return 1;
        }
        context.PrepareAsync();
        dumlet::GenericsInstantiator generics(&context);
        if (!generics.Instantiate() || context.has_error()) return 1;
        context.CreateGlobalVarInitFunc(init_once);
        dumlet::Sema sema(&context);
        if (sema.Analyze() == dumlet::EResult::eError || context.has_error()) return 1;

        if (verbose) {
            std::cout << "= AST ==================\n";
            dumlet::ASTPrinter printer;
            printer.Print(&context);
        }
        compile(sema,options,output);
        if (!depfile.empty()) {
            std::string paths;
            for (const auto& source : frontend.Sources().Files()) {
                paths += source.name;
                paths += char(0);
            }
            writeFile(depfile, paths);
        }
        if (verbose) std::cout << "End !!!!\n";
        return 0;
    } catch (const dumlet::DumletException& error) {
        error.Report();
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
    }
    return 1;
} catch (const std::exception& e) {
    std::cerr << "Error: " << e.what() << '\n';
    return 1;
}
