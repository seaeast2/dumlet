#pragma once

#include <iostream>
#include <sstream>
#include <string>
#include <algorithm>
#include <cctype>
#include <vector>

// 문자열의 앞쪽 공백 제거
std::string LTrim(const std::string& s);

// 문자열의 뒤쪽 공백 제거
std::string RTrim(const std::string& s);

// 문자열의 앞뒤 공백 모두 제거
std::string Trim(const std::string& s);

// 문자열을 공백을 기준으로 분리하는 함수
std::vector<std::string> Split(const std::string& str);

// 파일 이름만 추출
std::string ExtractFilename(const std::string& filename); // test.txt 에서 test 만 추출