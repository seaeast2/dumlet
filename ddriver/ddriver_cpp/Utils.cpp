#include <vector>
#ifndef _WIN32
#include <filesystem>
#endif
#include <string>
#include <regex>
#include <sys/stat.h>
#include <iostream>
#include "Utils.h"


void SplitFilenameAndPath(const std::string& fullPath, std::string& path, std::string& filename) {
#ifndef _WIN32
    const std::filesystem::path file(fullPath);
    path = file.parent_path().string();
    filename = file.filename().string();
#else
    size_t found = fullPath.find_last_of("/\\");
    if (found != std::string::npos) {
        path = fullPath.substr(0, found);
        filename = fullPath.substr(found + 1);
    }
    else {
        // 경로 구분자가 없는 경우 전체 문자열이 파일명으로 가정
        path = "";
        filename = fullPath;
    }
#endif
}


bool IsAbsolutePath(const std::string& path)
{
#ifndef _WIN32
    return std::filesystem::path(path).is_absolute();
#else
    // 정규 표현식을 사용하여 경로가 절대 경로인지 확인합니다.
    std::regex absolutePathRegex("^[a-zA-Z]:(\\\\|/)|^/");
    std::match_results<std::string::const_iterator> match;
    if (std::regex_search(path, match, absolutePathRegex))
        return true;
    return false;
#endif
}


bool IsPathExist(const std::string& path)
{
    struct stat buffer;
    return (stat(path.c_str(), &buffer) == 0);
}

std::string RemovePrefix(std::string str) {
#ifdef _WIN32
    if (str.compare(0, 3, "..\\") == 0 || 
        str.compare(0, 3, "../") == 0) {
        return str;
    }
    else if (str.compare(0, 2, ".\\") == 0) {
        str.erase(0, 2);
    }
    else if (str.compare(0, 2, "./") == 0) {
        str.erase(0, 2);
    }
    else if (str.compare(0, 1, ".") == 0) {
        str.erase(0, 1);
    }
    
#endif
    return str;
}


#ifdef _WIN32
size_t GetEndPos(const std::string& path, size_t start_pos) {
    size_t end = path.find("\\", start_pos);
    if (end == std::string::npos)
        end = path.find("/", start_pos);

    return end;
}

std::string GetParentDirectory(const std::string& path) {
    std::vector<std::string> path_components;

    // 경로 문자열을 구분자를 기준으로 분해합니다.
    size_t start = 0;
    size_t end = GetEndPos(path, 0);
    while (end != std::string::npos) {
        path_components.push_back(path.substr(start, end - start));
        start = end + 1;
        end = GetEndPos(path, start);
    }
    path_components.push_back(path.substr(start));

    // 마지막 경로 구성 요소가 비어있는 경우 제거합니다.
    if (path_components.back().empty()) {
        path_components.pop_back();
    }

    // 마지막 경로 구성 요소가 "."인 경우 제거합니다.
    if (path_components.back() == ".") {
        path_components.pop_back();
    }

    // 상위 디렉토리 문자열을 조합합니다.
    std::string parent_directory;
    for (int i = 0; i < path_components.size()-1; ++i) {
        parent_directory += path_components[i] + "\\";
    }
    if (!parent_directory.empty())
        parent_directory.pop_back(); // 마지막 \ 삭제

    return parent_directory;
}

#endif

std::string AdjustedInputFilePath(const std::string& path, const std::string& input_path)
{
    if (path.empty())
        return std::string();

#ifndef _WIN32
    return (std::filesystem::path(path) / input_path).string();
#else
    std::string adjusted_path = path;
    std::string input_file = input_path;

    
    while (!input_file.compare(0, 2, ".."))
    {
        //std::string delimiter = std::string(1, input_file.at(2));        
        adjusted_path = GetParentDirectory(adjusted_path);
        input_file = input_file.substr(3);
    }
    
    std::string result_path = adjusted_path + "\\" + input_file;
    return result_path;
#endif
}

bool IsSpaceStr(const std::string& str)
{
    for (char c : str)
    {
        if (!std::isspace(c))
            return false;

    }
    return true;
}


