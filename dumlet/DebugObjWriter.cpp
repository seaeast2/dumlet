#include "stdafx.h"
#include "rapidjson/prettywriter.h"
#include "rapidjson/writer.h"
#include "rapidjson/stringbuffer.h"
#include "DebugObjWriter.h"
#include "Scope.h"

// TypeInfo ======================================
dumlet::debug::TypeInfo::TypeInfo(rapidjson::Document& d) : d_(d)
{
	kind_ = TypeInfo::Kind::DEBUG_OTHER_TYPE;
}

void dumlet::debug::TypeInfo::set_name(std::string name)
{
	name_ = name;
}

std::string dumlet::debug::TypeInfo::name()
{
	return name_;
}

bool dumlet::debug::TypeInfo::IsClassTypeInfo()
{
	return kind_ == TypeInfo::Kind::DEBUG_CLASS_TYPE;
}

bool dumlet::debug::TypeInfo::IsArrayTypeInfo()
{
	return kind_ == TypeInfo::Kind::DEBUG_ARRAY_TYPE;
}

bool dumlet::debug::TypeInfo::IsOtherTypeInfo()
{
	return kind_ == TypeInfo::Kind::DEBUG_OTHER_TYPE;
}

// ClassTypeInfo ======================================
dumlet::debug::ClassTypeInfo::ClassTypeInfo(rapidjson::Document& d) : TypeInfo(d)
{
	kind_ = TypeInfo::Kind::DEBUG_CLASS_TYPE;
}


void dumlet::debug::ClassTypeInfo::AddField(std::string field_name, std::string type)
{
	fields_.push_back(std::pair<std::string, std::string>(field_name, type));
}

rapidjson::Value& dumlet::debug::ClassTypeInfo::GetTypeInfo()
{
	/*
	"Hello" : {
		".type" : "class",
		".name" : "Hello",
		".mangled_name" : "Hello",
		"a" : "int",
		"b" : "float",
		"aa" : "AA"
	}
	*/
	//type_info_.Clear();
	type_info_.SetObject();
	
	type_info_.AddMember(".type", "class", d_.GetAllocator());

	rapidjson::Value class_name;
	class_name.SetString(name_.c_str(), d_.GetAllocator());
	type_info_.AddMember(".name", class_name, d_.GetAllocator());

	for (auto itr = fields_.begin(); itr != fields_.end(); itr++)
	{
		rapidjson::Value field_name, field_type;
		field_name.SetString(itr->first.c_str(), d_.GetAllocator());
		field_type.SetString(itr->second.c_str(), d_.GetAllocator());
		
		type_info_.AddMember(field_name, field_type, d_.GetAllocator());
	}

	return type_info_;
}

// ArrayTypeInfo ======================================
dumlet::debug::ArrayTypeInfo::ArrayTypeInfo(rapidjson::Document& d) : TypeInfo(d)
{
	kind_ = TypeInfo::Kind::DEBUG_ARRAY_TYPE;
	depth_ = 0;
}

void dumlet::debug::ArrayTypeInfo::set_base_type(std::string base_type)
{
	base_type_ = base_type;
}

std::string dumlet::debug::ArrayTypeInfo::base_type()
{
	return base_type_;
}

void dumlet::debug::ArrayTypeInfo::set_depth(int depth)
{
	depth_ = depth;
}

int dumlet::debug::ArrayTypeInfo::depth()
{
	return depth_;
}

void dumlet::debug::ArrayTypeInfo::GenName()
{
	std::string arr_name = base_type_;
	for (int i = 0; i < depth_; i++)
	{
		arr_name += "[]";
	}
	name_ = arr_name;
}

rapidjson::Value& dumlet::debug::ArrayTypeInfo::GetTypeInfo()
{
	/*
	"int[][]" : [
            {".type" : "array"},
			{"name" : "int[][]"},
            {"base" : "int"},
            {"depth" : "2"}
        ]
	*/
	//type_info_.Clear();
	type_info_.SetArray();

	GenName();
	rapidjson::Value array_name;
	array_name.SetString(name_.c_str(), d_.GetAllocator());

	rapidjson::Value base_type;
	base_type.SetString(base_type_.c_str(), d_.GetAllocator());

	rapidjson::Value depth(depth_);

	type_info_.PushBack(rapidjson::Value().SetObject().AddMember(".type", "array", d_.GetAllocator()), d_.GetAllocator());
	type_info_.PushBack(rapidjson::Value().SetObject().AddMember(".name", array_name, d_.GetAllocator()), d_.GetAllocator());
	type_info_.PushBack(rapidjson::Value().SetObject().AddMember("base", base_type, d_.GetAllocator()), d_.GetAllocator());
	type_info_.PushBack(rapidjson::Value().SetObject().AddMember("depth", depth, d_.GetAllocator()), d_.GetAllocator());

	return type_info_;
}

// DebugInfo ======================================
dumlet::debug::DebugInfo::DebugInfo(rapidjson::Document& d) : d_(d)
{
	kind_ = DebugInfo::Kind::DEBUG_NONE_INFO;
}

bool dumlet::debug::DebugInfo::IsVarInfo()
{
	return kind_ == DebugInfo::Kind::DEBUG_VAR_INFO;
}

bool dumlet::debug::DebugInfo::IsLineInfo()
{
	return kind_ == DebugInfo::Kind::DEBUG_LINE_INFO;
}

bool dumlet::debug::DebugInfo::IsFunctionInfo()
{
	return kind_ == DebugInfo::Kind::DEBUG_FUNCTION_INFO;
}

bool dumlet::debug::DebugInfo::IsSourceFileInfo()
{
	return kind_ == DebugInfo::Kind::DEBUG_SOURCE_FILE_INFO;
}

bool dumlet::debug::DebugInfo::IsNoneInfo()
{
	return kind_ == DebugInfo::Kind::DEBUG_NONE_INFO;
}

// VarInfo ======================================
dumlet::debug::VarInfo::VarInfo(rapidjson::Document& d) : DebugInfo(d)
{
	kind_ = DebugInfo::Kind::DEBUG_VAR_INFO;
	offset_ = 0;
}

void dumlet::debug::VarInfo::set_type(std::string type)
{
	type_ = type;
}

std::string dumlet::debug::VarInfo::type()
{
	return type_;
}

void dumlet::debug::VarInfo::set_name(std::string name)
{
	name_ = name;
}

std::string dumlet::debug::VarInfo::name()
{
	return name_;
}

void dumlet::debug::VarInfo::set_offset(int offset)
{
	offset_ = offset;
}

int dumlet::debug::VarInfo::offset()
{
	return offset_;
}

rapidjson::Value& dumlet::debug::VarInfo::GetDebugInfo()
{
	/*
	{
		".type" : "AA",
		"name" : "g_hello",
		"offset" : 32 // 전역 변수 offset
	}
	*/
	//debug_info_.Clear();
	debug_info_.SetObject();

	rapidjson::Value type;
	type.SetString(type_.c_str(), d_.GetAllocator());
	debug_info_.AddMember(".type", type, d_.GetAllocator());

	rapidjson::Value name;
	name.SetString(name_.c_str(), d_.GetAllocator());
	debug_info_.AddMember(".name", name, d_.GetAllocator());

	rapidjson::Value offset(offset_);
	debug_info_.AddMember("offset", offset, d_.GetAllocator());
	 
	return debug_info_;
}

// LineInfo ======================================

dumlet::debug::LineInfo::LineInfo(rapidjson::Document& d) : DebugInfo(d)
{
	kind_ = DebugInfo::Kind::DEBUG_LINE_INFO;
	line_num_ = 0;
}

void dumlet::debug::LineInfo::set_line_num(int line_num)
{
	line_num_ = line_num;
}

int dumlet::debug::LineInfo::line_num()
{
	return line_num_;
}

void dumlet::debug::LineInfo::AddHiddenVar(std::string var_name)
{
	hidden_vars_.push_back(var_name);
}

std::vector<std::string>& dumlet::debug::LineInfo::hidden_vars()
{
	return hidden_vars_;
}

rapidjson::Value& dumlet::debug::LineInfo::GetDebugInfo()
{
	/*
	"32" : ["a1014", "a1115"]
	*/
	//debug_info_.Clear();
	debug_info_.SetArray();

	for (auto hvar : hidden_vars_)
	{
		rapidjson::Value hidden_var;
		hidden_var.SetString(hvar.c_str(), d_.GetAllocator());
		debug_info_.PushBack(hidden_var, d_.GetAllocator());
	}

	return debug_info_;
}

// FunctionInfo ======================================
dumlet::debug::FunctionInfo::FunctionInfo(rapidjson::Document& d) : DebugInfo(d)
{
	kind_ = DebugInfo::Kind::DEBUG_FUNCTION_INFO;
}

dumlet::debug::FunctionInfo::~FunctionInfo()
{
	for (auto param : params_)
		delete param;

	for (auto local : locals_)
		delete local;

	for (auto line_info : line_infos_)
		delete line_info;
}

void dumlet::debug::FunctionInfo::set_name(std::string name)
{
	name_ = name;
}

std::string dumlet::debug::FunctionInfo::name()
{
	return name_;
}

void dumlet::debug::FunctionInfo::set_mangled_name(std::string mangled_name)
{
	mangled_name_ = mangled_name;
}

std::string dumlet::debug::FunctionInfo::mangled_name()
{
	return mangled_name_;
}

void dumlet::debug::FunctionInfo::set_return_type(std::string return_type)
{
	return_type_ = return_type;
}

std::string dumlet::debug::FunctionInfo::return_type()
{
	return return_type_;
}

void dumlet::debug::FunctionInfo::AddParam(VarInfo* param)
{
	params_.push_back(param);
}

int dumlet::debug::FunctionInfo::GetParamSize()
{
	return params_.size();
}

void dumlet::debug::FunctionInfo::AddLocal(VarInfo* local)
{
	locals_.push_back(local);
}

int dumlet::debug::FunctionInfo::GetLocalSize()
{
	return locals_.size();
}

void dumlet::debug::FunctionInfo::AddLineInfo(LineInfo* line_info)
{
	line_infos_.push_back(line_info);
}

dumlet::debug::LineInfo* dumlet::debug::FunctionInfo::GetLineInfo(int line)
{
	auto it = std::find_if(line_infos_.begin(), line_infos_.end(), [line](LineInfo* input) {
		return input->line_num() == line;
		});

	if (it != line_infos_.end())
		return *it;

	return nullptr;
}

void dumlet::debug::FunctionInfo::UpdateOffsets()
{
	int total_size = GetParamSize() + GetLocalSize();
	for (auto local : locals_)
	{
		local->set_offset(total_size*4 - local->offset()*4);
	}

	for (auto param : params_)
	{
		param->set_offset(total_size * 4 - param->offset() * 4);
	}
}

rapidjson::Value& dumlet::debug::FunctionInfo::GetDebugInfo()
{
	/*
	"main.i" : {
        ".type" : "function",
        ".name" : "main",
        ".mangled_name" : "main.i",
        "return" : "int",
        "params" : [],
        "locals" : [
            {
                ".type" : "int",
                "name" : "a1",
                "offset" : 44,
            },
            {
                ".type" : "int",
                "name" : "a2",
                "offset" : 40,
            },
            {
                ".type" : "int",
                "name" : "a3",
                "offset" : 36,
            },
            ...,
        ],
        "line_infos" : {
            "lines" : [ 21, 22, 27, 32],
            "21" : [], // scope 에 가려져서 비활성화 되는 변수만 표시
            "22" : [],
            "27" : [],
            "32" : ["a1014"]
        }
    },
	*/
	//debug_info_.Clear();
	debug_info_.SetObject();

	debug_info_.AddMember(".type", "function", d_.GetAllocator());
	
	rapidjson::Value name;
	name.SetString(name_.c_str(), d_.GetAllocator());
	debug_info_.AddMember(".name", name, d_.GetAllocator());

	rapidjson::Value mangled_name;
	mangled_name.SetString(mangled_name_.c_str(), d_.GetAllocator());
	debug_info_.AddMember(".mangled_name", mangled_name, d_.GetAllocator());

	rapidjson::Value return_type;
	return_type.SetString(return_type_.c_str(), d_.GetAllocator());
	debug_info_.AddMember("return_type", return_type, d_.GetAllocator());

	UpdateOffsets(); // offset 을 제대로 계산해줌.
	rapidjson::Value params(rapidjson::kArrayType);
	for (auto param : params_)
		params.PushBack(param->GetDebugInfo(), d_.GetAllocator());
	debug_info_.AddMember("params", params, d_.GetAllocator());

	rapidjson::Value locals(rapidjson::kArrayType);
	for (auto local : locals_)
		locals.PushBack(local->GetDebugInfo(), d_.GetAllocator());
	debug_info_.AddMember("locals", locals, d_.GetAllocator());

	rapidjson::Value line_infos(rapidjson::kObjectType);
	rapidjson::Value lines(rapidjson::kArrayType);// 등록된 line 정보들 추가
	for (auto line_info : line_infos_)
	{
		rapidjson::Value line_num;
		line_num.SetString(std::to_string(line_info->line_num()).c_str(), d_.GetAllocator());
		line_infos.AddMember(line_num, line_info->GetDebugInfo(), d_.GetAllocator());

		lines.PushBack(line_info->line_num(), d_.GetAllocator());
	}
	line_infos.AddMember("lines", lines, d_.GetAllocator());

	debug_info_.AddMember("line_infos", line_infos, d_.GetAllocator());


	return debug_info_;
}


// SourceFileInfo ======================================
dumlet::debug::SourceFileInfo::SourceFileInfo(rapidjson::Document& d) : DebugInfo(d)
{
	kind_ = DebugInfo::Kind::DEBUG_SOURCE_FILE_INFO;
}

dumlet::debug::SourceFileInfo::~SourceFileInfo()
{
	for (auto function_info : function_infos_)
		delete function_info;
}

void dumlet::debug::SourceFileInfo::set_src_filename(std::string src_filename)
{
	src_filename_ = src_filename;
}

std::string dumlet::debug::SourceFileInfo::src_filename()
{
	return src_filename_;
}

void dumlet::debug::SourceFileInfo::AddFunctionInfo(FunctionInfo* function_info)
{
	function_infos_.push_back(function_info);
}

rapidjson::Value& dumlet::debug::SourceFileInfo::GetDebugInfo()
{
	//debug_info_.Clear();
	debug_info_.SetObject();

	for (auto function_info : function_infos_)
	{
		rapidjson::Value func_name;
		func_name.SetString(function_info->mangled_name().c_str(), d_.GetAllocator());
		debug_info_.AddMember(func_name, function_info->GetDebugInfo(), d_.GetAllocator());
	}
	return debug_info_;
}


// DebugObjWriter ======================================

dumlet::debug::DebugObjWriter::DebugObjWriter()
{
	d_.SetObject();

	cur_source_file_info_ = nullptr;
	cur_func_info_ = nullptr;
}

dumlet::debug::DebugObjWriter::DebugObjWriter(std::string obj_filename)
{
	d_.SetObject();
	obj_filename_ = obj_filename;

	cur_source_file_info_ = nullptr;
	cur_func_info_ = nullptr;
}

dumlet::debug::DebugObjWriter::~DebugObjWriter()
{
	for (auto type_info : type_infos_)
		delete type_info;

	for (auto debug_info : debug_infos_)
		delete debug_info;

	for (auto global_info : global_infos_)
		delete global_info;
}

void dumlet::debug::DebugObjWriter::set_obj_filename(std::string obj_filename)
{
	obj_filename_ = obj_filename;
}

std::string dumlet::debug::DebugObjWriter::obj_filename()
{
	return obj_filename_;
}

void dumlet::debug::DebugObjWriter::AddTypeInfo(Type* type)
{
	if (type->IsClassTy())
	{
		ClassType* cty = static_cast<ClassType*>(type);
		ClassDecl* cd = cty->GetClassDecl();
		ClassTypeInfo* cti = new ClassTypeInfo(d_);

		// 클래스 이름
		cti->set_name(cty->GetName());

		// 클래스 멤버
		std::vector<VarDecl*> fields = cd->GetAllFields();
		for (auto field : fields)
		{
			cti->AddField(field->GetName(), field->GetType()->GetName());
		}

		type_infos_.push_back(cti);
	}
	else if (type->IsArrayTy())
	{
		ArrayType* aty = static_cast<ArrayType*>(type);
		ArrayTypeInfo* ati = new ArrayTypeInfo(d_);

		ati->set_base_type(aty->GetBaseTy()->GetName());
		ati->set_depth(aty->GetDimension());

		type_infos_.push_back(ati);
	}
}

void dumlet::debug::DebugObjWriter::AddGlobalVarInfo(VarDecl* vd)
{
	// TODO : 전역변수 디버그 정보 입력
}

void dumlet::debug::DebugObjWriter::AddFunctionInfo(FunctionDecl* fd)
{
	bool is_new_source = false;
	SourceFileInfo* sfi = nullptr;
	//fd->source_file()
	// 동일한 source file 이 이미 등록 되어 있는지 검색
	for (auto debug_info : debug_infos_)
	{
		if (debug_info->src_filename() == fd->source_file())
		{
			sfi = debug_info;
			break;
		}
	}
	if (!sfi)
	{
		sfi = new SourceFileInfo(d_);
		sfi->set_src_filename(fd->source_file());
		is_new_source = true;
	}

	FunctionInfo* fi = new FunctionInfo(d_);
	// 함수 이름
	fi->set_name(fd->GetName());
	fi->set_mangled_name(fd->GetMangledName());
	// 리턴 타입
	fi->set_return_type(fd->GetReturnType()->GetName());

	
	int offset = 0;
	// 파라미터
	auto params = fd->GetParams();
	for (auto param : params)
	{
		VarInfo* vi = new VarInfo(d_);
		vi->set_name(param->GetName());
		vi->set_type(param->GetType()->GetName());
		vi->set_offset(offset++);
		fi->AddParam(vi);
	}
	
	sfi->AddFunctionInfo(fi);
	if (is_new_source)
		debug_infos_.push_back(sfi);

	cur_source_file_info_ = sfi;
	cur_func_info_ = fi;
}

void dumlet::debug::DebugObjWriter::AddLocalVarInfo(VarDecl* vd)
{
	VarInfo* vi = new VarInfo(d_);
	vi->set_name(vd->GetName());
	vi->set_type(vd->GetType()->GetName());
	// offset 은 파라미터와 local 변수 전체의 개수를 알아야 계산할 수 있으므로, 
	// 이 순간에는 offset 등록된 순서만 기록한다.
	// 추후 FunctionInfo::UpdateOffsets() 에서 제대로 계산한다.
	vi->set_offset(cur_func_info_->GetParamSize() + cur_func_info_->GetLocalSize()); 
	cur_func_info_->AddLocal(vi);
}

void dumlet::debug::DebugObjWriter::AddLineInfo(int line, std::string info)
{
	LineInfo* line_info = nullptr;

	// 중복검사
	line_info = cur_func_info_->GetLineInfo(line);
	if (!line_info)
		line_info = new LineInfo(d_);
	auto vars = line_info->hidden_vars();
	
	// line 에 기록된 내용도 중복이 있으면 걸러냄.
	if (!info.empty())
	{
		for (auto var : vars)
		{
			if (var == info)
				return;
		}
		line_info->AddHiddenVar(info);
	}

	line_info->set_line_num(line);
	cur_func_info_->AddLineInfo(line_info);
}

void dumlet::debug::DebugObjWriter::WriteDebugObj()
{
	if (obj_filename_.empty())
		return;

	rapidjson::Value type_infos(rapidjson::kObjectType);
	rapidjson::Value debug_infos(rapidjson::kObjectType);

	// 타입정보 생성
	/*
	"type_infos" : {
        "Hello" : [
            {".type" : "class"},
            {".name" : "Hello"},
            {".mangled_name" : "Hello"},
            {"a" : "int"},
            {"b" : "float"},
            {"aa" : "AA"}
        ],
	*/
	for (auto type_info : type_infos_)
	{
		rapidjson::Value& ti = type_info->GetTypeInfo();
		rapidjson::Value name;
		name.SetString(type_info->name().c_str(), d_.GetAllocator());
		type_infos.AddMember(name, ti, d_.GetAllocator());
	}
	d_.AddMember("type_infos", type_infos, d_.GetAllocator());

	// 디버그 정보 생성
	/*
	"debug_infos" : {
        "files" : ["hello.cs", "debug_01.cs"],
        "globals" : [
            {
                ".type" : "AA",
                ".name" : "g_hello",
                "offset" : 32 // 전역 변수 offset
            }
        ],
        "hello.cs" : {
            "functions" : ["main.i", "AA.AA.vi"],
            "main.i" : {
                ".type" : "function",
                ".name" : "main",
                ".mangled_name" : "main.i",
                "return_type" : "int",
                "params" : [],
                "locals" : [
			...
	*/
	for (auto debug_info : debug_infos_)
	{
		rapidjson::Value& di = debug_info->GetDebugInfo();
		rapidjson::Value src_name;
		src_name.SetString(debug_info->src_filename().c_str(), d_.GetAllocator());
		debug_infos.AddMember(src_name, di, d_.GetAllocator());
	}
	d_.AddMember("debug_infos", debug_infos, d_.GetAllocator());

	// JSON 문자열로 변환
	rapidjson::StringBuffer buffer;
	//rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
	rapidjson::PrettyWriter<rapidjson::StringBuffer> writer(buffer);
	d_.Accept(writer);

	// 파일로 출력
	std::ofstream ofs(obj_filename_);
    ofs << buffer.GetString();
    ofs.close();
    if (!ofs)
        throw std::runtime_error("cannot write debug information to " + obj_filename_);
}
