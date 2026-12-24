#include "stdafx.h"

#include "Scope.h"
#include "ValueEvaluator.h"

using namespace dumlet;

//== VarDecl ==================================================================

dumlet::Decl::Decl()
{
	mother_class_ = nullptr;

	modifier_ = ModifierOpt{};

	typenode_ = nullptr;

	refcount_ = 0;
}

dumlet::Decl::~Decl()
{
	if (detached_) return;
	if (typenode_)
		delete typenode_;
}

void dumlet::Decl::set_source_file(std::string source_file)
{
	source_file_ = source_file;
}

std::string dumlet::Decl::source_file()
{
	return source_file_;
}

void dumlet::Decl::SetMotherClass(ClassDecl* parent) { mother_class_ = parent; }
ClassDecl* dumlet::Decl::GetMotherClass() { return mother_class_; }

void dumlet::Decl::SetModifier(ModifierOpt modifier) { modifier_ = modifier; }
//bool dumlet::Decl::IsPublic() { return modifier_.public_; }
//bool dumlet::Decl::IsProtected() { return modifier_.protected_; }
bool dumlet::Decl::IsConst() { return modifier_.const_; }
//bool dumlet::Decl::IsStatic() { return modifier_.static_; }
bool dumlet::Decl::IsLocal()
{
	return modifier_.local_;
}


void dumlet::Decl::SetTypeNode(TypeNode* t)
{
	if (t)
		t->SetParentNode(this);
	if (typenode_)
		delete typenode_;
	typenode_ = t;
}

TypeNode* dumlet::Decl::GetTypeNode() 
{ 
	return typenode_; 
}

void dumlet::Decl::ClearTypeNode()
{
	typenode_ = nullptr;
}

void dumlet::Decl::SetType(Type* type)
{
	if (typenode_)
		typenode_->SetType(type);
	else
	{
		SetTypeNode(new TypeNode(type));
	}

	if (type->IsFunctionTy())
	{
		FunctionType* fty = static_cast<FunctionType*>(type);
		if (GetNodeKind() == EAstNodeKind::eFunctionDecl)
			fty->AddFunctionDecl(static_cast<FunctionDecl*>(this));
	}
}


Type* dumlet::Decl::GetType()
{
	if (!typenode_)
		return nullptr;

	return typenode_->GetType();
}


std::string dumlet::Decl::GetName() 
{ 
	return name_; 
}

void dumlet::Decl::SetName(std::string n) 
{ 
	name_ = n; 
}

void dumlet::Decl::Refered()
{
	refcount_++;
}


//== VarDecl ==================================================================

VarDecl::VarDecl(TypeNode* type, std::string name, ExprNode* init)
{
	// 공통
	kind_ = EAstNodeKind::eVarDecl;
	name_ = name;

	if (type)
		type->SetParentNode(this);
	typenode_ = type;
	
	if (init)
		init->SetParentNode(this);
	initializer_ = init;
	
	is_param_ = false;

	value_count_ = -1;

	is_captured_ = false;
	is_captured_class_ = false;
}

dumlet::VarDecl::~VarDecl()
{
	if (detached_) return;
	if (initializer_)
		delete initializer_;
}

void dumlet::VarDecl::SetInitializer(ExprNode* init) 
{ 
	// initializer_ 의 부모 노드는 AssignNode 에서 설정한다.
	initializer_ = init; 
}

ExprNode* dumlet::VarDecl::GetInitializer() 
{ 
	return initializer_; 
}

void dumlet::VarDecl::SetParam(bool is_param)
{
	is_param_ = is_param;
}

bool dumlet::VarDecl::IsParam()
{
	return is_param_;
}

void dumlet::VarDecl::SetValueCount(int count)
{
	value_count_ = count;
}

int dumlet::VarDecl::GetValueCount()
{
	return value_count_;
}

std::string dumlet::VarDecl::GetValueCountStr()
{
	if (value_count_ < 0)
		return std::string();

	return std::to_string(value_count_);
}

AssignNode* dumlet::VarDecl::TakeInitializer()
{
	if (!GetInitializer())
		return nullptr;

	ExprNode* rhs = GetInitializer();
	VariableNode* lhs = new VariableNode(GetName());
	lhs->SetToken(GetToken());
	AssignNode* an = new AssignNode(lhs, rhs);
	hadInitializer = true;
	an->declarationInitializer = true;
	an->SetToken(rhs->GetToken());
	SetInitializer(nullptr);

	return an;
}

std::string VarDecl::toString()
{
	std::ostringstream o;
	//o << "[VarDecl] ";
	/*if (modifier_.public_)
		o << "public ";
	if (modifier_.protected_)
		o << "protected ";
	if (modifier_.static_)
		o << "static ";*/

	if (modifier_.const_)
		o << "const ";
	if (modifier_.local_)
		o << "local ";


	o << typenode_->GetType()->GetName() << " ";

	o << GetName();

	if (initializer_)
		o << "=" << initializer_->toString();

	return o.str();
}

ASTNode* dumlet::VarDecl::Clone()
{
	VarDecl* cloned_vd = new VarDecl(*this);
	cloned_vd->ClearTypeNode(); // 원본 typenode 가 보존될 수 있게 typenode_ 를 nullptr 로 클리어

	if (typenode_)
		cloned_vd->SetTypeNode(static_cast<TypeNode*>(typenode_->Clone()));

	if (initializer_)
		cloned_vd->SetInitializer(static_cast<ExprNode*>(initializer_->Clone()));

	cloned_vd->SetIsCaptured(false);
	cloned_vd->GetRefNodes().clear();
	return cloned_vd;
}

void dumlet::VarDecl::SetIsCaptured(bool is_captured)
{
	is_captured_ = is_captured;
}

bool dumlet::VarDecl::IsCaptured()
{
	return is_captured_;
}

void dumlet::VarDecl::AddRefNode(LHSNode* node)
{
	// 중복확인이 insert
	/*auto it = std::find_if(ref_nodes_.begin(), ref_nodes_.end(), 
		[&](LHSNode* input) -> bool
		{
			if (input == node)
				return true;
			false;
		});
	if (it == ref_nodes_.end())
		ref_nodes_.push_back(node);*/
	ref_nodes_.push_back(node);
}

std::vector<LHSNode*>& dumlet::VarDecl::GetRefNodes()
{
	return ref_nodes_;
}

void dumlet::VarDecl::SetIsCapturedClass(bool v)
{
	is_captured_class_ = v;
}

bool dumlet::VarDecl::IsCapturedClass()
{
	return is_captured_class_;
}



//== FunctionDecl =============================================================

FunctionDecl::FunctionDecl(TypeNode* retty, std::string name)
{
	// 공통
	kind_ = EAstNodeKind::eFunctionDecl;
	name_ = name;
	typenode_ = nullptr;

	if (retty)
		retty->SetParentNode(this);
	retty_node_ = retty;
	body_ = nullptr;

	local_scope_ = nullptr;

	interface_method_ = nullptr;
}

dumlet::FunctionDecl::~FunctionDecl()
{
	if (detached_) return;
	delete retty_node_;

	for (auto p : params_)
		delete p;

	delete body_;
}

void FunctionDecl::SetReturnTypeNode(TypeNode* retty) 
{ 
	if (retty)
		retty->SetParentNode(this);
	retty_node_ = retty; 
}

TypeNode* FunctionDecl::GetReturnTypeNode() 
{ 
	return retty_node_; 
}

Type* dumlet::FunctionDecl::GetReturnType()
{
	return retty_node_->GetType();
}

void FunctionDecl::AddParam(VarDecl* vd) 
{
	if (!vd)
		return;

	vd->SetParentNode(this);
	vd->SetParam(true); // 함수의 파라메터임을 명시
	params_.push_back(vd); 
}

void dumlet::FunctionDecl::SetParams(std::vector<VarDecl*>& params)
{
	if (!params_.empty())
		params_.clear();

	for (auto param : params)
	{
		AddParam(param);
	}
}

std::vector<VarDecl*>& FunctionDecl::GetParams() 
{ 
	return params_; 
}

void dumlet::FunctionDecl::ClearParams()
{
	params_.clear();
}

void FunctionDecl::SetBody(BlockNode* body) 
{ 
	if (body)
		body->SetParentNode(this);
	body_ = body; 
}

BlockNode* FunctionDecl::GetBody() 
{ 
	return body_; 
}

void dumlet::FunctionDecl::PushFrontStmt(StmtNode* sn)
{
	if (body_)
		body_->PushFrontStmt(sn);
}

Type* FunctionDecl::BodyResult()
{
    auto* type = GetReturnType();
    return IsAsync() && type->IsTaskTy() ? type->taskResult : type;
}

void FunctionDecl::SetCtor(bool ctor)
{
	ctor_ = ctor;
}
bool FunctionDecl::IsCtor()
{
	return ctor_;
}

bool dumlet::FunctionDecl::IsDefaultCtor()
{
	// 기본 생성자는 parameter 가 없는 생성자이다.
	if (ctor_ && (params_.empty() || params_[0]->GetName() == "this"))
		return true;

	return false;
}

void FunctionDecl::SetDtor(bool dtor)
{
	dtor_ = dtor;
}
bool FunctionDecl::IsDtor()
{
	return dtor_;
}

void dumlet::FunctionDecl::SetIntrinsic(bool intrinsic)
{
	intrinsic_ = intrinsic;
}

bool dumlet::FunctionDecl::IsIntrinsic()
{
	return intrinsic_;
}

void dumlet::FunctionDecl::SetInteface(bool i)
{
	interface_ = i;
}

bool dumlet::FunctionDecl::IsInterface()
{
	return interface_;
}

void FunctionDecl::SetScope(Scope* s) 
{ 
	local_scope_ = s; 
}

Scope* FunctionDecl::GetScope() 
{ 
	return local_scope_; 
}

void dumlet::FunctionDecl::SetInterfaceMethod(FunctionDecl* fd)
{
	interface_method_ = fd;
}

FunctionDecl* dumlet::FunctionDecl::GetInterfaceMethod()
{
	return interface_method_;
}



bool dumlet::FunctionDecl::IsInterfaceImplemented()
{
	// interface 함수 선언이 아니면서, interface 함수 선언이 연결되어 있으면 
	// interface 구현체로 본다.
	return !interface_ && interface_method_;
}

FunctionType* FunctionDecl::BuildFunctionTy()
{
	std::vector<Type*> paramtys;
	for (auto param : params_)
		paramtys.push_back(param->GetType());

	FunctionType* fty = nullptr;
	/*
	if (typenode_)
	{
		if (!typenode_->GetType()->IsFunctionTy())
			assert(0 && "invalid function type");
		fty = static_cast<FunctionType*>(typenode_->GetType());
		
		fty->SetReturnTy(retty_node_->GetType());
		fty->SetParamTys(paramtys);
		fty->SetName(fty->GenName());
	}
	else
	{
		fty = new FunctionType(
			retty_node_->GetType(), // return type
			paramtys // parameters
			);
		typenode_ = new TypeNode(fty);
		typenode_->SetParentNode(this);
		fty->SetName(fty->GenName());
	}
	*/

	fty = new FunctionType(retty_node_->GetType(), paramtys );
	fty->GenName();

	return fty;
}

std::string dumlet::FunctionDecl::GetMangledName()
{
	if (mangled_name_.empty())
		GenMangledName();

	return mangled_name_;
}

std::string dumlet::FunctionDecl::GetMethodName()
{
	if (mother_class_)
		return mother_class_->GetName() + "." + GetMangledName();

	return mangled_name_;
}

void dumlet::FunctionDecl::SetThisPtr(ClassType* cty)
{
	if (!mother_class_)
		return;
	// params_ 가 vector 이므로 맨 앞에 this 를 넣기 위하여 한번 뒤집어서 push_back() 후 다시 뒤집음
	if (params_.size() > 1)
		std::reverse(params_.begin(), params_.end());
	VarDecl* thisvd = new VarDecl(new TypeNode(cty), "this", nullptr);
	thisvd->SetMotherClass(mother_class_);
	params_.push_back(thisvd);
	if (params_.size() > 1)
		std::reverse(params_.begin(), params_.end());
}

void dumlet::FunctionDecl::SetDefaultCtorCall(std::string name)
{
	if (!IsCtor())
	{
		assert(0 && "consturctor only");
		return;
	}
	if (!body_)
	{
		assert(0 && "needs function body");
		return;
	}

	VariableNode* vn = new VariableNode(name);
	vn->SetFuncCall(true);
	FuncCallNode* fc = new FuncCallNode(vn, new ExprListNode(ExprListNode::EExprListNodeKind::eArguments));
	body_->PushFrontStmt(new ExprStmtNode(fc));
}

void dumlet::FunctionDecl::SetDefaultDtorCall(std::string name)
{
	if (!IsDtor())
	{
		assert(0 && "destructor only");
		return;
	}

	VariableNode* vn = new VariableNode(name);
	FuncCallNode* fc = new FuncCallNode(vn, new ExprListNode(ExprListNode::EExprListNodeKind::eArguments));
	body_->PushFrontStmt(new ExprStmtNode(fc));
}

std::string FunctionDecl::toString()
{
	std::ostringstream o;

	/*if (modifier_.public_)
		o << "public ";
	if (modifier_.protected_)
		o << "protected ";
	if (modifier_.static_)
		o << "static ";*/
	o << INDENT_PRINT();

	if (modifier_.const_)
		o << "const ";
	if (modifier_.local_)
		o << "local ";

	if (ctor_)
		o << name_;
	else if (dtor_)
		o << "~" << name_.substr(0, name_.length() - 5); // .dtor 빼고 출력
	else
		o << retty_node_->GetType()->toString() << " " << name_;
	
	o << "(" << VecToCommaStr(params_) << ")";

	if (body_)
	{
		o << "\n";
		o << body_->toString() << "\n";
	}
	else
		o << ";\n";

	return o.str();
}

ASTNode* dumlet::FunctionDecl::Clone()
{
	FunctionDecl* cloned_fd = new FunctionDecl(*this);
	cloned_fd->ClearParams();

	if (typenode_)
		cloned_fd->SetTypeNode(static_cast<TypeNode*>(typenode_->Clone()));

	if (retty_node_)
		cloned_fd->SetReturnTypeNode(static_cast<TypeNode*>(retty_node_->Clone()));

	for (auto param : params_)
	{
		cloned_fd->AddParam(static_cast<VarDecl*>(param->Clone()));
	}

	if (body_)
		cloned_fd->SetBody(static_cast<BlockNode*>(body_->Clone()));

	return cloned_fd;
}

namespace
{
	// Keep overload signatures injective. In particular, a class called i is
	// distinct from int, enum names matter, and (A, BC) differs from (AB, C).
	std::string OperatorTypeCode(Type* ty)
	{
		if (ty->IsIntTy()) return "i";
		if (ty->IsBoolTy()) return "b";
		if (ty->IsFloatTy()) return "f";
		if (ty->IsStringTy()) return "s";
		if (ty->IsTaskTy()) return GetShortTypeName(ty);
	if (ty->IsReflectionTy()) return "t";
		if (ty->IsVoidTy()) return "v";
		if (ty->IsArrayTy())
		{
			auto* array = static_cast<ArrayType*>(ty);
			return "a" + std::to_string(array->GetDimension()) + OperatorTypeCode(array->GetOriginTy());
		}
		const auto name = ty->IsGenericTy() ? static_cast<GenericType*>(ty)->GetGenericName() : ty->GetName();
		return (ty->IsEnumTy() ? "e" : "c") + std::to_string(name.size()) + name;
	}

	bool MangleOperator(const std::string& name, Type* result, const std::vector<VarDecl*>& params,
		std::string& symbol)
	{
		if (name.compare(0, 8, "operator") != 0) return false;
		// The reserved word followed by '.' cannot collide with ordinary
		// functions or methods. Keep the original spelling in the source AST.
		static const std::pair<const char*, const char*> codes[] = {
			{"+", "add"}, {"-", "sub"}, {"*", "mul"}, {"/", "div"},
			{"&&", "land"}, {"||", "lor"}, {"==", "eq"}, {"!=", "ne"}, {"[]", "index"},
			{"+=", "adda"}, {"-=", "suba"}, {"*=", "mula"}, {"/=", "diva"},
			{"&", "and"}, {"|", "or"}, {"^", "xor"}, {"~", "not"}, {"<<", "shl"}, {">>", "shr"},
			{"&=", "anda"}, {"|=", "ora"}, {"^=", "xora"}, {"<<=", "shla"}, {">>=", "shra"}
		};
		const auto end = name.find('.', 8);
		const auto spelling = name.substr(8, end - 8);
		for (const auto& code : codes)
		{
			if (spelling != code.first) continue;
			symbol = std::string("operator.") + code.second;
			if (end != std::string::npos) symbol += name.substr(end); // Instantiation suffix
			symbol += "." + OperatorTypeCode(result);
			for (auto* param : params)
				if (param->GetName() != "this") symbol += OperatorTypeCode(param->GetType());
			return true;
		}
		return false;
	}
}

void dumlet::FunctionDecl::GenMangledName()
{
	/*
	* 이름 mangling 형식
	name.ReturntypeParam1typeParam2type
	ex)
	class AA {
		void hello(BB param) {}
	}
	=>
	Function Name : hello.vBB
	Method Name : AA.hello.vBB
	*/
	if (MangleOperator(GetName(), retty_node_->GetType(), params_, mangled_name_)) return;
	mangled_name_ = GetName();
	mangled_name_ += "." + GetMangledTypeName(retty_node_->GetType());
	for (auto param : params_)
	{
		// 참고 : 함수의 overriding을 위한 이름비교를 위해 this 는 빼고 mangling 한다.
		if (param->GetName() != "this")
			mangled_name_ += GetMangledTypeName(param->GetType());
	}
}

std::string dumlet::FunctionDecl::GetMangledTypeName(Type* ty)
{
	if (ty->IsBoolTy())
		return "b";
	if (ty->IsIntTy())
		return "i";
	if (ty->IsFloatTy())
		return "f";
	if (ty->IsStringTy())
		return "s";
	if (ty->IsTaskTy()) return GetShortTypeName(ty);
	if (ty->IsReflectionTy())
		return "t";
	if (ty->IsVoidTy())
		return "v";
	if (ty->IsClassTy())
		return ty->GetName();
	if (ty->IsArrayTy())
	{
		std::string aty_name;
		ArrayType* aty = static_cast<ArrayType*>(ty);
		aty_name = GetMangledTypeName(aty->GetOriginTy());
		aty_name += aty->GetDimension();
		return aty_name;
	}
	if (ty->IsEnumTy())
		return "e";
	if (ty->IsObjectTy())
		return "o";
	
	assert(0 && "invalid type to mangle name");
	return std::string();
}
//== GenericFunctionDecl ================================================================
dumlet::GenericFunctionDecl::GenericFunctionDecl()
{
	// 공통
	kind_ = EAstNodeKind::eGenericFunctionDecl;
	name_ = "";
	typenode_ = nullptr;

	retty_node_ = nullptr;
	body_ = nullptr;
}

dumlet::GenericFunctionDecl::GenericFunctionDecl(TypeNode* retty, std::string name)
{
	// 공통
	kind_ = EAstNodeKind::eGenericFunctionDecl;
	name_ = name;
	typenode_ = nullptr;

	retty_node_ = retty;
	body_ = nullptr;
}

dumlet::GenericFunctionDecl::~GenericFunctionDecl()
{
	if (detached_) return;
	for (auto p : generic_type_params_)
		delete p;

	delete retty_node_;

	for (auto p : params_)
		delete p;

	delete body_;
}

void dumlet::GenericFunctionDecl::AddGenericTypeParam(GenericType* type_var)
{
	generic_type_params_.push_back(type_var);
}

std::vector<GenericType*>& dumlet::GenericFunctionDecl::GetGenericTypeParams()
{
	return generic_type_params_;
}

void dumlet::GenericFunctionDecl::SetReturnTypeNode(TypeNode* retty)
{
	retty_node_ = retty;
}

TypeNode* dumlet::GenericFunctionDecl::GetReturnTypeNode()
{
	return retty_node_;
}

void dumlet::GenericFunctionDecl::AddParam(VarDecl* vd)
{
	params_.push_back(vd);
}

std::vector<VarDecl*>& dumlet::GenericFunctionDecl::GetParams()
{
	return params_;
}

std::vector<Type*> dumlet::GenericFunctionDecl::GetParamTypes()
{
	std::vector<Type*> generic_param_tys;

	for (auto param : params_)
	{
		generic_param_tys.push_back(param->GetType());
	}

	return generic_param_tys;
}

void dumlet::GenericFunctionDecl::SetBody(BlockNode* body)
{
	body_ = body;
}

BlockNode* dumlet::GenericFunctionDecl::GetBody()
{
	return body_;
}

void dumlet::GenericFunctionDecl::SetCtor(bool ctor)
{
	ctor_ = ctor;
}

void dumlet::GenericFunctionDecl::SetDtor(bool dtor)
{
	dtor_ = dtor;
}

bool dumlet::GenericFunctionDecl::IsDtor()
{
	return dtor_;
}

void dumlet::GenericFunctionDecl::SetIntrinsic(bool intrinsic)
{
	intrinsic_ = intrinsic;
}

void dumlet::GenericFunctionDecl::SetInteface(bool i)
{
	interface_ = i;
}

std::string dumlet::GenericFunctionDecl::GetMangledName()
{
	if (mangled_name_.empty())
		GenMangledName();

	return mangled_name_;
}

void dumlet::GenericFunctionDecl::GenMangledName()
{
	/*
	* 이름 mangling 형식
	name.ReturntypeParam1typeParam2type
	ex)
		class AA {
			void hello(BB param) {}
		}
	------------------------------------
		Function Name : hello.vBB
		Method Name : AA.hello.vBB
	*/
	if (MangleOperator(GetName(), retty_node_->GetType(), params_, mangled_name_)) return;
	mangled_name_ = GetName();
	mangled_name_ += "." + GetMangledTypeName(retty_node_->GetType());
	for (auto param : params_)
	{
		// 참고 : 함수의 overriding을 위한 이름비교를 위해 this 는 빼고 mangling 한다.
		if (param->GetName() != "this")
			mangled_name_ += GetMangledTypeName(param->GetType());
	}
}

std::string dumlet::GenericFunctionDecl::GetMangledTypeName(Type* ty)
{
	if (ty->IsBoolTy())
		return "b";
	if (ty->IsIntTy())
		return "i";
	if (ty->IsFloatTy())
		return "f";
	if (ty->IsStringTy())
		return "s";
	if (ty->IsTaskTy()) return GetShortTypeName(ty);
	if (ty->IsReflectionTy())
		return "t";
	if (ty->IsVoidTy())
		return "v";
	if (ty->IsClassTy())
		return ty->GetName();
	if (ty->IsArrayTy())
	{
		std::string aty_name;
		ArrayType* aty = static_cast<ArrayType*>(ty);
		aty_name = GetMangledTypeName(aty->GetOriginTy());
		aty_name += aty->GetDimension();
		return aty_name;
	}
	if (ty->IsEnumTy())
		return "e";
	if (ty->IsObjectTy())
		return "o";
	if (ty->IsGenericTy())
	{
		return static_cast<GenericType*>(ty)->GetGenericName();
	}

	assert(0 && "invalid type to mangle name");
	return std::string();
}

FunctionDecl* dumlet::GenericFunctionDecl::Convert()
{
	// GenericFunctionDecl 의 내용을 공유하는 FunctionDecl 생성
	FunctionDecl* fd = new FunctionDecl(GetReturnTypeNode(), GetName());
	fd->SetToken(this->GetToken());
	fd->set_source_file(this->source_file());

	for (auto param : params_)
	{
		fd->AddParam(param);
	}

	fd->SetBody(GetBody());

	fd->kernel = kernel;
		fd->asyncSpan = asyncSpan;
	fd->SetCtor(ctor_);
	fd->SetDtor(dtor_);
	fd->SetIntrinsic(intrinsic_);
	fd->SetInteface(interface_);

	return fd;
}

FunctionDecl* dumlet::GenericFunctionDecl::CloneToFunctionDecl()
{
	FunctionDecl* cloned_fd = new FunctionDecl(nullptr, GetName());
	cloned_fd->SetToken(this->GetToken());
	cloned_fd->set_source_file(this->source_file());

	if (GetReturnTypeNode())
		cloned_fd->SetReturnTypeNode(static_cast<TypeNode*>(GetReturnTypeNode()->Clone()));

	for (auto param : params_)
	{
		cloned_fd->AddParam(static_cast<VarDecl*>(param->Clone()));
	}

	if (GetBody())
		cloned_fd->SetBody(static_cast<BlockNode*>(GetBody()->Clone()));

	cloned_fd->kernel = kernel;
		cloned_fd->asyncSpan = asyncSpan;
	cloned_fd->SetCtor(ctor_);
	cloned_fd->SetDtor(dtor_);
	cloned_fd->SetIntrinsic(intrinsic_);
	cloned_fd->SetInteface(interface_);

	return cloned_fd;
}

std::string dumlet::GenericFunctionDecl::toString()
{
	// TODO : GenericFunctionDecl::toString() 작성하기
	assert(0 && "not implemented yet");
	return std::string();
}

ASTNode* dumlet::GenericFunctionDecl::Clone()
{
	GenericFunctionDecl* cloned_gfd = new GenericFunctionDecl(nullptr, GetName());
	cloned_gfd->SetToken(this->GetToken());
	cloned_gfd->set_source_file(this->source_file());

	if (GetReturnTypeNode())
		cloned_gfd->SetReturnTypeNode(static_cast<TypeNode*>(GetReturnTypeNode()->Clone()));

	for (auto type_param : generic_type_params_)
	{
		cloned_gfd->AddGenericTypeParam(type_param->Clone());
	}

	for (auto param : params_)
	{
		cloned_gfd->AddParam(static_cast<VarDecl*>(param->Clone()));
	}

	if (GetBody())
		cloned_gfd->SetBody(static_cast<BlockNode*>(GetBody()->Clone()));

	cloned_gfd->kernel = kernel;
		cloned_gfd->asyncSpan = asyncSpan;
	cloned_gfd->SetCtor(ctor_);
	cloned_gfd->SetDtor(dtor_);
	cloned_gfd->SetIntrinsic(intrinsic_);
	cloned_gfd->SetInteface(interface_);
	return cloned_gfd;
}

//== EnumDecl ================================================================
dumlet::EnumDecl::EnumDecl()
{
	kind_ = EAstNodeKind::eEnumDecl;
	typenode_ = nullptr;
}

dumlet::EnumDecl::EnumDecl(std::string name)
{
	kind_ = EAstNodeKind::eEnumDecl;
	name_ = name;
	typenode_ = nullptr;
}

dumlet::EnumDecl::~EnumDecl()
{
	if (detached_) return;
	for (auto i : items_)
		delete i;
}

void dumlet::EnumDecl::AddEnum(std::string key)
{
	EnumConstantNode* ecn = new EnumConstantNode(key, new IntegerLiteralNode(start_num_++));
	ecn->SetParentNode(this);
	items_.push_back(ecn);
}

void dumlet::EnumDecl::AddEnum(std::string key, int num)
{
	EnumConstantNode* ecn = new EnumConstantNode(key, new IntegerLiteralNode(num));
	ecn->SetParentNode(this);
	items_.push_back(ecn);
	start_num_ = num + 1;
}

void dumlet::EnumDecl::AddEnum(EnumConstantNode* en)
{
	if (!en)
		return;

	en->SetParentNode(this);
	if (en->GetValue() == nullptr)
	{
		en->SetValue(new IntegerLiteralNode(start_num_++));
	}
	else
	{
		int val = -1;
		ValueEvaluator ve;
		if (ve.EvaluateInt(en->GetValue(), val) == EResult::eSuccess)
			start_num_ = val + 1;
		else
			throw DumletException(source_file_, en->GetToken(), "구문 오류 : enum 값 할당문에 허용되지 않은 연산이 있습니다.");
	}
	items_.push_back(en);
}

ExprNode* dumlet::EnumDecl::GetEnumValue(std::string key)
{
	for (auto i : items_)
		if (i->GetKey() == key)
			return i->GetValue();
	return nullptr;
}

EnumConstantNode* dumlet::EnumDecl::GetEnum(std::string key)
{
	for (auto i : items_)
		if (i->GetKey() == key)
			return i;
	return nullptr;
}

std::vector<EnumConstantNode*>& dumlet::EnumDecl::GetEnums()
{
	return items_;
}

void dumlet::EnumDecl::ClearEnums()
{
	items_.clear();
}

std::string dumlet::EnumDecl::toString()
{
	std::ostringstream o;

	o << "enum " << name_ << "\n";
	o << INDENT_PRINT() << "{" << "\n";
	INDENT_PUSH();

	for (auto i : items_)
	{
		o << INDENT_PRINT() << i->toString();
		if (i != items_[items_.size() - 1])
			o << "," << "\n";
	}
	
	INDENT_POP();
	o << INDENT_PRINT() << "};";

	return o.str();
}

ASTNode* dumlet::EnumDecl::Clone()
{
	EnumDecl* cloned_ed = new EnumDecl(*this);
	cloned_ed->ClearEnums();

	if (typenode_)
		cloned_ed->SetTypeNode(static_cast<TypeNode*>(typenode_->Clone()));

	for (auto item : items_)
	{
		cloned_ed->AddEnum(static_cast<EnumConstantNode*>(item->Clone()));
	}

	return cloned_ed;
}

//== ClassDecl ================================================================
dumlet::ClassDecl::ClassDecl()
{
	kind_ = EAstNodeKind::eClassDecl;
	typenode_ = nullptr;

	base_class_ = nullptr;
	local_scope_ = nullptr;
	is_interface_ = false;
}

dumlet::ClassDecl::ClassDecl(std::string name)
{
	kind_ = EAstNodeKind::eClassDecl;
	name_ = name;

	typenode_ = nullptr;

	base_class_ = nullptr;
	local_scope_ = nullptr;
	is_interface_ = false;
}

dumlet::ClassDecl::~ClassDecl()
{
	if (detached_) return;
	for (auto f : fields_)
		delete f;

	for (auto m : methods_)
		delete m;
}

void dumlet::ClassDecl::SetBaseClass(ClassDecl* base_class)
{
	base_class_ = base_class;
}

ClassDecl* dumlet::ClassDecl::GetBaseClass()
{
	return base_class_;
}

bool dumlet::ClassDecl::IsBaseClassOf(ClassDecl* cd)
{
	ClassDecl* cur_base_cd = GetBaseClass();
	for (; cur_base_cd; cur_base_cd = cur_base_cd->GetBaseClass())
	{
		if (cur_base_cd == cd)
			return true;
	}

	return false;
}

void dumlet::ClassDecl::AddInterface(ClassDecl* d)
{
	if (!d)
		return;

	interfaces_.push_back(d);
}

std::vector<ClassDecl*>& dumlet::ClassDecl::GetInterfaces()
{
	return interfaces_;
}

void dumlet::ClassDecl::AddInterfaceVtableOffset(int offset)
{
	interface_vtable_offsets_.push_back(offset);
}

std::vector<int>& dumlet::ClassDecl::GetInterfaceVtableOffsets()
{
	return interface_vtable_offsets_;
}

void dumlet::ClassDecl::AddVtableFuncNames(std::string func_name)
{
	vtable_func_names_.push_back(func_name);
}

std::vector<std::string>& dumlet::ClassDecl::GetVtableFuncNames()
{
	return vtable_func_names_;
}

void dumlet::ClassDecl::SetIsInterface(bool b)
{
	is_interface_ = b;
}

bool dumlet::ClassDecl::IsInterface()
{
	return is_interface_;
}

std::vector<FunctionDecl*> dumlet::ClassDecl::GetInterfaceMethods(ClassDecl* cd)
{
	std::vector<ClassDecl* > interfaces;
	std::vector<FunctionDecl*> interface_methods; // interface methods

	if (cd)
		interfaces = cd->GetInterfaces();
	else
		interfaces = interfaces_;

	// interface 순회
	for (auto ifce : interfaces)
	{
		std::vector<FunctionDecl*> tmp;
		// interface 의 기본 interface 순회
		tmp = GetInterfaceMethods(ifce);
		// vector 에 method 입력
		interface_methods.insert(interface_methods.end(), tmp.begin(), tmp.end());

		tmp.clear();
		tmp = ifce->GetOwnMethods();
		interface_methods.insert(interface_methods.end(), tmp.begin(), tmp.end());

	}
	return interface_methods;
}

int dumlet::ClassDecl::GetInterfaceIndex(ClassDecl* interface_cd)
{
	for(int i = 0; i < interfaces_.size(); i++)
	{
		if (interfaces_[i] == interface_cd)
			return i;
	}

	return -1;
}

void dumlet::ClassDecl::ClearInterfaces()
{
	interfaces_.clear();
}

void dumlet::ClassDecl::SetOwnFields(std::vector<VarDecl*>& fields) 
{ 
	for (auto field : fields)
	{
		if (field)
		{
			field->SetParentNode(this);
			field->SetMotherClass(this);
		}
	}
	fields_ = fields; 
}
void dumlet::ClassDecl::AddField(VarDecl* field) 
{
	if (!field)
		return;

	field->SetParentNode(this);
	field->SetMotherClass(this);
	fields_.push_back(field); 
}
std::vector<VarDecl*>& dumlet::ClassDecl::GetOwnFields()
{
	return fields_;
}
std::vector<VarDecl*> dumlet::ClassDecl::GetAllFields() 
{
	std::vector<VarDecl*> all_fields;
	if (GetBaseClass())
		all_fields = GetBaseClass()->GetAllFields();

	all_fields.reserve(all_fields.size() + fields_.size());
	std::copy(fields_.begin(), fields_.end(), std::back_inserter(all_fields));

	return all_fields;
}

int dumlet::ClassDecl::GetFieldOffset(std::string name)
{
	int offset = 0;

	if (GetBaseClass())
		offset = GetBaseClass()->GetClassOffset();
	
	for (auto f : fields_)
	{
		if (f->GetName() != name)
			//offset += f->GetType()->GetSize();
			offset += POINTER_SIZE;
		else
			return offset;
	}
	return -1;
}

VarDecl* dumlet::ClassDecl::GetField(std::string name)
{
	// base class 를 포함한 Field 검색
	for (auto f : fields_)
	{
		if (f->GetName() == name)
			return f;
	}
	
	if (GetBaseClass())
		return GetBaseClass()->GetField(name);

	return nullptr;
}

int dumlet::ClassDecl::GetClassOffset()
{
	int offset = 0;
	
	if (GetBaseClass())
		offset = GetBaseClass()->GetClassOffset();

	for (auto f : fields_)
	{
		if (f->GetType()->IsClassTy() ||
			f->GetType()->IsArrayTy() ||
			f->GetType()->IsStringTy())
			offset += POINTER_SIZE;
		else
			offset += 4;
	}
	return offset;
}

void dumlet::ClassDecl::ClearFields()
{
	fields_.clear();
}

void dumlet::ClassDecl::AddMethod(FunctionDecl* method)
{
	if (!method)
		return;

	method->SetParentNode(this);
	method->SetMotherClass(this);
	methods_.push_back(method);
}

void dumlet::ClassDecl::AddFrontMethod(FunctionDecl* method)
{
	if (!method)
		return;

	method->SetParentNode(this);
	method->SetMotherClass(this);

	std::reverse(methods_.begin(), methods_.end());
	methods_.push_back(method);
	std::reverse(methods_.begin(), methods_.end());
}

void dumlet::ClassDecl::SetOwnMethods(std::vector<FunctionDecl*>& methods) 
{ 
	for (auto method : methods)
	{
		if (method)
		{
			method->SetParentNode(this);
			method->SetMotherClass(this);
		}
	}
	methods_ = methods; 
}

std::vector<FunctionDecl*>& dumlet::ClassDecl::GetOwnMethods()
{
	return methods_;
}

std::vector<FunctionDecl*> dumlet::ClassDecl::GetAllMethods() 
{
	std::vector<FunctionDecl*> all_methods;
	if (GetBaseClass())
		all_methods = GetBaseClass()->GetAllMethods();

	all_methods.reserve(all_methods.size() + methods_.size());
	std::copy(methods_.begin(), methods_.end(), std::back_inserter(all_methods));

	return all_methods;
}

std::vector<FunctionDecl*> dumlet::ClassDecl::GetVtableMethods()
{
	// #1610 ClassDecl 에 상속을 고려한 멤버함수의 순서 정렬 반환 기능 추가
	std::vector<FunctionDecl*> vtable_methods;
	if (GetBaseClass())
		vtable_methods = GetBaseClass()->GetVtableMethods();

	// 1. 부모 class 의 함수목록중에서 이름이 동일한 함수가 있으면, 그 자리를 자식 class 의 함수로 대체.
	// 2. 이름이 동일한 함수가 없으면, vtable_method 뒤에 추가
	for (auto method : methods_)
	{
		bool updated = false;
		for (int i = 0; i != vtable_methods.size(); i++)
		{
			if (vtable_methods[i]->GetMangledName() == method->GetMangledName())
			{
				vtable_methods[i] = method;
				updated = true;
				break;
			}
		}
		if (!updated)
			vtable_methods.push_back(method);
	}

	/*
	vtable 의 첫번째 함수는 항상 본체 클래스의 소멸자로 설정한다.
	이렇게 해야 delete 명령어에서 소멸자를 호출시 부모 클래스의 변수 참조를 통해서
	소멸자를 호출해도 본체 클래스의 소멸자가 자동으로 호출되게 된다.
	*/
	vtable_methods[0] = methods_[0];

	return vtable_methods;
}

FunctionDecl* dumlet::ClassDecl::FindMethod(std::string method_name)
{
	// base class 를 포함한 Method 검색
	for (auto f : methods_)
	{
		if (f->GetName() == method_name)
			return f;
	}

	if (GetBaseClass())
		return GetBaseClass()->FindMethod(method_name);

	return nullptr;
}

FunctionDecl* dumlet::ClassDecl::FindMethodWithMangledName(std::string mangled_method_name)
{
	// base class 를 포함한 Method 검색
	for (auto f : methods_)
	{
		if (f->GetMangledName() == mangled_method_name)
			return f;
	}

	if (GetBaseClass())
		return GetBaseClass()->FindMethodWithMangledName(mangled_method_name);

	return nullptr;
}

int dumlet::ClassDecl::GetMethodIndex(std::string mangled_method_name)
{
	auto methods = GetVtableMethods();
	for (int i = 0; i < methods.size(); i++)
	{
		if (methods[i]->GetMangledName() == mangled_method_name)
			return i;
	}

	return -1;
}

int dumlet::ClassDecl::GetLastDtorIndexInVtable()
{
	int last_dtor_idx = -1;
	auto methods = GetVtableMethods();
	for (int i = 0; i < methods.size(); i++)
	{
		if (methods[i]->IsDtor())
			last_dtor_idx = i;
	}
	return last_dtor_idx;
}

FunctionDecl* dumlet::ClassDecl::GetInterfaceImplementedMethod(FunctionDecl* interface_method)
{
	// class method 에서 interface 구현체 검색
	FunctionDecl* result_fd = nullptr;
	ClassDecl* cur_cd = this;

	for (;cur_cd; cur_cd = cur_cd->GetBaseClass())
	{
		result_fd = FindInterfaceImplementedMethod(interface_method, cur_cd);
		if (result_fd)
			break;
	}

	return result_fd;
}

void dumlet::ClassDecl::ClearMethods()
{
	methods_.clear();
}

FunctionDecl* dumlet::ClassDecl::GetDtor()
{
	for (auto m : methods_) 
	{
		if (m->IsDtor())
			return m;
	}
	return nullptr;
}

void dumlet::ClassDecl::AddGenericMethod(GenericFunctionDecl* gm)
{
	if (!gm)
		return;

	gm->SetParentNode(this);
	gm->SetMotherClass(this);
	generic_methods_.push_back(gm);
}

std::vector<GenericFunctionDecl*>& dumlet::ClassDecl::GetOwnGenericMethods()
{
	return generic_methods_;
}

void ClassDecl::SetScope(Scope* s) { local_scope_ = s; }
Scope* ClassDecl::GetScope() { return local_scope_; }

std::string dumlet::ClassDecl::toString()
{
	std::ostringstream o;

	if (is_interface_)
		o << "interface " << name_;
	else
		o << "class " << name_;

	// extends
	if (base_class_)
		o << " extends " << base_class_->GetName();

	// implements
	if (!interfaces_.empty())
	{
		std::string ty_list = VecToCommaName(interfaces_);

		if (is_interface_)
			o << " extends " << ty_list;
		else
			o << " implements " << ty_list;
	}

	o << INDENT_PRINT() << "\n{" << "\n";
	INDENT_PUSH();

	for (auto field : fields_)
	{
		o << INDENT_PRINT() << field->toString() << ";" << "\n";
	}

	for (auto method : methods_)
	{
		o << method->toString() << "\n";
	}

	INDENT_POP();
	o << INDENT_PRINT() << "};\n";

	return o.str();
}

ASTNode* dumlet::ClassDecl::Clone()
{
	ClassDecl* new_cd = new ClassDecl(*this);
	new_cd->ClearInterfaces();
	new_cd->ClearFields();
	new_cd->ClearMethods();

	if (typenode_)
		new_cd->SetTypeNode(static_cast<TypeNode*>(typenode_->Clone()));

	for (auto field : fields_)
	{
		new_cd->AddField(static_cast<VarDecl*>(field->Clone()));
	}

	for (auto method : methods_)
	{
		new_cd->AddMethod(static_cast<FunctionDecl*>(method->Clone()));
	}

	return new_cd;
}

FunctionDecl* dumlet::ClassDecl::FindInterfaceImplementedMethod(FunctionDecl* interface_method, ClassDecl* cd)
{
	FunctionDecl* result_fd = nullptr;
	ClassDecl* cur_cd = cd;

	if (!cur_cd)
		return nullptr;

	// 1. 현재 class 에 인자로 받은 함수의 구현체가 있는지 검색
	std::vector<FunctionDecl*>& own_methods = cur_cd->GetOwnMethods();
	for (auto method : own_methods)
	{
		// 동등성 비교 : function name, return type, param type (this 빼고) 이 같으면 동등으로 인정
		if (method->GetName() != interface_method->GetName())
			continue;

		if (*(method->GetReturnTypeNode()) != *(interface_method->GetReturnTypeNode()))
			continue;

		std::vector<VarDecl* >& mparams = method->GetParams();
		std::vector<VarDecl* >& iparams = interface_method->GetParams();
		if (mparams.size() != iparams.size())
			continue;
		bool passed = true;
		for (int i = 0; i < mparams.size(); i++)
		{
			// this 는 비교하지 않음
			if (mparams[i]->GetName() == "this")
				continue;
			if (mparams[i]->GetType() != iparams[i]->GetType())
				passed = false;
		}
		if (!passed)
			continue;

		result_fd = method;
		break;
	}

	return result_fd;
}

//== GenericClassDecl =========================================================
dumlet::GenericClassDecl::GenericClassDecl()
{
	kind_ = EAstNodeKind::eGenericClassDecl;
	typenode_ = nullptr;

	generic_base_class_type_ = nullptr;

	is_interface_ = false;
}

dumlet::GenericClassDecl::GenericClassDecl(std::string name)
{
	kind_ = EAstNodeKind::eGenericClassDecl;
	name_ = name;

	typenode_ = nullptr;

	generic_base_class_type_ = nullptr;
	//local_scope_ = nullptr;
	//is_interface_ = false;
}

dumlet::GenericClassDecl::~GenericClassDecl()
{
	if (detached_) return;
	for (auto p : generic_type_params_)
		delete p;

	for (auto f : fields_)
		delete f;

	for (auto m : methods_)
		delete m;
}

void dumlet::GenericClassDecl::AddGenericTypeParam(GenericType* type_var)
{
	if (!type_var)
		return;

	generic_type_params_.push_back(type_var);
}

std::vector<GenericType*>& dumlet::GenericClassDecl::GetGenericTypeParams()
{
	return generic_type_params_;
}

GenericType* dumlet::GenericClassDecl::FindGenericTypeParam(std::string type_var_name)
{
	auto it = std::find_if(generic_type_params_.begin(), generic_type_params_.end(),
		[&](GenericType* input) -> bool
		{
			return input->GetName() == type_var_name;
		});

	if (it != generic_type_params_.end())
		return (*it);

	return nullptr;
}

void dumlet::GenericClassDecl::SetBaseClassTy(GenericType* base_type)
{
	generic_base_class_type_ = base_type;
}

GenericType* dumlet::GenericClassDecl::GetBaseClassTy()
{
	return generic_base_class_type_;
}

void dumlet::GenericClassDecl::AddInterfaceTy(GenericType* interface_type)
{
	if (!interface_type)
		return;

	generic_interface_types_.push_back(interface_type);
}

std::vector<GenericType*>& dumlet::GenericClassDecl::GetInterfaceTys()
{
	return generic_interface_types_;
}

void dumlet::GenericClassDecl::SetIsInterface(bool b)
{
	is_interface_ = b;
}

bool dumlet::GenericClassDecl::IsInterface()
{
	return is_interface_;
}

void dumlet::GenericClassDecl::AddField(VarDecl* field)
{
	if (!field)
		return;

	fields_.push_back(field);
}

std::vector<VarDecl*>& dumlet::GenericClassDecl::GetOwnFields()
{
	return fields_;
}

void dumlet::GenericClassDecl::ClearField()
{
	fields_.clear();
}

void dumlet::GenericClassDecl::AddMethod(GenericFunctionDecl* method)
{
	if (!method)
		return;

	methods_.push_back(method);
}

void dumlet::GenericClassDecl::AddFrontMethod(GenericFunctionDecl* method)
{
	if (!method)
		return;

	std::reverse(methods_.begin(), methods_.end());
	methods_.push_back(method);
	std::reverse(methods_.begin(), methods_.end());
}

std::vector<GenericFunctionDecl*>& dumlet::GenericClassDecl::GetOwnMethods()
{
	return methods_;
}

void dumlet::GenericClassDecl::ClearMethod()
{
	methods_.clear();
}

ClassDecl* dumlet::GenericClassDecl::CloneToClassDecl()
{
	ClassDecl* cloned_cd = new ClassDecl(GetName());
	cloned_cd->SetToken(GetToken());
	cloned_cd->set_source_file(source_file());

	for (auto field : fields_)
		cloned_cd->AddField(static_cast<VarDecl*>(field->Clone()));
	
	/*
	GenericClassDecl 는 generic function, none generic function 구분없이
	모두 methods_ 에 저장하고 있기 때문에 ClassDecl 생성시 구분하여 저장한다.
	*/
	for (auto method : methods_)
	{
		if (method->GetGenericTypeParams().empty())
		{
			FunctionDecl* fd = static_cast<FunctionDecl*>(method->CloneToFunctionDecl());
			cloned_cd->AddMethod(fd);
		}
		else
		{
			cloned_cd->AddGenericMethod(static_cast<GenericFunctionDecl*>(method->Clone()));
		}
	}

	cloned_cd->SetIsInterface(IsInterface());

	return cloned_cd;
}

ClassDecl* dumlet::GenericClassDecl::ConvertToClassDecl()
{
	ClassDecl* converted_cd = new ClassDecl(GetName());
	converted_cd->set_source_file(source_file());

	for (auto field : fields_)
	{
		converted_cd->AddField(field);
	}

	for (auto method : methods_)
	{
		if (method->GetGenericTypeParams().empty())
		{
			FunctionDecl* fd = method->Convert();
			converted_cd->AddMethod(fd);
		}
		else
		{
			converted_cd->AddGenericMethod(method);
		}
	}

	converted_cd->SetIsInterface(IsInterface());
	return converted_cd;
}

std::string dumlet::GenericClassDecl::toString()
{
	// TODO : GenericClassDecl::toString() 완료하기
	assert(0 && "not implemented yet");
	return std::string();
}



//== DeclListNode =============================================================

dumlet::DeclListNode::DeclListNode(EDeclListNodeKind list_kind, std::vector<Decl*> items)
{
	kind_ = EAstNodeKind::eDeclListNode;
	list_kind_ = list_kind;

	for (auto item : items)
	{
		if (item)
			item->SetParentNode(this);
	}
	items_ = items;
}

void dumlet::DeclListNode::AddDecl(Decl* item) 
{
	if (!item)
		return;

	item->SetParentNode(this);
	items_.push_back(item); 
}
void dumlet::DeclListNode::SetDecls(std::vector<Decl*> items) 
{
	for (auto item : items)
	{
		if (item)
			item->SetParentNode(this);
	}
	items_ = items; 
}

bool dumlet::DeclListNode::IsEmpty() { return items_.empty(); }

int dumlet::DeclListNode::Size() { return items_.size(); }

Decl* dumlet::DeclListNode::operator[](int index) { return items_[index]; }

std::string dumlet::DeclListNode::toString()
{
	std::ostringstream o;

	switch (list_kind_)
	{
	case EDeclListNodeKind::eVarDecls:
		for (auto item : items_)
		{
			o << item->toString();
		}
		break;

	case EDeclListNodeKind::eParameters:
		o << VecToCommaStr(items_);
		break;
	}

	return o.str();
}


