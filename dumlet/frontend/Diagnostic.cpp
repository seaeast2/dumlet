#include "Diagnostic.h"
#include <iostream>

namespace dumlet
{
    void PrintDiagnostic(SourceSpan span, const std::string& message)
    {
        if (!span) {
            std::cerr << message << '\n';
            return;
        }

        const auto number = span.Line();
        const auto line = span.file->Line(number);
        const auto start = span.file->lineStarts[number - 1];
        std::cerr << span.file->name << " : " << number << ':'
                  << span.Column() << ' ' << message << '\n'
                  << line << '\n';

        // Keep tabs aligned and underline only the first line of a multiline token.
        std::string underline;
        bool marked = false;
        for (std::size_t i = 0; i < line.size() && start + i < span.end; ++i) {
            if ((line[i] & 0xC0) == 0x80)
                continue;
            if (start + i < span.begin) {
                underline += line[i] == '\t' ? '\t' : ' ';
            } else {
                underline += '^';
                marked = true;
            }
        }
        if (!marked)
            underline += '^';
        std::cerr << underline << '\n';
    }

    void Diagnostics::Error(SourceSpan span, const std::string& message)
    {
        ++count_;
        PrintDiagnostic(span, message);
    }
}
