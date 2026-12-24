#pragma once

#include "rapidjson/document.h"
#include <vector>

// 변수 정보
struct VarInfo {
	std::string type_;
	std::string name_;
	int offset_;
};

// obj.json 데이터베이스
class ObjDatabase
{
	std::string obj_filename_;
	rapidjson::Document* doc_;

	std::string cur_source_file_;
	std::string cur_func_;

public:
	ObjDatabase();
	~ObjDatabase();

	void set_cur_source_file(std::string cur_source_file);
	std::string cur_source_file();

	void set_cur_func(std::string cur_func);
	std::string cur_func();

	bool Load(std::string obj_filename);
    int FrameField(unsigned kind, unsigned pc, const std::string& name) const;
	void Print();

	VarInfo GetLocalVar(std::string local_var);
	// 현재 함수의 지역변수 정보 얻기
	std::vector<VarInfo> GetLocalVars(); 

	VarInfo GetParamVar(std::string param_var);
	// 현재 함수의 파라미터 정보 얻기
	std::vector<VarInfo> GetParamVars();
	// 현재 함수의 라인 정보 얻기
	std::vector<int> GetLines();
};

