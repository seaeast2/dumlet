#pragma once
#include "../ir/IR.h"
#include "../CompileOptions.h"
namespace dumlet::backend {
std::string emitC(const Module&, bool arc, const CompileOptions&, std::ostream& layout);
}
