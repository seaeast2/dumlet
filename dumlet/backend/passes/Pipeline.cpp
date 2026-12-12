#include "Passes.h"
#include <chrono>
#include <stdexcept>

namespace dumlet::backend {
namespace {
struct Size {
    size_t blocks = 0;
    size_t instructions = 0;
};
Size measure(const Module& m) {
    Size s;
    for (const auto& f : m.functions) for (const auto& b : f.blocks) if (!b.removed) {
        ++s.blocks;
        s.instructions += b.instructions.size() + b.phis.size() + 1;
    }
    return s;
}
size_t removed(size_t before, size_t after) {
    return before > after ? before - after : 0;
}
}

void optimize(Module& m, const PassOptions& opts) {
    if (!opts.level && !opts.roundtrip) return;
    int step = 0;
    auto run = [&](const std::string& pass, auto transform, bool required = false) {
        if (!required && opts.disabled.count(pass)) return 0;
        const std::string stage = std::to_string(++step)+"-"+pass;
        const auto before = opts.stats ? measure(m) : Size{};
        if (opts.verifyEach) verify(m,stage+" input");
        auto start = std::chrono::steady_clock::now();
        int changes = 0;
        try {
            for (auto& f : m.functions) changes += transform(f);
            if (opts.timings) {
                auto elapsed = std::chrono::steady_clock::now()-start;
                *opts.timings << stage << ' ' << std::chrono::duration<double,std::milli>(elapsed).count() << '\n';
            }
            // Edge copies have simultaneous definitions and are checked by
            // the machine verifier, not the single-definition SSA verifier.
            if (opts.verifyEach && pass != "edges") verify(m,stage);
        } catch (const std::exception& error) {
            // Keep the preceding successful snapshot. Diagnostics must not
            // mask the original exception if the broken IR cannot be printed.
            if (opts.snapshot) {
                try { opts.snapshot(stage+"-failed",m); }
                catch (const std::exception&) {}
            }
            throw std::logic_error("pass "+stage+": "+error.what());
        }
        if (opts.stats) {
            auto after = measure(m);
            *opts.stats << stage << " changes=" << changes
                        << " removedInstructions=" << removed(before.instructions,after.instructions)
                        << " removedBlocks=" << removed(before.blocks,after.blocks) << '\n';
        }
        if (opts.snapshot) opts.snapshot(stage,m);
        return changes;
    };
    run("ssa",promote,true);
    if (opts.snapshot) opts.snapshot("ssa",m);
    auto cleanup = [&]() {
        for (int i=0;i<3;++i) {
            int changes = run("simplify",simplify);
            changes += run("dead",eliminateDead);
            if (!changes) break;
        }
    };
    if (opts.level) {
        run("propagate",propagate);
        run("sccp",sccp);
        run("simplify",simplify);
        run("local-cse",[](Function& f){return numberExpressions(f,false);});
        cleanup();
        if (opts.level >= 2) {
            run("global-cse",[](Function& f){return numberExpressions(f,true);});
            run("memory",simplifyMemory);
            run("licm",moveInvariants);
            run("propagate",propagate);
            run("sccp",sccp);
            cleanup();
        }
        if (opts.snapshot) opts.snapshot("optimized",m);
    }
    verify(m,"before SSA elimination");
    run("edges",eliminatePhi,true);
}
} // namespace dumlet::backend
