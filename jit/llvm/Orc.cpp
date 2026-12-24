#include "Lower.h"
#include <llvm/ExecutionEngine/JITLink/JITLinkMemoryManager.h>
#include <llvm/ExecutionEngine/Orc/LLJIT.h>
#include <llvm/ExecutionEngine/Orc/ObjectLinkingLayer.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
#include <llvm/Support/Process.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/raw_ostream.h>

namespace dumlet::jit {
namespace {
using namespace llvm::orc;

// Each LLJIT belongs to one serial compiler. Count the page-rounded code
// and data JITLink actually reserves, including padding and linker stubs.
class Pages final : public llvm::jitlink::InProcessMemoryManager {
    unsigned page;
    size_t& bytes;
public:
    Pages(unsigned page, size_t& bytes) : InProcessMemoryManager(page), page(page), bytes(bytes) {}

    void allocate(const llvm::jitlink::JITLinkDylib* jd, llvm::jitlink::LinkGraph& graph,
                  OnAllocatedFunction done) override {
        llvm::jitlink::BasicLayout layout(graph);
        for (auto& segment : layout.segments()) {
            const auto permissions = toSysMemoryProtectionFlags(segment.first.getMemProt());
            if ((permissions & llvm::sys::Memory::MF_EXEC) && (permissions & llvm::sys::Memory::MF_WRITE))
                return done(llvm::createStringError("writable executable JIT segment"));
        }
        auto sizes = layout.getContiguousPageBasedLayoutSizes(page);
        if (!sizes) return done(sizes.takeError());
        bytes += sizes->StandardSegs;
        InProcessMemoryManager::allocate(jd, graph, std::move(done));
    }
};

bool verifyAndDump(llvm::Module& m, const Options& opts, const char* stage, std::string& error) {
    if (!opts.dump.empty()) {
        std::error_code ec;
        llvm::raw_fd_ostream out(opts.dump + "/" + m.getModuleIdentifier() + "." + stage + ".ll", ec);
        if (ec) { error = "dump: " + ec.message(); return false; }
        m.print(out, nullptr);
        out.close();
        if (out.has_error()) {
            error = "dump: " + out.error().message();
            out.clear_error();
            return false;
        }
    }
    std::string diagnostic;
    llvm::raw_string_ostream stream(diagnostic);
    if (llvm::verifyModule(m, &stream)) {
        error = std::string("verify ") + stage + ": " + diagnostic;
        return false;
    }
    return true;
}

void optimizeModule(llvm::Module& m) {
    llvm::LoopAnalysisManager loops;
    llvm::FunctionAnalysisManager functions;
    llvm::CGSCCAnalysisManager scc;
    llvm::ModuleAnalysisManager modules;
    llvm::PassBuilder passes;
    passes.registerModuleAnalyses(modules);
    passes.registerCGSCCAnalyses(scc);
    passes.registerFunctionAnalyses(functions);
    passes.registerLoopAnalyses(loops);
    passes.crossRegisterProxies(loops, functions, scc, modules);
    auto optimize = passes.buildPerModuleDefaultPipeline(llvm::OptimizationLevel::O2);
    optimize.run(m, modules);
}

class Orc final : public Engine {
    size_t bytes = 0;
    std::string diagnostic;
    std::unique_ptr<LLJIT> engine;
    std::map<std::string, ResourceTrackerSP> live;
public:
    bool init(std::string& error) {
        if (llvm::InitializeNativeTarget() || llvm::InitializeNativeTargetAsmPrinter()) {
            error = "init: LLVM native target unavailable";
            return false;
        }
        // Only generated symbols can be resolved. The optional memory helpers
        // are supplied as typed callbacks on JitCall by the embedding host.
        auto result = LLJITBuilder()
            .setNumCompileThreads(0)
            .setLinkProcessSymbolsByDefault(false)
            .setPlatformSetUp(setUpInactivePlatform)
            .setObjectLinkingLayerCreator([this](ExecutionSession& session)
                    -> llvm::Expected<std::unique_ptr<ObjectLayer>> {
                auto page = llvm::sys::Process::getPageSize();
                if (!page) return page.takeError();
                return std::make_unique<ObjectLinkingLayer>(session, std::make_unique<Pages>(*page, bytes));
            }).create();
        if (!result) {
            error = "init: " + llvm::toString(result.takeError());
            return false;
        }
        engine = std::move(*result);
        engine->getExecutionSession().setErrorReporter([this](llvm::Error e) {
            diagnostic += " " + llvm::toString(std::move(e));
        });
        return true;
    }

    bool compile(const Module& input, const Function& f, const Options& opts,
                 Code& output, std::string& error) override {
        if (output.entry) { error = "remove previously published code first"; return false; }
        Analysis analysis;
        error = analysis.check(input, f);
        if (!error.empty()) return false;
        Code code;
        code.symbol = "dumlet_jit_" + std::to_string(f.symbol.index);
        if (live.count(code.symbol)) { error = "function already compiled"; return false; }
        auto context = std::make_unique<llvm::LLVMContext>();
        auto m = std::make_unique<llvm::Module>(code.symbol, *context);
        m->setDataLayout(engine->getDataLayout());
        m->setTargetTriple(engine->getTargetTriple());
        lower(*m, f, analysis, opts, code);
        if (opts.fault == "verify")
            llvm::BasicBlock::Create(*context, "missing_terminator", m->getFunction(code.symbol));
        if (!verifyAndDump(*m, opts, "before", error)) return false;
        if (opts.optimize) optimizeModule(*m);
        if (opts.fault == "link") {
            // The process exports this name but JITLink must not resolve it.
            llvm::IRBuilder<> b(&m->getFunction(code.symbol)->getEntryBlock().front());
            b.CreateCall(m->getOrInsertFunction("getpid", llvm::FunctionType::get(b.getInt32Ty(), false)));
        }
        if (!verifyAndDump(*m, opts, "after", error)) return false;

        bytes = 0;
        diagnostic.clear();
        auto tracker = engine->getMainJITDylib().createResourceTracker();
        auto reject = [&](const char* stage, llvm::Error e) {
            error = std::string(stage) + ": " + llvm::toString(std::move(e)) + diagnostic;
            if (auto cleanup = tracker->remove()) error += " " + llvm::toString(std::move(cleanup));
            return false;
        };
        ThreadSafeModule tsm(std::move(m), std::move(context));
        if (auto e = engine->addIRModule(tracker, std::move(tsm))) return reject("register", std::move(e));
        auto addr = engine->lookup(code.symbol);
        if (!addr) return reject("link", addr.takeError());
        if (opts.fault == "lookup") {
            auto missing = engine->lookup(code.symbol + "_missing");
            if (!missing) return reject("lookup", missing.takeError());
        }
        if (!bytes || !*addr || opts.fault == "link")
            return reject("link", llvm::createStringError("unexpected symbol resolution"));
        live.emplace(code.symbol, std::move(tracker));
        code.bytes = bytes;
        code.entry = addr->toPtr<JitEntry>();
        output = std::move(code);
        return true;
    }

    bool remove(Code& code, std::string& error) override {
        error.clear();
        if (!code.entry) return true;
        auto it = live.find(code.symbol);
        if (it == live.end()) { error = "unknown JIT module"; return false; }
        code = {};
        auto tracker = std::move(it->second);
        live.erase(it);
        if (auto e = tracker->remove()) {
            error = "remove: " + llvm::toString(std::move(e));
            return false;
        }
        return true;
    }
};
} // namespace

std::unique_ptr<Engine> Engine::create(std::string& error) {
    error.clear();
    auto result = std::make_unique<Orc>();
    if (!result->init(error)) return {};
    return result;
}
} // namespace dumlet::jit
