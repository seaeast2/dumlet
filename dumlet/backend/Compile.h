#pragma once

#include "CompileOptions.h"
#include "dvm/Dvm.h"
#include <functional>

namespace dumlet {
class Sema;
class ASTContext;

struct Product {
    std::string bytes;
    std::string metadata;
    const char *suffix = ".obj.json";
};

// Caller keeps FrontendSession alive until all borrowed locations are consumed.
bool prepareProgram(ASTContext&, Sema&, bool initOnce);
Product compileProgram(Sema&, const CompileOptions&,
                       const std::function<void(const backend::Module&)>& capture = {},
                       backend::DvmMap* mapping = nullptr);
}
