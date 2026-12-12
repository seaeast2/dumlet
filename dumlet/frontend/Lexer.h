#pragma once

#include "Diagnostic.h"
#include "Token.h"

namespace dumlet
{
    class Lexer
    {
        const SourceFile& source_;
        Diagnostics& diagnostics_;

    public:
        Lexer(const SourceFile& source, Diagnostics& diagnostics)
            : source_(source), diagnostics_(diagnostics) {}

        std::vector<Token> Scan();
    };
}
