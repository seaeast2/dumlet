#pragma once


// fullpath 에서 경로와 파일명을 분리
void SplitFilenameAndPath(const std::string& in_fullPath, std::string& out_path, std::string& out_filename);

// 절대경로인지 판별
bool IsAbsolutePath(const std::string& path);

// 경로가 존재하는지 판별
bool IsPathExist(const std::string& path);

// 경로 앞에 ./ 삭제
std::string RemovePrefix(std::string str);

// 상위의 디렉토리 문자열을 반환
std::string GetParentDirectory(const std::string& path);

// "../" 가 있는 경우 input 파일 경로 재조정
std::string AdjustedInputFilePath(const std::string& path, const std::string& input_path);

bool IsSpaceStr(const std::string& str);