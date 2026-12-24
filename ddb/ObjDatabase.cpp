
#include <iostream>
#include <string>
#include <cstdio>

#include "rapidjson/filereadstream.h"
#include "ObjDatabase.h"

using namespace rapidjson;

ObjDatabase::ObjDatabase()
{
	doc_ = nullptr;
}

ObjDatabase::~ObjDatabase()
{
	if (doc_)
		delete doc_;
}

void ObjDatabase::set_cur_source_file(std::string cur_source_file)
{
    cur_source_file_ = cur_source_file;
}

std::string ObjDatabase::cur_source_file()
{
    return cur_source_file_;
}

void ObjDatabase::set_cur_func(std::string cur_func)
{
    cur_func_ = cur_func;
}

std::string ObjDatabase::cur_func()
{
    return cur_func_;
}

bool ObjDatabase::Load(std::string obj_filename)
{
	obj_filename_ = obj_filename;

    FILE* fp = fopen(obj_filename_.c_str(), "rb");

	// 파일 내용을 문자열로 열기
    if (!fp)
    {
        std::cerr << "파일을 열 수 없습니다: " << obj_filename_ << std::endl;
        return false;
    }

    // 파일을 읽을 버퍼 준비 (예: 64KB)
    char readBuffer[65536];
    FileReadStream is(fp, readBuffer, sizeof(readBuffer));

	if (doc_)
	{
		delete doc_;
		doc_ = new Document();
	}
	else
		doc_ = new Document();

    doc_->ParseStream(is);
    fclose(fp);
    if (doc_->HasParseError() || !doc_->IsObject() || !doc_->HasMember("debug_infos")) {
        std::cerr << "Invalid debug information: " << obj_filename_ << std::endl;
        return false;
    }

	return true;
}

void ObjDatabase::Print()
{
    if (!doc_)
        return;

    // JSON 데이터 추출 예제
    if (doc_->HasMember("type_infos")) {
        const Value& type_infos = (*doc_)["type_infos"];
        for (Value::ConstMemberIterator itr = type_infos.MemberBegin(); itr != type_infos.MemberEnd(); ++itr) {
            std::cout << "Type: " << itr->name.GetString() << std::endl;
            const Value& type_info = itr->value;
            if (type_info.HasMember(".type") && type_info[".type"].IsString()) {
                std::cout << "  .type: " << type_info[".type"].GetString() << std::endl;
            }
            if (type_info.HasMember(".name") && type_info[".name"].IsString()) {
                std::cout << "  .name: " << type_info[".name"].GetString() << std::endl;
            }
            if (type_info.HasMember("b") && type_info["b"].IsString()) {
                std::cout << "  b: " << type_info["b"].GetString() << std::endl;
            }
        }
    }

    if (doc_->HasMember("debug_infos")) {
        const Value& debug_infos = (*doc_)["debug_infos"];
        for (Value::ConstMemberIterator fileItr = debug_infos.MemberBegin(); fileItr != debug_infos.MemberEnd(); ++fileItr) {
            std::cout << "File: " << fileItr->name.GetString() << std::endl;
            const Value& functions = fileItr->value;
            for (Value::ConstMemberIterator funcItr = functions.MemberBegin(); funcItr != functions.MemberEnd(); ++funcItr) {
                std::cout << "  Function: " << funcItr->name.GetString() << std::endl;
                const Value& func_info = funcItr->value;
                if (func_info.HasMember(".type") && func_info[".type"].IsString()) {
                    std::cout << "    .type: " << func_info[".type"].GetString() << std::endl;
                }
                if (func_info.HasMember(".name") && func_info[".name"].IsString()) {
                    std::cout << "    .name: " << func_info[".name"].GetString() << std::endl;
                }
                if (func_info.HasMember(".mangled_name") && func_info[".mangled_name"].IsString()) {
                    std::cout << "    .mangled_name: " << func_info[".mangled_name"].GetString() << std::endl;
                }
                if (func_info.HasMember("return_type") && func_info["return_type"].IsString()) {
                    std::cout << "    return_type: " << func_info["return_type"].GetString() << std::endl;
                }
                if (func_info.HasMember("params") && func_info["params"].IsArray()) {
                    std::cout << "    params: " << std::endl;
                    const Value& params = func_info["params"];
                    for (SizeType i = 0; i < params.Size(); i++) {
                        const Value& param = params[i];
                        if (param.HasMember(".type") && param[".type"].IsString()) {
                            std::cout << "      .type: " << param[".type"].GetString() << std::endl;
                        }
                        if (param.HasMember(".name") && param[".name"].IsString()) {
                            std::cout << "      .name: " << param[".name"].GetString() << std::endl;
                        }
                        if (param.HasMember("offset") && param["offset"].IsInt()) {
                            std::cout << "      offset: " << param["offset"].GetInt() << std::endl;
                        }
                    }
                }
                if (func_info.HasMember("locals") && func_info["locals"].IsArray()) {
                    std::cout << "    locals: " << std::endl;
                    const Value& locals = func_info["locals"];
                    for (SizeType i = 0; i < locals.Size(); i++) {
                        const Value& local = locals[i];
                        if (local.HasMember(".type") && local[".type"].IsString()) {
                            std::cout << "      .type: " << local[".type"].GetString() << std::endl;
                        }
                        if (local.HasMember(".name") && local[".name"].IsString()) {
                            std::cout << "      .name: " << local[".name"].GetString() << std::endl;
                        }
                        if (local.HasMember("offset") && local["offset"].IsInt()) {
                            std::cout << "      offset: " << local["offset"].GetInt() << std::endl;
                        }
                    }
                }
            }
        }
    }
}

VarInfo ObjDatabase::GetLocalVar(std::string local_var)
{
    // TODO : 지역 변수 정보 불러오기
    return VarInfo();
}

std::vector<VarInfo> ObjDatabase::GetLocalVars()
{
    std::vector<VarInfo> local_varinfos;
    if (cur_source_file_.empty() || cur_func_.empty())
        return local_varinfos;
    
    if (!doc_->HasMember("debug_infos")) 
        std::cerr << "디버그 정보 파일에서 debug_infos 항목을 찾을 수 없습니다." << std::endl;
    const Value& debug_infos = (*doc_)["debug_infos"];
    if (!debug_infos.HasMember(cur_source_file_.c_str()))
        std::cerr << "디버그 정보 파일에서 소스파일 " << cur_source_file_ << "의 정보를 찾을 수 없습니다." << std::endl;
    const Value& source_file_info = debug_infos[cur_source_file_.c_str()];
    if (!source_file_info.HasMember(cur_func_.c_str()))
        std::cerr << "디버그 정보 파일에서 소스파일 " << cur_source_file_ << "의 내부에서 함수 " << cur_func_ << "의 정보를 찾을 수 없습니다." << std::endl;
    const Value& func_info = source_file_info[cur_func_.c_str()];

    // 지역변수 얻기
    if (!func_info.HasMember("locals"))
        std::cerr << "디버그 정보 파일에서 함수 " << cur_func_ << "의 지역 변수 정보를 찾을 수 없습니다." << std::endl;
    const Value& locals = func_info["locals"];
    for (SizeType i = 0; i < locals.Size(); i++)
    {
        const Value& local = locals[i];
        VarInfo varinfo{local[".type"].GetString(), local[".name"].GetString(), local["offset"].GetInt()};
        local_varinfos.push_back(varinfo);
    }

    return local_varinfos;
}

VarInfo ObjDatabase::GetParamVar(std::string param_var)
{
    return VarInfo();
}

std::vector<VarInfo> ObjDatabase::GetParamVars()
{
    std::vector<VarInfo> param_varinfos;
    if (cur_source_file_.empty() || cur_func_.empty())
        return param_varinfos;

    if (!doc_->HasMember("debug_infos"))
        std::cerr << "디버그 정보 파일에서 debug_infos 항목을 찾을 수 없습니다." << std::endl;
    const Value& debug_infos = (*doc_)["debug_infos"];
    if (!debug_infos.HasMember(cur_source_file_.c_str()))
        std::cerr << "디버그 정보 파일에서 소스파일 " << cur_source_file_ << "의 정보를 찾을 수 없습니다." << std::endl;
    const Value& source_file_info = debug_infos[cur_source_file_.c_str()];
    if (!source_file_info.HasMember(cur_func_.c_str()))
        std::cerr << "디버그 정보 파일에서 소스파일 " << cur_source_file_ << "의 내부에서 함수 " << cur_func_ << "의 정보를 찾을 수 없습니다." << std::endl;
    const Value& func_info = source_file_info[cur_func_.c_str()];

    // 파라미터 변수 얻기
    if (!func_info.HasMember("params"))
        std::cerr << "디버그 정보 파일에서 함수 " << cur_func_ << "의 함수 인자의 변수 정보를 찾을 수 없습니다." << std::endl;
    const Value& params = func_info["params"];
    for (SizeType i = 0; i < params.Size(); i++)
    {
        const Value& param = params[i];
        VarInfo varinfo{ param[".type"].GetString(), param[".name"].GetString(), param["offset"].GetInt() };
        param_varinfos.push_back(varinfo);
    }

    return param_varinfos;
}

std::vector<int> ObjDatabase::GetLines()
{
    std::vector<int> vec_lines;
    if (cur_source_file_.empty() || cur_func_.empty())
        return vec_lines;

    if (!doc_->HasMember("debug_infos"))
        std::cerr << "디버그 정보 파일에서 debug_infos 항목을 찾을 수 없습니다." << std::endl;
    const Value& debug_infos = (*doc_)["debug_infos"];
    if (!debug_infos.HasMember(cur_source_file_.c_str()))
        std::cerr << "디버그 정보 파일에서 소스파일 " << cur_source_file_ << "의 정보를 찾을 수 없습니다." << std::endl;
    const Value& source_file_info = debug_infos[cur_source_file_.c_str()];
    if (!source_file_info.HasMember(cur_func_.c_str()))
        std::cerr << "디버그 정보 파일에서 소스파일 " << cur_source_file_ << "의 내부에서 함수 " << cur_func_ << "의 정보를 찾을 수 없습니다." << std::endl;
    const Value& func_info = source_file_info[cur_func_.c_str()];

    // 라인 목록 얻기
    if (!func_info.HasMember("line_infos"))
        std::cerr << "디버그 정보 파일에서 함수 " << cur_func_ << "의 라인 정보를 찾을 수 없습니다." << std::endl;
    const Value& line_infos = func_info["line_infos"];
    if (!line_infos.HasMember("lines"))
        std::cerr << "디버그 정보 파일에서 함수 " << cur_func_ << "의 라인 목록 정보를 찾을 수 없습니다." << std::endl;
    const Value& lines = line_infos["lines"];
    for (SizeType i = 0; i < lines.Size(); i++)
    {
        vec_lines.push_back(lines[i].GetInt());
    }

    return vec_lines;
}

int ObjDatabase::FrameField(unsigned kind, unsigned pc, const std::string& name) const {
    if (!doc_ || !doc_->HasMember("async_v1")) return -1;
    for (const auto& fn : (*doc_)["async_v1"].GetArray()) {
        if (fn["functionId"].GetUint() != kind) continue;
        for (const auto& state : fn["states"].GetArray()) {
            if (state["pc"].GetUint() != pc) continue;
            for (const auto& var : state["fields"].GetArray())
                if (name == var["name"].GetString()) return var["field"].GetInt();
        }
    }
    return -1;
}
