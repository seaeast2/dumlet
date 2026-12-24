#pragma once

#include "../ir/IR.h"
#include <iosfwd>
#include <set>
#include <string>

namespace dumlet::backend {
    // Optional in-memory map. Its spans belong to the compiler session.
    struct DvmMap {
        struct Range {
            SymbolId symbol;
            int entry, end, frameBytes;
            bool registerI32;
        };
        struct Site { int pc; SymbolId caller, target; };
        std::vector<Range> functions;
        std::vector<Site> sites;
        std::vector<SourceSpan> positions;
    };
    std::string emitDvm(const Module& module, bool debug, bool linear, int opt,
                        std::ostream* allocationDump, std::ostream* machineDump = nullptr,
                        const std::set<std::string>& disabled = {}, DvmMap* map = nullptr);
}
