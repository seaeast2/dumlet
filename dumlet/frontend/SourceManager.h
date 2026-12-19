#pragma once

#include <cstddef>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace dumlet
{
    // The session owns all source files, including those loaded by import.
    struct SourceFile
    {
        std::size_t id;
        std::string name;
        std::string contents;
        std::vector<std::size_t> lineStarts;

        SourceFile(std::size_t id, std::string name, std::string contents);
        std::string_view Line(std::size_t number) const;
    };

    class SourceManager
    {
        // Appending another import must not invalidate a span in a previous file.
        std::deque<SourceFile> files_;

    public:
        const std::deque<SourceFile>& Files() const { return files_; }
        const SourceFile& Add(std::string filename, std::string contents);
    };

    // Byte offsets form a half-open interval in the original UTF-8 source.
    // An empty span at EOF still has a file, unlike a synthetic AST node.
    struct SourceSpan
    {
        const SourceFile* file = nullptr;
        std::size_t begin = 0;
        std::size_t end = 0;

        SourceSpan() = default;
        SourceSpan(std::nullptr_t) {}
        SourceSpan(const SourceFile& file, std::size_t begin, std::size_t end);

        explicit operator bool() const { return file != nullptr; }
        std::string Filename() const;
        std::string Text() const;
        std::size_t Line() const;
        std::size_t Column() const;
    };
}
