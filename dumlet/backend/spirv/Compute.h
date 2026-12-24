#pragma once
#include "../ir/IR.h"
namespace dumlet::backend {
struct Shader { std::string source, binary, layout; };
Shader emitSpirv(const Module&);
}
