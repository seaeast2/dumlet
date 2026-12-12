#pragma once

#include "SourceManager.h"

namespace dumlet
{
    void PrintDiagnostic(SourceSpan span, const std::string& message);

    class Diagnostics
    {
        std::size_t count_ = 0;

    public:
        void Error(SourceSpan span, const std::string& message);
        std::size_t Count() const { return count_; }
    };
}
