#pragma once

#include "../ir/IR.h"

namespace dumlet {
class Sema;

namespace backend {
// The frontend session owns the source files referred to by the module's spans.
Module lower(Sema& sema, bool debug, bool native = false);
}
}
