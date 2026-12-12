
#include "Utils.h"



// 문자열의 앞쪽 공백 제거
std::string LTrim(const std::string& s) 
{
    std::string result = s;
    result.erase(result.begin(), std::find_if(result.begin(), result.end(), [](unsigned char ch) 
        {
        return !std::isspace(ch);
        }));
    return result;
}

// 문자열의 뒤쪽 공백 제거
std::string RTrim(const std::string& s) 
{
    std::string result = s;
    result.erase(std::find_if(result.rbegin(), result.rend(), [](unsigned char ch) 
        {
        return !std::isspace(ch);
        }).base(), result.end());
    return result;
}

// 문자열의 앞뒤 공백 모두 제거
std::string Trim(const std::string& s) 
{
    return LTrim(RTrim(s));
}

std::vector<std::string> Split(const std::string& str) {
    std::istringstream iss(str);
    std::vector<std::string> tokens;
    std::string token;

    while (iss >> token) {
        tokens.push_back(token);
    }
    return tokens;
}

std::string ExtractFilename(const std::string& filename)
{
    size_t lastindex = filename.find_last_of(".");
    if (lastindex != std::string::npos) {
        return filename.substr(0, lastindex);
    }
    return filename; // 확장자가 없는 경우, 원본 파일명을 반환
}