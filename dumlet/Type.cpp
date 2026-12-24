#include "stdafx.h"
#include "frontend/AstLifetime.h"


using namespace dumlet;

//== Type =================================================================
dumlet::Type::Type()
{
	name_ = "none";
	size_ = -1;
	kind_ = ETypeKind::eNone;

	generic_origin_ty_ = nullptr;
	AstLifetime::add(this);
}

Type::Type(const Type& other) : Type() { *this = other; }

dumlet::Type::~Type()
{
	AstLifetime::remove(this);
	if (detached_) return;
	if (generic_origin_ty_)
		delete generic_origin_ty_;
}

ETypeKind dumlet::Type::GetKind() { return kind_; }
void dumlet::Type::SetKind(ETypeKind kind) { kind_ = kind; }

void dumlet::Type::SetName(std::string name) {	name_ = name;}
std::string dumlet::Type::GetName() { 	return name_; }

std::string dumlet::Type::ReflectionName()
{
    if (auto* a = dynamic_cast<ArrayType*>(this))
        return a->GetBaseTy()->ReflectionName() + "[]";
    if (auto* c = dynamic_cast<ClassType*>(this))
        return c->specializationName.empty() ? name_ : c->specializationName;
    if (IsObjectTy()) return "object";
    return name_;
}

int dumlet::Type::GetSize() { 	return size_; }
void dumlet::Type::SetSize(int size) { 	size_ = size; }

void dumlet::Type::SetGenericOriginTy(Type* ty)
{
	if (ty->GetKind() != ETypeKind::eGenericType)
		assert(0 && "invalid generic type");

	generic_origin_ty_ = ty;
}

Type* dumlet::Type::GetGenericOriginTy()
{
	return generic_origin_ty_;
}

bool dumlet::Type::IsVoidTy() const
{ 
	if (kind_ != ETypeKind::ePrimitiveType || name_ != "void")
		return false;
	return true;
}

bool dumlet::Type::IsBoolTy() const
{
	if (kind_ != ETypeKind::ePrimitiveType || name_ != "bool")
		return false;
	return true;
}

bool dumlet::Type::IsIntTy() const
{
	if (kind_ != ETypeKind::ePrimitiveType || name_ != "int")
		return false;
	return true;
}

bool dumlet::Type::IsFloatTy() const
{
	if (kind_ != ETypeKind::ePrimitiveType || name_ != "float")
		return false;
	return true;
}

bool dumlet::Type::IsStringTy() const
{
	if (kind_ != ETypeKind::ePrimitiveType || name_ != "string")
		return false;
	return true;
}

bool dumlet::Type::IsReflectionTy() const
{
	return kind_ == ETypeKind::ePrimitiveType && name_ == "type";
}

bool dumlet::Type::IsPrimitiveTy() const
{
	// TODO : string 을 계속 primitive type 놔둬야 할까? Class type 으로 분류하는게 맞는것 같은데...
	return IsTaskTy() || IsVoidTy() || IsBoolTy() || IsIntTy() || IsFloatTy() || IsStringTy() || IsReflectionTy();
}

bool dumlet::Type::IsObjectTy() const
{
	return IsArrayTy() || IsClassTy() ||
		kind_ == ETypeKind::eObjectType;
}

bool dumlet::Type::IsArrayTy() const
{
	return kind_ == ETypeKind::eArrayType;
}

bool dumlet::Type::IsClassTy() const
{ 
	return kind_ == ETypeKind::eClassType;
}

bool dumlet::Type::IsEnumTy() const
{
	return kind_ == ETypeKind::eEnumType;
}

bool dumlet::Type::IsFunctionTy() const
{ 
	return kind_ == ETypeKind::eFunctionType;
}

bool dumlet::Type::IsClosureTy() const
{
	if (name_.find("Closure.") != std::string::npos ||
		name_.find("ClosureBase.") != std::string::npos)
		return true;

	return false;
}

bool dumlet::Type::IsGenericTy() const
{
	return kind_ == ETypeKind::eGenericType;
}

std::string dumlet::Type::toString()
{
	std::ostringstream o;

	switch (kind_)
	{
	case ETypeKind::ePrimitiveType:
		return ((PrimitiveType*)this)->toString();

	case ETypeKind::eObjectType:
		return ((ObjectType*)this)->toString();

	case ETypeKind::eClassType:
		return ((ClassType*)this)->toString();

	case ETypeKind::eEnumType:
		return ((EnumType*)this)->toString();

	case ETypeKind::eArrayType:
		return ((ArrayType*)this)->toString();

	case ETypeKind::eFunctionType:
		return ((FunctionType*)this)->toString();

	default:
		o << "undefined type";
	}

	return o.str();
}

bool Type::operator==(const Type& other) const
{
	// 타입비교
	if (kind_ != other.kind_)
		return false;

	switch (kind_)
	{
	case ETypeKind::ePrimitiveType:
		return *((PrimitiveType*)this) == *((PrimitiveType*)&other);

	case ETypeKind::eArrayType:
		return *((ArrayType*)this) == *((ArrayType*)&other);

	case ETypeKind::eFunctionType:
		return *((FunctionType*)this) == *((FunctionType*)&other);

	case ETypeKind::eClassType:
		return *((ClassType*)this) == *((ClassType*)&other);

	case ETypeKind::eEnumType:
		return *((EnumType*)this) == *((EnumType*)&other);

	case ETypeKind::eObjectType:
		return *((ObjectType*)this) == *((ObjectType*)&other);
	}

	return false;
}

bool dumlet::Type::operator!=(const Type& other) const
{
	return !(*this == other);
}


//== PrimitiveType =================================================================
PrimitiveType::PrimitiveType(std::string name, int size)
{
	name_ = name;
	size_ = size;
	kind_ = ETypeKind::ePrimitiveType;
}

std::string dumlet::PrimitiveType::toString()
{
	std::ostringstream o;
	o << name_;
	return o.str();
}

bool dumlet::PrimitiveType::operator==(const PrimitiveType& other) const
{
	// 타입비교
	if (name_ != other.name_)
		return false;

	return true;
}


//== ObjectType =================================================================
dumlet::ObjectType::ObjectType()
{
	name_ = "object.";
	size_ = 0;
	kind_ = ETypeKind::eObjectType;
}

bool dumlet::ObjectType::operator==(const ObjectType& other) const
{
	// object 끼리 비교시 
	// 1. 이름이 같으면 true
	if (name_ == other.name_)
		return true;

	// 2. 한쪽 이름이 object 일 때, 상대편도 object type 이면 true
	if (name_ == "object." && other.IsObjectTy())
		return true;
	if (IsObjectTy() && other.name_ == "object.")
		return true;

	return false;
}

std::string dumlet::ObjectType::toString()
{
	std::ostringstream o;
	o << "object";
	return o.str();
}

//== ArrayType =================================================================
dumlet::ArrayType::ArrayType(Type* basety, int length)
{
	kind_ = ETypeKind::eArrayType;

	length_ = length;
	basety_ = basety;
	
	length_expr_ = nullptr;
	
	UpdateSizeAndName();
}

void dumlet::ArrayType::SetBaseTy(Type* basety)
{
	basety_ = basety;

	UpdateSizeAndName();
}

Type* dumlet::ArrayType::GetBaseTy() 
{ 
	return basety_; 
}

void dumlet::ArrayType::SetLength(int length)
{
	length_ = length;

	UpdateSizeAndName();
}

int dumlet::ArrayType::GetLength() 
{ 
	return length_; 
}

void dumlet::ArrayType::SetLengthExpr(ExprNode* length_expr)
{ 
	length_expr_ = length_expr; 
}

ExprNode* dumlet::ArrayType::GetLengthExpr() 
{ 
	return length_expr_; 
}

void dumlet::ArrayType::SetOriginTy(Type* type)
{
	if (!GetBaseTy())
	{
		SetBaseTy(type);
		return;
	}

	if (GetBaseTy()->GetKind() == ETypeKind::eArrayType)
	{
		((ArrayType*)GetBaseTy())->SetOriginTy(type);
	}
	else
	{
		// TODO : 이전에 있던 타입은 delete 해야 하는지 고민 하자.
		SetBaseTy(type);
	}
}

Type* dumlet::ArrayType::GetOriginTy()
{
	if (!GetBaseTy())
	{
		return nullptr;
	}

	if (GetBaseTy()->GetKind() == ETypeKind::eArrayType)
	{
		return ((ArrayType*)GetBaseTy())->GetOriginTy();
	}
	else
	{
		return GetBaseTy();
	}
}

int dumlet::ArrayType::GetDimension()
{
	int dim = 0;
	for (auto* array = this; array; array = dynamic_cast<ArrayType*>(array->GetBaseTy()))
		++dim;
	return dim;
}

int dumlet::ArrayType::GetStepSize(int dim)
{
	/*
	배열의 차원별 step size 를 계산 
		
	ex) int[2][3][4] a; 라면
		dim: 0  1  2  3
		dim 0 : 2 * 3 * 4 * sizeof(int)
		dim 1 : 3 * 4 * sizeof(int)
		dim 2 : 4 * sizeof(int)
		dim 3 : sizeof(int)
	*/

	int size = GetOriginTy()->GetSize();
	ArrayType* aty = this;
	for (int i = dim; i < GetDimension() ; i++)
	{
		size *= aty->GetLength();
		Type* ty = aty->GetBaseTy();
		if (ty->IsArrayTy())
			aty = static_cast<ArrayType*>(ty);
	}
	return size;
}

int dumlet::ArrayType::GetStep(int dim)
{
	int size = 1;
	ArrayType* aty = this;
	for (int i = dim; i < GetDimension(); i++)
	{
		size *= aty->GetLength();
		Type* ty = aty->GetBaseTy();
		if (ty->IsArrayTy())
			aty = static_cast<ArrayType*>(ty);
	}
	return size;
}

void dumlet::ArrayType::UpdateSizeAndName()
{
	std::ostringstream o;

	if (basety_ )
	{
		// ArrayType 이면 계속 재귀를 돌면서 깊이 들어감
		if (basety_->IsArrayTy())
			static_cast<ArrayType*>(basety_)->UpdateSizeAndName();

		// 여기서 부터는 ArrayType 아닌 진짜 base type
		size_ = basety_->GetSize() * length_;
		if (length_ > 0)
		{
			o << basety_->GetName() << "[" << length_ << "]";
			name_ = o.str();
		}
		else
		{
			if (length_expr_)
				o << basety_->GetName() << "[" << length_expr_->toString() << "(incomplete)" << "]";
			else
				o << basety_->GetName() << "[]";

			name_ = o.str();
		}
	}
}

bool dumlet::ArrayType::operator==(const ArrayType& other) const
{
	if (length_ != other.length_)
		return false;

	if (basety_ != other.basety_)
		return false;

	return true;
}

std::string dumlet::ArrayType::toString()
{
	std::ostringstream o;

	if (basety_)
	{
		if (length_ > 0)
			o << basety_->toString() << "[" << length_ << "]";
		else
		{
			if(length_expr_)
				o << basety_->toString() << "[" << length_expr_->toString() << "]";
			else
				o << basety_->toString() << "[]";
		}
	}
	else
	{
		if (length_ > 0)
			o << "(unknown type)" << "[" << length_ << "]";
		else
		{
			if (length_expr_)
				o << "(unknown type)" << "[" << length_expr_->toString() << "]";
			else
				o << "(unknown type)" << "[]";
		}
	}

	return o.str();
}

ArrayType* dumlet::ArrayType::CloneGenericTy()
{
	if (!GetOriginTy()->IsGenericTy())
		return nullptr;
	ArrayType* aty = this;

	GenericType* gty = static_cast<GenericType*>(GetOriginTy());
	GenericType* cloned_gty = gty->Clone();

	// 먼저 ArrayType 을 차원수만큼 생성
	ArrayType* cloned_arr = new ArrayType(cloned_gty, 0);
	for (int i = GetDimension(); i > 1; --i)
		cloned_arr = new ArrayType(cloned_arr, 0);

	// 원본 타입을 순회하면서 length 얻어서 설정함
	ArrayType* tmp_arr = cloned_arr;
	for (; aty; aty = dynamic_cast<ArrayType*>(aty->GetBaseTy()))
	{
		tmp_arr->SetLength(aty->GetLength());
		if (aty->GetLengthExpr())
			tmp_arr->SetLengthExpr(static_cast<ExprNode*>(aty->GetLengthExpr()->Clone()));
		if (tmp_arr->GetBaseTy()->IsArrayTy())
			tmp_arr = static_cast<ArrayType*>(tmp_arr->GetBaseTy());
	}

	return cloned_arr;
}



//== FunctionType =================================================================

dumlet::FunctionType::FunctionType()
{
	kind_ = ETypeKind::eFunctionType;
	size_ = 4;
	retty_ = nullptr;
}

FunctionType::FunctionType(Type* retty, std::vector<Type*>& params)
{
	kind_ = ETypeKind::eFunctionType;

	size_ = 4;

	retty_ = retty;
	paramtys_ = params;
}

void dumlet::FunctionType::SetReturnTy(Type* retty) { retty_ = retty; }
Type* dumlet::FunctionType::GetReturnTy() { return retty_; }

void dumlet::FunctionType::AddParamTy(Type* paramty)
{
	paramtys_.push_back(paramty);
}

void dumlet::FunctionType::SetParamTys(std::vector<Type*> paramtys)
{ 
	paramtys_ = paramtys; 
}

std::vector<Type*>& dumlet::FunctionType::GetParamTys() 
{ 
	return paramtys_; 
}

void dumlet::FunctionType::AddFunctionDecl(FunctionDecl* decl)
{
	decls_.push_back(decl);
}

std::vector<FunctionDecl*>& dumlet::FunctionType::GetFunctionDecls()
{
	return decls_;
}

std::string dumlet::FunctionType::GenName()
{
	/*
	FunctionType 이름 생성
	(부모클래스.this, 파라미터목록)->리턴타입
	(A.this, int, int)->void
	*/

	std::string name;
	
	name += "(";
	name += VecToCommaStr(paramtys_);
	name += ")";

	if (retty_)
		name += "->" + retty_->GetName();

	name_ = name;

	return name;
}

bool dumlet::FunctionType::operator==(const FunctionType& other) const
{
	// param 크기가 다르면 일단 실패
	if (paramtys_.size() != other.paramtys_.size())
		return false;

	for (auto this_itr = paramtys_.begin(), other_itr = other.paramtys_.begin();
		this_itr != paramtys_.end(); this_itr++, other_itr++)
	{
		if ((*this_itr) != (*other_itr))
			return false;
	}

	if (retty_ != other.retty_)
		return false;

	return true;
}

std::string dumlet::FunctionType::toString()
{
	std::ostringstream o;

	
	o << "(";

	o << VecToCommaStr(paramtys_);
	/*auto param_itr = paramtys_.begin();
	for (; param_itr != paramtys_.end();)
	{
		o << (*param_itr)->toString();
		param_itr++;
		if (param_itr != paramtys_.end())
			o << ",";
	}*/

	o << ")->" << retty_->toString();

	return o.str();
}

//== ClassType =================================================================
ClassType::ClassType(std::string name)
{
	kind_ = ETypeKind::eClassType;
	name_ = name;
	decl_ = nullptr;
	size_ = 4;
}

void dumlet::ClassType::SetClassDecl(ClassDecl* decl)
{
	decl_ = decl;
	CalcSize();
}

ClassDecl* dumlet::ClassType::GetClassDecl()
{
	return decl_;
}

ClassType* dumlet::ClassType::GetBaseClassTy() 
{ 
	if (!decl_)
		return nullptr;

	if (!decl_->GetBaseClass())
		return nullptr;

	if (!decl_->GetBaseClass()->GetType())
		return nullptr;

	return static_cast<ClassType*>(decl_->GetBaseClass()->GetType());
}

bool dumlet::ClassType::IsKindOfBaseClassTy(ClassType* cty)
{
	ClassType* bty = GetBaseClassTy();
	for (; bty; bty = bty->GetBaseClassTy())
	{
		if (bty == cty)
			return true;
	}
	return false;
}

bool dumlet::ClassType::IsKindOfInterfaceTy(ClassType* ity)
{
	std::vector<ClassType*> interface_tys = GetInterfaceTypes();
	for (auto interface_ty : interface_tys)
	{
		if (ity == interface_ty)
			return true;

		// interface 의 상속 class 까지 검색
		if (interface_ty->GetBaseClassTy() &&
			interface_ty->GetBaseClassTy()->IsKindOfBaseClassTy(ity))
			return true;
	}
	return false;
}

std::vector<ClassType*> dumlet::ClassType::GetInterfaceTypes()
{
	if (!decl_)
		return std::vector<ClassType*>();

	std::vector<ClassType*> interface_types;
	std::vector<ClassDecl*>& interface_cds = decl_->GetInterfaces();
	for (auto interface_cd : interface_cds)
	{
		if (interface_cd->GetType())
			interface_types.push_back(static_cast<ClassType*>(interface_cd->GetType()));
	}
	return interface_types;
}

std::vector<Type*> dumlet::ClassType::GetOwnFieldTys()
{
	if (!decl_)
		return std::vector<Type*>();
	
	std::vector<Type*> own_types;
	std::vector<VarDecl*>& own_vds = decl_->GetOwnFields();
	for (auto own_vd : own_vds)
	{
		own_types.push_back(own_vd->GetType());
	}
	return own_types;
}


std::vector<Type*> dumlet::ClassType::GetFieldTys()
{ 
	std::vector<Type*> all_fields;
	if (GetBaseClassTy())
		all_fields = GetBaseClassTy()->GetFieldTys();

	std::vector<Type*> own_fields = GetOwnFieldTys();
	all_fields.reserve(all_fields.size() + own_fields.size());
	std::copy(own_fields.begin(), own_fields.end(), std::back_inserter(all_fields));

	return all_fields;
}

bool dumlet::ClassType::HasMethods()
{
	if (!decl_)
		return false;

	std::vector<FunctionDecl*> all_fns = decl_->GetAllMethods();

	return !all_fns.empty();
}

void dumlet::ClassType::SetIsInterface(bool b)
{
	decl_->SetIsInterface(b);
}

bool dumlet::ClassType::IsInterface()
{
	return decl_->IsInterface();
}

bool ClassType::operator==(const ClassType& other) const
{
	if (name_ == other.name_)
		return true;

	return false;
}

std::string ClassType::toString()
{
	std::ostringstream o;

	if (GetBaseClassTy())
		o << GetBaseClassTy()->toString() << "::";
	o << name_;
	return o.str();
}

void dumlet::ClassType::CalcSize()
{
	size_ = decl_ ? decl_->GetAllFields().size() * POINTER_SIZE : 4;
}

// EnumType ===================================

dumlet::EnumType::EnumType(std::string name)
{
	kind_ = ETypeKind::eEnumType;
	name_ = name;
	size_ = 4;
	decl_ = nullptr;
}

// TODO : enum type 의 EnumDecl 설정
void dumlet::EnumType::set_decl(EnumDecl* decl)
{
	decl_ = decl;
}

EnumDecl* dumlet::EnumType::get_decl()
{
	return decl_;
}

bool dumlet::EnumType::operator==(const EnumType& other) const
{
	if (name_ == other.name_)
		return true;

	return false;
}

std::string dumlet::EnumType::toString()
{
	std::ostringstream o;
	o << name_;
	return o.str();
}

// GenericType ===================================

dumlet::GenericType::GenericType()
{
	kind_ = ETypeKind::eGenericType;
	name_ = "";
	size_ = 4;

	type_bound_ = nullptr;
}

dumlet::GenericType::GenericType(std::string type_var_name, Type* bound)
{
	kind_ = ETypeKind::eGenericType;
	name_ = type_var_name;
	size_ = 4;

	type_bound_ = bound;
}

dumlet::GenericType::~GenericType()
{
	if (detached_) return;
	if (type_bound_ && type_bound_->IsGenericTy())
		delete type_bound_;

	for (auto type_var : type_vars_)
	{
		if (type_var && type_var->IsGenericTy())
			delete type_var;
	}
}

void dumlet::GenericType::SetTypeBound(Type* type_bound)
{
	type_bound_ = type_bound;
}

Type* dumlet::GenericType::GetTypeBound()
{
	return type_bound_;
}

void dumlet::GenericType::AddTypeVar(Type* gtyvar)
{
	type_vars_.push_back(gtyvar);
}

void dumlet::GenericType::SetTypeVars(std::vector<Type*>& tyvars)
{
	type_vars_.assign(tyvars.begin(), tyvars.end());
}

std::vector<Type*>& dumlet::GenericType::GetTypeVars()
{
	return type_vars_;
}

std::string dumlet::GenericType::GetGenericName()
{
	return GetGenericNameImpl(name_, type_vars_);
}

bool dumlet::GenericType::operator==(const GenericType& other) const
{
	if (name_ == other.name_ &&
		type_vars_ == other.type_vars_)
		return true;

	return false;
}

std::string dumlet::GenericType::toString()
{
	std::ostringstream o;

	o << name_;
	if (!type_vars_.empty())
	{
		std::string tyvars = VecToCommaName(type_vars_);
		o << "<" << tyvars << ">";
	}

	return o.str();
}

GenericType* dumlet::GenericType::Clone()
{
	GenericType* cloned_gty = new GenericType();
	cloned_gty->SetName(name_);

	if (type_bound_)
	{
		if (type_bound_->IsGenericTy())
			cloned_gty->SetTypeBound(static_cast<GenericType*>(type_bound_)->Clone());
		else
			cloned_gty->SetTypeBound(type_bound_);
	}

	for (auto type_var : type_vars_)
	{
		if (type_var->IsGenericTy())
			cloned_gty->AddTypeVar(static_cast<GenericType*>(type_var)->Clone());
		else
			cloned_gty->AddTypeVar(type_var);
	}

	return cloned_gty;
}

std::string dumlet::GenericType::GetGenericNameImpl(std::string class_name, std::vector<Type*> type_var)
{
	/*
	generic class instantiation 이름 생성
	ex) AA<int, float> => AA.int_float_
	AA<BB<int>, float> => AA.BB.int__float_
	*/
	std::string new_class_name = class_name;

	if (!type_var.empty())
		new_class_name += ".";

	 
	// 기존
	for (auto type : type_var)
	{
		if (type->IsGenericTy())
		{
			GenericType* gty = static_cast<GenericType*>(type);
			new_class_name += GetGenericNameImpl(type->GetName(), gty->GetTypeVars()) + "_";
		}
		else if (type->IsArrayTy())
			new_class_name += GetShortTypeName(type) + "_";
		else
			new_class_name += type->GetName() + "_";
	}
	

	/*
	// 변경
	// generic class instantiation 이름 생성
	ex) AA<int, float> => AA.if_
	ex) AA<int, float, CC, float[]> => AA.ifcCCfr_
	
	for (auto type : type_var)
	{
		if (type->IsGenericTy())
		{
			GenericType* gty = static_cast<GenericType*>(type);
			new_class_name += GetGenericNameImpl(type->GetName(), gty->GetTypeVars());
		}
		else
			new_class_name += GetShortTypeName(type);
	}
	new_class_name += "_";
	*/

	return new_class_name;
}

bool dumlet::GenericType::IsTerminal() const
{
	return type_vars_.empty();
}

std::string dumlet::GetShortTypeName(Type* ty)
{
	if (ty->IsTaskTy()) return "q" + GetShortTypeName(ty->taskResult);
	if (ty->IsVoidTy())
		return std::string("v");
	else if (ty->IsBoolTy())
		return std::string("b");
	else if (ty->IsIntTy())
		return std::string("i");
	else if (ty->IsFloatTy())
		return std::string("f");
	else if (ty->IsStringTy())
		return std::string("s");
	else if (ty->IsReflectionTy())
		return std::string("t");
	else if (ty->IsArrayTy())
	{
		// Arrays also satisfy IsObjectTy(). Encode rank and element identity
		// before that check, never the dimensions of a particular instance.
		auto* array = static_cast<ArrayType*>(ty);
		auto* item = array->GetOriginTy();
		const auto name = item->IsGenericTy() ? static_cast<GenericType*>(item)->GetGenericName() : item->GetName();
		return ".a" + std::to_string(array->GetDimension()) + "_" + std::to_string(name.size()) + name;
	}
	else if (ty->IsObjectTy())
		return std::string("o");
	else if (ty->IsClassTy())
	{
		std::string cls_name("c");
		cls_name += ty->GetName();
		return cls_name;
	}
	else if (ty->IsGenericTy())
	{// class 가 아닌 generics type 은 있을수 없으므로 클래스로 취급한다.
		std::string gcls_name("c");
		GenericType* gty = static_cast<GenericType*>(ty);
		gcls_name += gty->GetGenericName();
		return gcls_name;
	}
	else
	{
		assert(0 && "invalid type");
	}

	return std::string();
}
