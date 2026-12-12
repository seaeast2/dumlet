#pragma once

#include "rapidjson/document.h"


namespace dumlet
{
class VarDecl;
class ClassDecl;

namespace debug 
{
// 디버그 타입정보 저장 인터페이스 ==============================
// int, float 같은 기본 타입은 따로 정보를 저장하지 않고 타입명을 그대로 쓴다.
class TypeInfo 
{
public:
	enum class Kind : int 
	{
		DEBUG_CLASS_TYPE,
		DEBUG_ARRAY_TYPE,
		DEBUG_OTHER_TYPE
	};
protected:
	Kind kind_;
	rapidjson::Value type_info_;
	rapidjson::Document& d_;

	std::string name_;

public:
	TypeInfo() = delete;
	TypeInfo(rapidjson::Document& d);
	virtual ~TypeInfo() = default;

	void set_name(std::string name);
	std::string name();

	bool IsClassTypeInfo();
	bool IsArrayTypeInfo();
	bool IsOtherTypeInfo();

	virtual rapidjson::Value& GetTypeInfo() = 0;
};

/* class 타입 정보 저장

"Hello" : [
	{".type" : "class"},
	{"a" : "int"},
	{"b" : "float"},
	{"aa" : "AA"}
],
*/ 

class ClassTypeInfo : public TypeInfo 
{
protected:
	
	std::vector< std::pair<std::string, std::string> > fields_; // first : name, second : type

public:
	ClassTypeInfo() = delete;
	ClassTypeInfo(rapidjson::Document& d);
	virtual ~ClassTypeInfo() = default;

	

	void AddField(std::string field_name, std::string type);

	/* 아래 형태로 데이터 출력
		"Hello" : {
			".type" : "class",
			"a" : "int",
			"b" : "float",
			"aa" : "AA"
		} */
	virtual rapidjson::Value& GetTypeInfo() override;
};

// 배열 타입 정보 저장 인터페이스
class ArrayTypeInfo : public TypeInfo 
{
protected:
	std::string base_type_;
	int depth_;

public:
	ArrayTypeInfo() = delete;
	ArrayTypeInfo(rapidjson::Document& d);
	virtual ~ArrayTypeInfo() = default;

	void set_base_type(std::string base_type);
	std::string base_type();

	void set_depth(int depth);
	int depth();

	void GenName(); // 이름 생성

	virtual rapidjson::Value& GetTypeInfo() override;
};

// 디버그 정보 저장 인터페이스 ==================================
class DebugInfo 
{
public:
	enum class Kind : int 
	{
		DEBUG_VAR_INFO,
		DEBUG_LINE_INFO,
		DEBUG_FUNCTION_INFO,
		DEBUG_SOURCE_FILE_INFO,
		DEBUG_NONE_INFO
	};
protected:
	Kind kind_;
	rapidjson::Value debug_info_;
	rapidjson::Document& d_;

public:
	DebugInfo() = delete;
	DebugInfo(rapidjson::Document& d);
	virtual ~DebugInfo() = default;

	bool IsVarInfo();
	bool IsLineInfo();
	bool IsFunctionInfo();
	bool IsSourceFileInfo();
	bool IsNoneInfo();

	virtual rapidjson::Value& GetDebugInfo() = 0;
};

// 변수 정보
class VarInfo : public DebugInfo 
{
protected:
	std::string type_;
	std::string name_;
	int offset_;

public:
	VarInfo() = delete;
	VarInfo(rapidjson::Document& d);
	virtual ~VarInfo() = default;

	void set_type(std::string type);
	std::string type();

	void set_name(std::string name);
	std::string name();

	void set_offset(int offset);
	int offset();

	virtual rapidjson::Value& GetDebugInfo();
};

// 라인별 정보
class LineInfo : public DebugInfo 
{
protected:
	int line_num_;
	std::vector<std::string> hidden_vars_; // 가려진 변수명

public:
	LineInfo() = delete;
	LineInfo(rapidjson::Document& d);
	virtual ~LineInfo() = default;

	void set_line_num(int line_num);
	int line_num();

	void AddHiddenVar(std::string var_name);
	std::vector<std::string>& hidden_vars();

	virtual rapidjson::Value& GetDebugInfo();
};

// 함수 정보
class FunctionInfo : public DebugInfo 
{
protected:
	std::string name_;
	std::string mangled_name_;
	std::string return_type_;
	std::vector<VarInfo*> params_; // 파라미터 목록
	std::vector<VarInfo*> locals_; // 지역변수 목록
	std::vector<LineInfo*> line_infos_; // 라인 정보

public:
	FunctionInfo() = delete;
	FunctionInfo(rapidjson::Document& d);
	virtual ~FunctionInfo();

	void set_name(std::string name);
	std::string name();
	
	void set_mangled_name(std::string mangled_name);
	std::string mangled_name();

	void set_return_type(std::string return_type);
	std::string return_type();

	void AddParam(VarInfo* param);
	int GetParamSize();

	void AddLocal(VarInfo* local);
	int GetLocalSize();

	void AddLineInfo(LineInfo* line_info);
	// 해당 line 정보가 있으면 반환. 없으면 nullptr 반환
	LineInfo* GetLineInfo(int line);

	void UpdateOffsets(); // VarInfo 의 offset 을 계산하여 업데이트함

	virtual rapidjson::Value& GetDebugInfo() override;
};

// 소스 파일 하나에 포함될 정보들
class SourceFileInfo : public DebugInfo
{
protected:
	std::string src_filename_; // key
	
	std::vector<FunctionInfo*> function_infos_; // 함수 정보

public:
	SourceFileInfo() = delete;
	SourceFileInfo(rapidjson::Document& d);
	virtual ~SourceFileInfo();

	void set_src_filename(std::string src_filename);
	std::string src_filename();

	void AddFunctionInfo(FunctionInfo* function_info);

	virtual rapidjson::Value& GetDebugInfo() override;
};

class DebugObjWriter
{
protected:
	std::string obj_filename_; // obj.json 파일의 path + filename

	rapidjson::Document d_;
	

	std::vector<TypeInfo*> type_infos_; // ClassTypeInfo, ArrayTypeInfo 가 들어감
	std::vector<SourceFileInfo*> debug_infos_; // SourceFileInfo 가 들어감.
	std::vector<VarInfo*> global_infos_; // 전역 변수

	rapidjson::Value debug_obj_;

	// 현재 작업중인 소스, 함수 정보
	SourceFileInfo* cur_source_file_info_;
	FunctionInfo* cur_func_info_;

public:
	DebugObjWriter();
	DebugObjWriter(std::string obj_filename);
	~DebugObjWriter();

	void set_obj_filename(std::string obj_filename);
	std::string obj_filename();

	// Type 에서 TypeInfo 생성 추가
	void AddTypeInfo(Type* type);
	// 전역 변수 정보 추가
	void AddGlobalVarInfo(VarDecl* vd);
	// FunctionDecl 에서 FunctionInfo 생성 추가. SourceFileInfo 는 Decl::source_file_ 을 참조 한다.
	void AddFunctionInfo(FunctionDecl* fd);
	// 지역 변수 정보 추가
	void AddLocalVarInfo(VarDecl* vd); 
	// 라인 정보 추가
	void AddLineInfo(int line, std::string info);


	void WriteDebugObj();
};
}
}

