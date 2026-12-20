#include "SourceListing.h"

#include <algorithm>
#include <deque>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <utility>

namespace fs = std::filesystem;

SourceListing::SourceListing(const std::vector<std::string>& directories, const std::string& vm)
    : fallback_{fs::path(vm).parent_path(), "."}
{
    for (const auto& dir : directories)
        directories_.emplace_back(dir);
}

void SourceListing::Reset()
{
    pageFile_.clear();
    nextLine_ = 0;
}

fs::path SourceListing::Resolve(const std::string& file) const
{
    if (file == "." || file == ".." || file.find_first_of("/\\:") != std::string::npos) {
        std::cerr << "Expected a source filename without directories. Use --source-dir.\n";
        return {};
    }

    for (auto roots : {&directories_, &fallback_}) {
        std::vector<fs::path> matches;
        for (const auto& root : *roots) {
            auto candidate = root / fs::u8path(file);
            std::error_code ec;
            if (!fs::is_regular_file(candidate, ec))
                continue;
            if (std::none_of(matches.begin(), matches.end(), [&](const auto& other) {
                    return fs::equivalent(other, candidate);
                }))
                matches.push_back(candidate);
        }
        if (matches.size() == 1)
            return matches.front();
        if (!matches.empty()) {
            std::cerr << "Ambiguous source " << file << ". Specify one --source-dir:\n";
            for (const auto& path : matches)
                std::cerr << "  " << path.u8string() << '\n';
            return {};
        }
    }
    std::cerr << "Source unavailable: " << file << ". Check --source-dir. Searched:\n";
    for (auto roots : {&directories_, &fallback_})
        for (const auto& root : *roots)
            std::cerr << "  " << (root / fs::u8path(file)).u8string() << '\n';
    return {};
}

void SourceListing::Show(const std::string& file, int line,
                         const std::string& currentFile, int currentLine)
{
    constexpr std::size_t count = 10;
    const bool more = line == 0 && nextLine_ != 0;
    const std::string name = more ? pageFile_ : (file.empty() ? currentFile : file);
    if (name.empty()) {
        std::cerr << "No current source. Stop at a breakpoint or use list file:line.\n";
        return;
    }

    fs::path path;
    try {
        path = Resolve(name);
    } catch (const fs::filesystem_error& e) {
        std::cerr << "Cannot resolve " << name << ": " << e.what() << '\n';
        return;
    }
    if (path.empty())
        return;
    const std::size_t target = more ? nextLine_ : (line ? line : currentLine);
    const std::size_t start = more ? target : (target > 4 ? target - 4 : 1);
    // Keep one window so a short final page can be backfilled on a direct lookup.
    std::ifstream input(path, std::ios::binary);
    std::deque<std::string> lines;
    std::size_t last = 0;
    std::string text;
    while (last < start + count - 1 && std::getline(input, text)) {
        ++last;
        if (last == 1 && text.compare(0, 3, "\xEF\xBB\xBF") == 0)
            text.erase(0, 3);
        if (!text.empty() && text.back() == '\r')
            text.pop_back();
        if (lines.size() == count)
            lines.pop_front();
        lines.push_back(std::move(text));
    }
    if ((input.fail() && !input.eof()) || input.bad()) {
        std::cerr << "Cannot read " << path.u8string() << '\n';
        return;
    }
    if (!target || target > last) {
        std::cerr << (more ? "End of source: " : "Line out of range: ") << name << '\n';
        return;
    }

    const auto window = last - lines.size() + 1;
    const auto first = more ? target : window;
    std::cout << name << ':' << first << '-' << last << '\n';
    for (auto i = first; i <= last; ++i) {
        bool current = name == currentFile && i == static_cast<std::size_t>(currentLine);
        std::cout << (current ? "=>" : "  ") << std::setw(5) << i << "  " << lines[i - window] << '\n';
    }
    pageFile_ = name;
    nextLine_ = last + 1;
}
