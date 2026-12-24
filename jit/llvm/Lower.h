#pragma once
#include "Analysis.h"

namespace llvm { class Module; }

namespace dumlet::jit {
void lower(llvm::Module&, const Function&, const Analysis&, const Options&, Code&);
}
