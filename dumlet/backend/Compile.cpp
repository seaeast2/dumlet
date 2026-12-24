#include "stdafx.h"
#include "ASTContext.h"
#include "Sema.h"
#include "Compile.h"
#include "CompileOptions.h"
#include "lowering/AstLowerer.h"
#include "passes/Passes.h"
#include "dvm/Dvm.h"
#include "native/Native.h"
#include "wasm/Wasm.h"
#include "spirv/Compute.h"
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
namespace dumlet {
using namespace backend;

bool prepareProgram(ASTContext& context, Sema& sema, bool initOnce) {
    context.PrepareAsync();
    GenericsInstantiator generics(&context);
    if (!generics.Instantiate() || context.has_error()) return false;
    context.CreateGlobalVarInitFunc(initOnce);
    return sema.Analyze() != EResult::eError && !context.has_error();
}

Product compileProgram(Sema& sema, const CompileOptions& options,
                       const std::function<void(const Module&)>& capture,
                       DvmMap* mapping) {
    const bool native = options.target == dumlet::TargetKind::NativeC;
    auto module = lower(sema,options.debug,native);
    if (sema.context_->has_error()) throw std::runtime_error("lowering failed");
    verify(module,"lowered");
    PassOptions passes;
    passes.verifiedSSA = capture;
    passes.level = options.level;
    passes.roundtrip = options.roundtrip;
    passes.verifyEach = options.verify;
    passes.disabled = options.disabled;
    passes.unrollFactor = options.unrollFactor;
    std::ostringstream allocations, machine, stats, timings, memory;
    auto save = [&](const std::string& stage,const std::string& contents) {
        auto path = fs::path(options.dump)/(stage+".txt");
        std::ofstream file(path, std::ios::binary);
        file.write(contents.data(), contents.size());
        file.close();
        if (!file) throw std::runtime_error("cannot write " + path.string());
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
        return {std::move(shader.binary), std::move(shader.layout), ".layout.json"};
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
        return {std::move(program), {}};
    }
    auto program = emitDvm(module,options.debug,options.linear,options.level,
                           passes.stats ? &allocations : nullptr, passes.stats ? &machine : nullptr,
                           options.disabled, mapping);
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
    return {std::move(program), std::move(module.debugJson)};
}
} // namespace dumlet
