#pragma once
#include <iosfwd>

namespace dumlet {
class ASTContext;
// Stable JSON for syntax tests, before instantiation rewrites the tree.
void DumpAst(ASTContext& context, std::ostream& output);
}
