#include "stdafx.h"

#include "ASTContext.h"
#include "ValueEvaluator.h"


using namespace dumlet;

dumlet::ASTContext::ASTContext()
{
	voidty_ = new PrimitiveType("void", 0);
	boolty_ = new PrimitiveType("bool", 4);
	intty_ = new PrimitiveType("int", 4);
	floatty_ = new PrimitiveType("float", 4);
	stringty_ = new PrimitiveType("string", 0);
	reflectionty_ = new PrimitiveType("type", 4);
	objectty_ = new ObjectType();

	arc_enabled_ = false;
	has_error_ = false;
	debug_enabled_ = false;
}

dumlet::ASTContext::~ASTContext()
{
	for (auto& item : taskTypes) delete item.second;
	delete reflectionty_;
	delete objectty_;
	delete stringty_;
	delete floatty_;
	delete intty_;
	delete boolty_;
	delete voidty_;
}

Type* dumlet::ASTContext::GetVoidTy() { return (Type*)voidty_; }
Type* dumlet::ASTContext::GetBoolTy() { return (Type*)boolty_; }
Type* dumlet::ASTContext::GetIntTy() { return (Type*)intty_; }
Type* dumlet::ASTContext::GetFloatTy() { return (Type*)floatty_; }
Type* dumlet::ASTContext::GetStringTy() { return (Type*)stringty_; }

Type* dumlet::ASTContext::GetReflectionTy() { return reflectionty_; }

Type* dumlet::ASTContext::GetObjectTy()
{
	return objectty_;
}



void dumlet::ASTContext::AddArrayType(ArrayType* at)
{
	if (HasArrayType(at))
		return;

#ifdef _DEBUG_PRINT_AST_CONTEXT
	DEBUG_PRINT("ASTContext::AddArrayType() - " + at->toString());
#endif

	array_types_.push_back(at);
}

ArrayType* dumlet::ASTContext::FindArrayType(Type* basety, int length)
{
	auto it = std::find_if(array_types_.begin(), array_types_.end(),
		[&](ArrayType* input) -> bool
		{
			if (input->GetLength() != length)
				return false;

			if (input->GetBaseTy() != basety)
				return false;

			return true;
		});

	if (it != array_types_.end())
		return (*it);

	return nullptr;
}

ArrayType* dumlet::ASTContext::FindArrayTypeWithDim(Type* originty, int dimension)
{
	for (auto aty : array_types_)
	{
		if (aty->GetOriginTy() == originty &&
			aty->GetDimension() == dimension)
			return aty;
	}
	return nullptr;
}

ArrayType* dumlet::ASTContext::FindArrayType(std::string name)
{
	// name 으로 동일한 array type 이 있는지 검색
	auto it = std::find_if(array_types_.begin(), array_types_.end(),
		[&](ArrayType* aty) -> bool
		{
			return aty->GetName() == name;
		});

	// array type 이름 검색후 동일한 이름이 있으면 이미 있는것 Return
	if (it != array_types_.end())
		return (*it);

	return nullptr;
}

bool dumlet::ASTContext::HasArrayType(ArrayType* at)
{
	auto it = std::find_if(array_types_.begin(), array_types_.end(),
		[&](ArrayType* input) -> bool
		{
			return *input == *at;
		});

	if (it != array_types_.end())
		return true;

	return false;
}
std::vector<ArrayType*>& dumlet::ASTContext::GetArrayTypes() { return array_types_; }

void dumlet::ASTContext::AddFuncType(FunctionType* ft)
{
	if (HasFuncType(ft))
		return;

#ifdef _DEBUG_PRINT_AST_CONTEXT
	DEBUG_PRINT("ASTContext::AddFuncType() - " + ft->toString());
#endif
		
	function_types_.push_back(ft);
}

FunctionType* dumlet::ASTContext::FindFuncType(Type* retty, std::vector<Type*>& param)
{
	auto it = std::find_if(function_types_.begin(), function_types_.end(),
		[&](FunctionType* input) -> bool
		{
			if (input->GetReturnTy() != retty)
				return false;

			if (input->GetParamTys().size() != param.size())
				return false;

			// 파라미터들 비교
			auto cparam_itr = param.begin();
			auto input_params = input->GetParamTys();
			for (auto input_param : input_params)
			{
				if (input_param != (*cparam_itr))
					return false;
				cparam_itr++;
			}

			return true;
		});

	if (it != function_types_.end())
		return (*it);

	return nullptr;

}


FunctionType* dumlet::ASTContext::FindFuncType(std::string name)
{
	// name 으로 동일한 func type 이 있는지 검색
	auto it = std::find_if(function_types_.begin(), function_types_.end(),
		[&](FunctionType* fty) -> bool
		{
			return fty->GetName() == name;
		});

	// func type 이름 검색후 동일한 이름이 있으면 이미 있는것 Return
	if (it != function_types_.end())
		return (*it);
	return nullptr;
}


bool dumlet::ASTContext::HasFuncType(FunctionType* ft)
{
	auto it = std::find_if(function_types_.begin(), function_types_.end(),
		[&](FunctionType* input) -> bool
		{
			return input->GetName() == ft->GetName();
		});

	if (it != function_types_.end())
		return true;

	return false;
}

std::vector<FunctionType*>& dumlet::ASTContext::GetFuncTypes()
{
	return function_types_;
}

FunctionType* dumlet::ASTContext::GetFuncTypeFromDecl(FunctionDecl* fd)
{
	if (!fd)
		return nullptr;

	FunctionType* fty = nullptr;
	if (fd->GetType())
	{
		fty = static_cast<FunctionType*>(fd->GetType());
		return fty;
	}
	else
		fty = fd->BuildFunctionTy();

	FunctionType* found_fty = FindFuncType(fty->GetName());

	if (found_fty)
	{// 이미 중복이 있는 경우
		delete fty;
		fd->SetType(found_fty);
		return found_fty;
	}

	// 새로운 타입 등록
	AddFuncType(fty);
	fd->SetType(fty);

	return fty;
}


void ASTContext::AddClassType(ClassType* ct)
{
	if (FindClassType(ct->GetName()))
		return;

#ifdef _DEBUG_PRINT_AST_CONTEXT
	DEBUG_PRINT("ASTContext::AddClassType() - " + ct->toString());
#endif

	class_types_.push_back(ct);
}

ClassType* ASTContext::FindClassType(std::string name)
{
	// name 으로 동일한 class 가 있는지 검색
	auto it = std::find_if(class_types_.begin(), class_types_.end(), 
		[&](ClassType* clty) -> bool 
		{ 
			return clty->GetName() == name; 
		});

	// class 이름 검색후 동일한 이름이 있으면 이미 있는것 Return
	if (it != class_types_.end())
		return (*it);
		
	return nullptr;
}

std::vector<ClassType*>& dumlet::ASTContext::GetClassTypes()
{
	return class_types_;
}


void ASTContext::AddEnumType(EnumType* et)
{
	if (HasEnumType(et)) // 이미 있으면 리턴
		return;

	enum_types_.push_back(et);
}

EnumType* ASTContext::FindEnumType(std::string name)
{
	// name 으로 동일한 class 가 있는지 검색
	auto it = std::find_if(enum_types_.begin(), enum_types_.end(),
		[&](EnumType* clty) -> bool
		{
			return clty->GetName() == name;
		});

	// class 이름 검색후 동일한 이름이 있으면 이미 있는것 Return
	if (it != enum_types_.end())
		return (*it);

	return nullptr;
}

bool ASTContext::HasEnumType(EnumType* ct)
{
	auto it = std::find_if(enum_types_.begin(), enum_types_.end(),
		[&](EnumType* input) -> bool
		{
			// operator==() 통해 비교
			return *input == *ct;
		});

	if (it != enum_types_.end())
		return true;

	return false;
}

std::vector<EnumType*>& dumlet::ASTContext::GetEnumTypes()
{
	return enum_types_;
}

void dumlet::ASTContext::AddVarDecl(VarDecl* var) 
{ 
	var_decls_.push_back(var); 
}

std::vector<VarDecl*>& dumlet::ASTContext::GetVarDecls() 
{ 
	return var_decls_; 
}

std::vector<VarDecl*> dumlet::ASTContext::GetVarDecls(std::string source_file)
{
	std::vector<VarDecl*> vds;
	for (auto var_decl : var_decls_)
	{
		if (var_decl->source_file() == source_file)
			vds.push_back(var_decl);
	}
	return vds;
}

VarDecl* dumlet::ASTContext::FindVarDecl(std::string name)
{
	// 이름으로 vardel 검색
	auto res = std::find_if(var_decls_.begin(), var_decls_.end(), [&](VarDecl* vd)->bool {
		return vd->GetName() == name;
		});

	if (res != var_decls_.end())
		return (*res);

	return nullptr;
}

void dumlet::ASTContext::AddFuncDecl(FunctionDecl* fd) 
{ 
	func_decls_.push_back(fd); 
}

std::vector<FunctionDecl*>& dumlet::ASTContext::GetFuncDecls() 
{ 
	return func_decls_; 
}

std::vector<FunctionDecl*> dumlet::ASTContext::GetFuncDeclsInSourceFile(std::string source_file)
{
	std::vector<FunctionDecl*> fds;
	for (auto func_decl : func_decls_)
	{
		if (func_decl->source_file() == source_file)
			fds.push_back(func_decl);
	}
	return fds;
}

FunctionDecl* dumlet::ASTContext::FindFuncDecl(std::string name)
{
	// 이름으로 FunctionDecl 검색
	auto res = std::find_if(func_decls_.begin(), func_decls_.end(), [&](FunctionDecl* fd)->bool {
		return fd->GetName() == name;
		});

	if (res != func_decls_.end())
		return (*res);

	return nullptr;
}

void dumlet::ASTContext::AddClassDecl(ClassDecl* cd) 
{
	if (!cd)
		return;

	if (!FindClassDecl(cd->GetName()))
		class_decls_.push_back(cd); 
}

std::vector<ClassDecl*>& dumlet::ASTContext::GetClassDecls() 
{ 
	return class_decls_; 
}

std::vector<ClassDecl*> dumlet::ASTContext::GetClassDeclsInSourceFile(std::string source_file)
{
	std::vector<ClassDecl*> cds;
	for (auto class_decl : class_decls_)
	{
		if (class_decl->source_file() == source_file)
			cds.push_back(class_decl);
	}
	return cds;
}

ClassDecl* dumlet::ASTContext::FindClassDecl(std::string name)
{
	// 이름으로 FunctionDecl 검색
	auto res = std::find_if(class_decls_.begin(), class_decls_.end(), [&](ClassDecl* cd)->bool {
		return cd->GetName() == name;
		});

	if (res != class_decls_.end())
		return (*res);

	return nullptr;
}

ClassType* dumlet::ASTContext::GetClassTypeFromDecl(ClassDecl* cd)
{
	ClassType* cty = FindClassType(cd->GetName());
	if (cty)
		return cty;

	cty = new ClassType(cd->GetName());
	cty->SetClassDecl(cd);
	cd->SetType(cty);
	return cty;
}

std::string dumlet::ASTContext::GetClosureBaseName(Type* retty, std::vector<Type*>& paramtys)
{
	// class ClosureBase.vifs 형태의 이름 생성
	std::string closurebase_name("ClosureBase.");
	closurebase_name += GetShortTypeName(retty);
	for (auto paramty : paramtys)
		closurebase_name += GetShortTypeName(paramty);
	return closurebase_name;
}

void dumlet::ASTContext::AddEnumDecl(EnumDecl* ed) 
{ 
	enum_decls_.push_back(ed); 
}

std::vector<EnumDecl*>& dumlet::ASTContext::GetEnumDecls() 
{ 
	return enum_decls_; 
}

std::vector<EnumDecl*> dumlet::ASTContext::GetEnumDecls(std::string source_file)
{
	std::vector<EnumDecl*> eds;
	for (auto enum_decl : enum_decls_)
	{
		if (enum_decl->source_file() == source_file)
			eds.push_back(enum_decl);
	}
	return eds;
}

EnumDecl* dumlet::ASTContext::FindEnumDecl(std::string name)
{
	// 이름으로 FunctionDecl 검색
	auto res = std::find_if(enum_decls_.begin(), enum_decls_.end(), [&](EnumDecl* ed)->bool {
		return ed->GetName() == name;
		});

	if (res != enum_decls_.end())
		return (*res);

	return nullptr;
}

void dumlet::ASTContext::AddGenericFuncDecl(GenericFunctionDecl* gfd)
{
	generic_func_decls_.push_back(gfd);
}

std::vector<GenericFunctionDecl*>& dumlet::ASTContext::GetGenericFuncDecls()
{
	return generic_func_decls_;
}

GenericFunctionDecl* dumlet::ASTContext::FindGenericFuncDecl(std::string func_name)
{
	// 이름으로 GenericClassDecl 검색
	auto res = std::find_if(generic_func_decls_.begin(), generic_func_decls_.end(), [&](GenericFunctionDecl* gfd)->bool {
		return gfd->GetName() == func_name;
		});

	if (res != generic_func_decls_.end())
		return (*res);

	return nullptr;
}

void dumlet::ASTContext::AddGenericClassDecl(GenericClassDecl* gd)
{
	generic_class_decls_.push_back(gd);
}

std::vector<GenericClassDecl*>& dumlet::ASTContext::GetGenericClassDecls()
{
	return generic_class_decls_;
}

GenericClassDecl* dumlet::ASTContext::FindGenericClassDecl(std::string name)
{
	// 이름으로 GenericClassDecl 검색
	auto res = std::find_if(generic_class_decls_.begin(), generic_class_decls_.end(), [&](GenericClassDecl* gd)->bool {
		return gd->GetName() == name;
		});

	if (res != generic_class_decls_.end())
		return (*res);

	return nullptr; 
}

// 이항 연산일때 암시적 타입 변환 테이블
Type* dumlet::ASTContext::TypePromotionInBinOp(Type* to_ty, Type* from_ty)
{
	if (to_ty == from_ty)
		return to_ty;

	if (to_ty->IsBoolTy())
	{
		if (from_ty->IsBoolTy())
			return GetBoolTy();
		else if (from_ty->IsIntTy())
			return GetIntTy();
		else if (from_ty->IsStringTy())
			return GetStringTy();
	}
	else if (to_ty->IsIntTy())
	{
		if (from_ty->IsBoolTy())
			return GetIntTy();
		else if (from_ty->IsIntTy())
			return GetIntTy();
		else if (from_ty->IsFloatTy())
			return GetFloatTy();
		else if (from_ty->IsStringTy())
			return GetStringTy();
	}
	else if (to_ty->IsFloatTy())
	{
		if (from_ty->IsIntTy())
			return GetFloatTy();
		else if (from_ty->IsFloatTy())
			return GetFloatTy();
		else if (from_ty->IsStringTy())
			return GetStringTy();
	}
	else if (to_ty->IsStringTy())
	{
		if (from_ty->IsBoolTy())
			return GetStringTy();
		else if (from_ty->IsIntTy())
			return GetStringTy();
		else if (from_ty->IsFloatTy())
			return GetStringTy();
		else if (from_ty->IsStringTy())
			return GetStringTy();
	}

	// TODO : class 간의 연산의 경우 operator 연산자에서 처리 할 것.

	// ClassType, ArrayType 경우에는 Type Promotion 안됨.

	return nullptr;
}

// 할당 연산일 때 암시적 타입 변환 테이블
Type* dumlet::ASTContext::ImplicitTypeCasting(Type* to_ty, Type* from_ty)
{
	if (to_ty == from_ty)
		return to_ty;

	if (to_ty->IsBoolTy())
	{
		if (from_ty->IsBoolTy())
			return GetBoolTy();
	}
	else if (to_ty->IsIntTy())
	{
		if (from_ty->IsBoolTy())
			return GetIntTy();
		else if (from_ty->IsIntTy())
			return GetIntTy();
	}
	else if (to_ty->IsFloatTy())
	{
		if (from_ty->IsIntTy())
			return GetFloatTy();
		else if (from_ty->IsFloatTy())
			return GetFloatTy();
	}
	else if (to_ty->IsClassTy())
	{
		// interface - 할당 연산시 암시적 타입캐스팅 추가
		// 관계없는 변환인 경우
		if (!from_ty->IsClassTy())
			return nullptr;

		ClassType* to_cty = static_cast<ClassType*>(to_ty);
		ClassType* from_cty = static_cast<ClassType*>(from_ty);

		// up casting 인 경우
		if (from_cty->IsKindOfBaseClassTy(to_cty) ||
			from_cty->IsKindOfInterfaceTy(to_cty))
		{
			return to_ty;
		}

		// 암시적 down casting 불허
	}
	else if (to_ty->IsObjectTy())
	{ // class 나 array 를 object 타입으로 대입하는 경우
		if (from_ty->IsClassTy() ||
			from_ty->IsArrayTy())
			return to_ty;
	}

	return nullptr;
}

// 명시적 타입캐스팅 테이블 참고
Type* dumlet::ASTContext::ExplicitTypeCasting(Type* to_ty, Type* from_ty)
{
	if (to_ty == from_ty)
		return to_ty;

	// Enum values share the int representation. Crossing the type boundary
	// in an expression requires an explicit cast.
	if ((to_ty->IsIntTy() && from_ty->IsEnumTy()) ||
		(to_ty->IsEnumTy() && from_ty->IsIntTy()))
		return to_ty;

	if (to_ty->IsBoolTy())
	{
		if (from_ty->IsBoolTy() || from_ty->IsIntTy())
			return GetBoolTy();
	}
	else if (to_ty->IsIntTy())
	{
		if (from_ty->IsBoolTy() || from_ty->IsIntTy() || from_ty->IsFloatTy())
			return GetIntTy();
	}
	else if (to_ty->IsFloatTy())
	{
		if (from_ty->IsIntTy() || from_ty->IsFloatTy())
			return GetFloatTy();
	}
	else if (to_ty->IsStringTy())
	{
		if (from_ty->IsBoolTy() || from_ty->IsIntTy() || from_ty->IsFloatTy() ||
			from_ty->IsStringTy())
			return GetStringTy();
	}
	else if (to_ty->IsClassTy())
	{
		// 관계없는 변환인 경우
		if (!from_ty->IsClassTy())
			return nullptr;

		ClassType* to_cty = static_cast<ClassType*>(to_ty);
		ClassType* from_cty = static_cast<ClassType*>(from_ty);

		// up casting 인 경우
		if (from_cty->IsKindOfBaseClassTy(to_cty) ||
			from_cty->IsKindOfInterfaceTy(to_cty))
		{
			return to_ty;
		}

		// 명시적 상속 class down casting 인 경우 허용
		if (to_cty->IsKindOfBaseClassTy(from_cty))
		{
			// 경고 출력
			std::cerr << "경고 : 타입 " << from_cty->GetName() << " 에서 타입 " << to_cty->GetName() << " 으로의 캐스팅은 안전하지 않습니다.\n";
			return to_ty;
		}

		// interface down casting 인 경우 불가
	}
	else if (to_ty->IsObjectTy())
	{ // class 나 array 를 object 타입으로 대입하는 경우
		if (from_ty->IsClassTy() ||
			from_ty->IsArrayTy())
			return to_ty;
	}

	return nullptr;
}

namespace
{
	// Leave only values that the backend can encode directly in global data.
	// Operators on objects must go through name resolution inside a function,
	// even when the destination is a primitive type.
	bool HasStaticInitializer(VarDecl* variable)
	{
		auto* init = variable->GetInitializer();
		if (!init) return true;
		auto* type = variable->GetType();
		if (type->IsStringTy())
			return false; // Register and assign literals in __global_var_init, including repeated runs.
		if (type->IsFloatTy())
		{
			float value;
			return ValueEvaluator().EvaluateFloat(init, value) == EResult::eSuccess;
		}
		if (type->IsIntTy() || type->IsBoolTy())
		{
			int value;
			return ValueEvaluator().EvaluateInt(init, value) == EResult::eSuccess;
		}
		return false;
	}
}

void dumlet::ASTContext::CreateGlobalVarInitFunc(bool init_once)
{
	// TODO : 생성되는 Node들에 Token 정보 추가 하기. main 함수 시작 위치 정도로 설정하면 되지 싶음.
	FunctionDecl* mainfd = FindFuncDecl("main");
	if (!mainfd || !mainfd->GetBody())
		return;

	if (init_once)
	{
		// 전역 변수 영역에 'bool __global_var_init_once = true;' 추가
		BoolLiteralNode* io_initializer = new BoolLiteralNode();
		io_initializer->SetValue(true);
		VarDecl* io_vd = new VarDecl(new TypeNode(GetBoolTy()),"__global_var_init_once", io_initializer);
		AddVarDecl(io_vd);
	}

	// void __global_var_init() 함수 FunctionDecl 생성
	FunctionDecl* gvar_init_fd = new FunctionDecl(new TypeNode(GetVoidTy()), "__global_var_init");
	BlockNode* bn = new BlockNode();
	gvar_init_fd->set_source_file(mainfd->source_file());
	gvar_init_fd->SetBody(bn);
	AddFuncDecl(gvar_init_fd);

	// Run dynamic initializers in declaration order.
	for (auto* gvar : var_decls_)
	{
		if (!HasStaticInitializer(gvar))
			bn->AddStmt(new ExprStmtNode(gvar->TakeInitializer()));
	}

	//__global_var_init() 호출 생성
	VariableNode* vn = new VariableNode("__global_var_init");
	vn->SetFuncCall(true);
	FuncCallNode* fc = new FuncCallNode(vn, new ExprListNode(ExprListNode::EExprListNodeKind::eArguments));

	if (init_once)
	{
		/*
		main() 함수의 첫머리에 아래 코드 추가
		if (__global_var_init_once) 
		{ 
			__global_var_init();
			__global_var_init_once = false;
		}
		*/
		VariableNode* cond = new VariableNode("__global_var_init_once");
		BlockNode* thenbody = new BlockNode();
		thenbody->AddStmt(new ExprStmtNode(fc));
		BoolLiteralNode* false_value = new BoolLiteralNode();
		false_value->SetValue(false);
		AssignNode* an = new AssignNode(cond, false_value);
		thenbody->AddStmt(new ExprStmtNode(an));
		IfNode* in = new IfNode(cond, thenbody, nullptr);
		mainfd->GetBody()->PushFrontStmt(in);
	}
	else
	{
		/*
		main() 함수의 첫머리에 아래 코드 추가
		__global_var_init();
		*/
		mainfd->GetBody()->PushFrontStmt(new ExprStmtNode(fc));
	}

}

void dumlet::ASTContext::AddImportPath(const std::string& path)
{
	import_paths_.push_back(path);
}

std::string dumlet::ASTContext::FindImportFile(const std::string& filename) const
{
	for (const auto& dir : import_paths_)
	{
		const auto path = dir + "/" + filename;
		if (std::ifstream(path).good())
			return path;
	}
	return {};
}

void dumlet::ASTContext::AddImportFile(const std::string importfile)
{
	// 중복 방지
	auto it = std::find_if(imported_files_.begin(), imported_files_.end(),
		[&](std::string input) -> bool
		{
			return input == importfile;
		});

	if (it == imported_files_.end())
		imported_files_.push_back(importfile);
}

bool dumlet::ASTContext::IsImportedFile(const std::string importfile)
{
	auto it = std::find_if(imported_files_.begin(), imported_files_.end(),
		[&](std::string input) -> bool
		{
			return input == importfile;
		});

	if (it != imported_files_.end())
		return true;
	return false;
}

std::vector<std::string>& dumlet::ASTContext::imported_files()
{
	return imported_files_;
}

void dumlet::ASTContext::set_arc_enabled(bool arc)
{
	arc_enabled_ = arc;
}

bool dumlet::ASTContext::arc_enabled()
{
	return arc_enabled_;
}

void dumlet::ASTContext::set_has_error(bool has_error)
{
	has_error_ = has_error;
}

bool dumlet::ASTContext::has_error()
{
	return has_error_;
}

void dumlet::ASTContext::set_debug_enabled(bool debug)
{
	debug_enabled_ = debug;
}

bool dumlet::ASTContext::debug_enabled()
{
	return debug_enabled_;
}

Type* ASTContext::TaskOf(Type* result)
{
    auto& type = taskTypes[result];
    if (!type) {
        type = new PrimitiveType(result->IsVoidTy() ? "Task" : "Task<" + result->GetName() + ">", 4);
        type->taskResult = result;
    }
    return type;
}

// Called once, after imports. A synchronous compilation retains its original
// type namespace, including user-defined classes named Task.
void ASTContext::PrepareAsync()
{
    SourceSpan first;
    auto collect = [&](GenericFunctionDecl* f) {
        if (!f->IsAsync()) return;
        if (!first) first = f->asyncSpan;
        if (!f->GetBody())
            throw DumletSemaException(f->asyncSpan, "ASYNC_DECL: an async function requires a body");
        auto* result = f->GetReturnTypeNode()->GetType();
        if (!result->IsGenericTy() || result->GetName() != "Task")
            throw DumletSemaException(f->asyncSpan, "ASYNC_DECL: expected Task or Task<T>");
    };
    for (auto* f : GetGenericFuncDecls()) collect(f);
    for (auto* c : GetGenericClassDecls())
        for (auto* f : c->GetOwnMethods()) collect(f);
    if (!first) return;
    auto conflict = [&](Decl* d) {
        throw DumletSemaException(d->GetToken(), "ASYNC_ENTRY: " + d->GetName() +
            " conflicts with async built-in required by " + first.Filename() + ":" + std::to_string(first.Line()));
    };
    for (auto* c : GetGenericClassDecls()) if (c->GetName() == "Task") conflict(c);
    for (auto* f : GetGenericFuncDecls()) {
        const auto& params = f->GetParams();
        if (f->kernel == 2) {
            if (asyncRoot) throw DumletSemaException(f->GetToken(), "multiple compute entries");
            asyncRoot = f->asyncSpan;
        } else if (f->GetName() == "main") {
            if (asyncRoot || !f->IsAsync() || !params.empty() || !f->GetGenericTypeParams().empty() ||
                !static_cast<GenericType*>(f->GetReturnTypeNode()->GetType())->GetTypeVars().empty())
                throw DumletSemaException(f->GetToken(), "ASYNC_ENTRY: expected exactly one async Task main()");
            asyncRoot = f->asyncSpan;
        }
        if (f->GetName() == "da_v1" || f->GetName() == "da_submit_increment" ||
            (f->GetName() == "nextFrame" && params.empty()) ||
            ((f->GetName() == "waitAnimation" || f->GetName() == "waitKey" || f->GetName() == "submitIncrement") &&
             params.size() == 1 && params[0]->GetType()->IsIntTy()) ||
            (f->GetName() == "delay" && params.size() == 1 && params[0]->GetType()->IsIntTy()))
            conflict(f);
    }
    if (!asyncRoot) throw DumletSemaException(first, "ASYNC_ENTRY: missing async Task main()");
    for (std::string name : {"delay", "nextFrame", "waitKey", "waitAnimation", "submitIncrement"}) {
        bool event = name == "waitKey" || name == "waitAnimation";
        auto* ret = new TypeNode(TaskOf(event ? GetIntTy() : GetVoidTy()));
        ret->SetToken(first);
        auto* builtin = new GenericFunctionDecl(ret, name);
        builtin->SetToken(first);
        builtin->set_source_file(first.Filename());
        builtin->SetIntrinsic(true);
        if (name != "nextFrame") {
            auto* arg = new VarDecl(new TypeNode(GetIntTy()), "ms", nullptr);
            arg->SetToken(first);
            builtin->AddParam(arg);
        }
        AddGenericFuncDecl(builtin);
    }
}
