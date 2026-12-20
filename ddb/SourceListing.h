#pragma once

#include <filesystem>
#include <string>
#include <vector>

class SourceListing {
public:
    SourceListing(const std::vector<std::string>& directories, const std::string& vm);
    void Reset();
    void Show(const std::string& file, int line, const std::string& currentFile, int currentLine);

private:
    std::filesystem::path Resolve(const std::string& file) const;
    std::vector<std::filesystem::path> directories_;
    std::vector<std::filesystem::path> fallback_;
    std::string pageFile_;
    std::size_t nextLine_ = 0;
};
