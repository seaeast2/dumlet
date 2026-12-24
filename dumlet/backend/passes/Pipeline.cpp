#include "Passes.h"
#include "MemorySSA.h"
#include <chrono>
#include <stdexcept>
#include <type_traits>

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
    const bool extended = opts.level >= 2 && !opts.disabled.count("ssa-opt");
    const bool memory = extended && !opts.disabled.count("memory-ssa");
    std::set<SymbolId> modifiedCallers;
    // Only the immediate post-inline cleanup is restricted to changed bodies.
    // Verification and snapshots still cover the entire module.
    auto scalar = [&](auto transform) {
        return [&,transform](Function& f) {
            if (!modifiedCallers.empty() && !modifiedCallers.count(f.symbol)) return 0;
            return transform(f);
        };
    };
    auto run = [&](const std::string& pass, auto transform, bool required = false) {
        if (!required && opts.disabled.count(pass)) return 0;
        const std::string stage = std::to_string(++step)+"-"+pass;
        const auto before = opts.stats ? measure(m) : Size{};
        if (opts.verifyEach) verify(m,stage+" input");
        auto start = std::chrono::steady_clock::now();
        int changes = 0;
        PassStats report;
        try {
            if (!memory && (pass == "load-cse" || pass == "arc-opt" || pass == "stack-objects"))
                report.reject("analysis-disabled");
            else if constexpr (std::is_invocable_v<decltype(transform),Module&,PassStats&>)
                changes = transform(m,report);
            else if constexpr (std::is_invocable_v<decltype(transform),Function&,PassStats&>) {
                for (auto& f : m.functions) changes += transform(f,report);
            } else {
                for (auto& f : m.functions) changes += transform(f);
                report.candidates = report.applied = changes;
            }
            if (opts.timings) {
                auto elapsed = std::chrono::steady_clock::now()-start;
                *opts.timings << stage << ' ' << std::chrono::duration<double,std::milli>(elapsed).count() << '\n';
            }
            // Edge copies have simultaneous definitions and are checked by
            // the machine verifier, not the single-definition SSA verifier.
            if (opts.verifyEach && pass != "edges") {
                verify(m,stage);
                if (memory && changes)
                    for (auto& f : m.functions) MemorySSA(f).verify(f);
            }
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
                        << " candidates=" << report.candidates << " applied=" << report.applied;
            for (auto& [reason,n] : report.rejected) *opts.stats << " rejected." << reason << '=' << n;
            *opts.stats << " instructionDelta=" << int(after.instructions)-int(before.instructions)
                        << " blockDelta=" << int(after.blocks)-int(before.blocks)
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
            int changes = run("simplify",scalar(simplify));
            changes += run("dead",scalar(eliminateDead));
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
            if (extended) {
                run("ptr-ssa",promotePointers);
                if (run("inline",[&](Module& module, PassStats& stats) {
                    return inlineCalls(module,stats,&modifiedCallers);
                })) {
                    run("propagate",scalar(propagate));
                    run("sccp",scalar(sccp));
                    cleanup();
                    modifiedCallers.clear();
                }
            }
            run("global-cse",[](Function& f){return numberExpressions(f,true);});
            run("memory",simplifyMemory);
            if (extended) {
                // Analyses are scoped to their consumer. Never reuse a value,
                // CFG or alias result across a mutating pass.
                if (opts.memoryDump || opts.verifyEach || opts.disabled.count("load-cse"))
                    run("memory-ssa",[&](Function& f, PassStats& stats) {
                        MemorySSA analysis(f);
                        if (opts.verifyEach) analysis.verify(f);
                        if (opts.memoryDump) {
                            *opts.memoryDump << "function " << m.get(f.symbol).name << '\n';
                            analysis.dump(*opts.memoryDump);
                        }
                        ++stats.candidates;
                        ++stats.applied;
                        return 0;
                    });
                run("load-cse",optimizeMemory);
                run("arc-opt",optimizeArc);
                run("stack-objects",stackObjects);
            }
            run("licm",moveInvariants);
            if (extended) run("unroll",[&](Function& f, PassStats& stats) {
                return unrollLoops(f,stats,opts.unrollFactor);
            });
            run("propagate",propagate);
            run("sccp",sccp);
            cleanup();
        }
        if (opts.snapshot) opts.snapshot("optimized",m);
    }
    verify(m,"before SSA elimination");
    if (opts.verifiedSSA) opts.verifiedSSA(m);
    run("edges",eliminatePhi,true);
}
} // namespace dumlet::backend
