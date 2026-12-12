#include "SourceManager.h"
#include <algorithm>
#include <utility>

namespace dumlet
{
    SourceFile::SourceFile(std::size_t fileId, std::string filename, std::string source)
        : id(fileId), name(std::move(filename)), contents(std::move(source))
    {
        // The UTF-8 BOM is not part of column zero. Preserve its bytes for offsets.
        const std::size_t start = contents.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
        lineStarts.push_back(start);
        for (std::size_t i = start; i < contents.size(); ++i) {
            if (contents[i] == '\n')
                lineStarts.push_back(i + 1);
        }
    }

    std::string_view SourceFile::Line(std::size_t number) const
    {
        if (number == 0 || number > lineStarts.size())
            return {};

        const std::size_t first = lineStarts[number - 1];
        std::size_t last = number < lineStarts.size() ? lineStarts[number] - 1 : contents.size();
        if (last > first && contents[last - 1] == '\r')
            --last;
        return std::string_view(contents).substr(first, last - first);
    }

    const SourceFile& SourceManager::Add(std::string filename, std::string contents)
    {
        return files_.emplace_back(files_.size() + 1, std::move(filename), std::move(contents));
    }

    SourceSpan::SourceSpan(const SourceFile& source, std::size_t first, std::size_t last)
        : file(&source),
          begin(std::clamp(first, source.lineStarts.front(), source.contents.size())),
          end(std::clamp(last, begin, source.contents.size()))
    {}

    std::string SourceSpan::Filename() const
    {
        return file ? file->name : std::string();
    }

    std::string SourceSpan::Text() const
    {
        return file ? file->contents.substr(begin, end - begin) : std::string();
    }

    std::size_t SourceSpan::Line() const
    {
        if (!file)
            return 0;
        const auto& starts = file->lineStarts;
        return std::upper_bound(starts.begin(), starts.end(), begin) - starts.begin();
    }

    std::size_t SourceSpan::Column() const
    {
        if (!file)
            return 0;
        const auto start = file->lineStarts[Line() - 1];
        std::size_t column = 0;
        for (std::size_t i = start; i < begin; ++i) {
            if ((file->contents[i] & 0xC0) != 0x80)
                ++column;
        }
        return column;
    }
}
