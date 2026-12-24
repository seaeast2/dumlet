#pragma once

#include "../ir/IR.h"
#include <iosfwd>
#include <set>
#include <string>

namespace dumlet::backend {
    std::string emitDvm(const Module& module, bool debug, bool linear, int opt,
                        std::ostream* allocationDump, std::ostream* machineDump = nullptr,
                        const std::set<std::string>& disabled = {});
}
