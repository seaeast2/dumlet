#include "stdafx.h"
#include "ASTContext.h"
#include "TypeEvaluator.h"

using namespace dumlet;


// GenericClassInstantiator ========================
dumlet::GenericsInstantiator::GenericsInstantiator(ASTContext* context)
{
	context_ = context;
	cur_err_token_ = nullptr;
	has_error_ = false;
}

bool dumlet::GenericsInstantiator::Instantiate()
{
	std::deque<FunctionDecl*> worklist_for_functions;
	
	// none type parameter generic 객체들의 실체화 단계 ============
	// Type parameter 가 없는 클래스들의 GenericClassDecl => ClassDecl 변환 수행
	for (auto gcd : context_->GetGenericClassDecls())
	{
		try
		{
			if (gcd->GetGenericTypeParams().empty())
			{
				ClassDecl* cd = ConvertNoneGenericClassDeclToClassDecl(gcd);

				// 변환된 ClassDecl 은 Instantiation 을 위해 worklist 에 추가
				worklist_for_classes_.push_back(cd);
			}
		}
		catch (DumletGenericsException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	// Type parameter 가 없는 전역 함수들의 GenericFunctionDecl => FunctionDecl 변환 수행
	std::vector<GenericFunctionDecl*> generic_funcs;
	for (auto gfd : context_->GetGenericFuncDecls())
	{
		if (gfd->GetGenericTypeParams().empty())
		{
			FunctionDecl* fd = gfd->Convert();
			worklist_for_functions.push_back(fd);
		}
		else
		{ // Type parameter 가 있는 진짜 generic 함수들만 추려냄
			generic_funcs.push_back(gfd);
		}
	}
	context_->GetGenericFuncDecls().clear();
	for (auto gfd : generic_funcs)
	{
		context_->AddGenericFuncDecl(gfd); // generic 함수 추가
	}


	// Instantiation 단계 ===========================================
	// 전역 변수의 instantiation 실행
	for (auto vd : context_->GetVarDecls())
	{
		try
		{
			vd->Accept(this);
		}
		catch (DumletGenericsException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	// 전역 함수의 instantiation 실행
	while (!worklist_for_functions.empty())
	{
		try
		{
			FunctionDecl* cur_fd = worklist_for_functions.front();
			worklist_for_functions.pop_front();
			cur_fd->Accept(this);
			context_->AddFuncDecl(cur_fd);
		}
		catch (DumletGenericsException& e)
		{
			e.Report();
			has_error_ = true;
		}

	}

	// work list 에 들어 있는 ClassDecl 의 instantiation 실행
	while (!worklist_for_classes_.empty())
	{
		try
		{
			ClassDecl* cur_cd = worklist_for_classes_.front();
			worklist_for_classes_.pop_front();
			cur_cd->Accept(this);
			context_->AddClassDecl(cur_cd);
		}
		catch (DumletGenericsException& e)
		{
			e.Report();
			has_error_ = true;
		}
	}

	return !has_error_;
}

FunctionDecl* dumlet::GenericsInstantiator::Instantiate(GenericFunctionDecl* gfd, std::vector<Type*>& type_arguments, SourceSpan use)
{
	cur_err_token_ = use;
	if (!gfd)
		assert(0 && "invalid GenericFunctionDecl.");

	FunctionDecl* instantiated_fd = nullptr;
	try
	{
		instantiated_fd = InstantiateGenericFunctionDecl(gfd, type_arguments);
		if (!instantiated_fd)
		{
			std::string err = "Generics 오류 : generic 함수의 실체화(instantiation)를 할 수 없습니다.";
			throw DumletGenericsException(gfd->source_file(), gfd->GetToken(),err);
		}
	}
	catch (DumletGenericsException& e)
	{
		e.Report();
		has_error_ = true;
		return nullptr;
	}

	// generic 함수명 설정
	instantiated_fd->SetName(GenInstantiatedFunctionName(gfd->GetName(), type_arguments));

	return instantiated_fd;
}

// Only mutate a private copy of a hierarchy or constraint pattern.
// ReplaceType consumes a bare type parameter, or substitutes its children.
Type* GenericsInstantiator::ResolvePattern(Type* pattern, TypeReplacer& substitutions)
{
	if (!pattern->IsGenericTy())
		return pattern;
	auto* copy = static_cast<GenericType*>(pattern)->Clone();
	if (auto* direct = substitutions.ReplaceType(copy))
		return direct;
	std::unique_ptr<GenericType> owner(copy);
	return InstantiateType(copy);
}

void GenericsInstantiator::CheckBounds(std::vector<GenericType*>& params,
	std::vector<Type*>& args, TypeReplacer& substitutions)
{
	for (size_t i = 0; i < params.size(); ++i)
	{
		auto* bound = params[i]->GetTypeBound();
		if (!bound)
			continue;
		auto* required = ResolvePattern(bound, substitutions);
		auto* actual = args[i];
		if (actual == required)
			continue;
		if (actual->IsClassTy() && required->IsClassTy())
		{
			auto* target = static_cast<ClassType*>(required);
			auto* cls = static_cast<ClassType*>(actual);
			if (cls->IsKindOfBaseClassTy(target))
				continue;
			if (target->IsInterface())
			{
				for (; cls && !cls->IsKindOfInterfaceTy(target); cls = cls->GetBaseClassTy()) {}
				if (cls)
					continue;
			}
		}
		throw DumletGenericsException(cur_err_token_, "Type " + actual->GetName() +
			" violates constraint " + params[i]->GetName() + " extends " + required->GetName());
	}
}

ClassDecl* dumlet::GenericsInstantiator::ConvertNoneGenericClassDeclToClassDecl(GenericClassDecl* gcd)
{
	if (!gcd)
		return nullptr;

	ClassType* cty = context_->FindClassType(gcd->GetName());
	if (cty)
		return cty->GetClassDecl();

	ClassDecl* new_cd = gcd->ConvertToClassDecl();
	cty = context_->GetClassTypeFromDecl(new_cd);
	context_->AddClassType(cty);

	TypeReplacer substitutions(context_);
	SetupClassDecl(new_cd, gcd, substitutions);

	SetThisPtrToClassDeclMethods(cty, new_cd); // ClassDecl 의 각 method 들에 this 포인터 설정
	return new_cd;
}

// TODO : SetupCtorDtor()를 ASTContext 로 옮기기
void dumlet::GenericsInstantiator::SetupCtorDtor(ClassDecl* in_cd)
{
	// 인터페이스에는 생성자/소멸자가 존재하지 않는다.
	if (in_cd->IsInterface())
		return;

	// #1598 class 에 암시적으로 생성자/소멸자 추가
	bool default_ctor = false, dtor = false;
	std::vector<FunctionDecl*>& ms = in_cd->GetOwnMethods();
	for (auto m : ms)
	{ // 생성자 조건에 합당한 함수를 생성자로 지정
		if (m->IsDefaultCtor())
			default_ctor = true;
		if (m->IsDtor())
			dtor = true;
	}
	if (!default_ctor)
	{ // 기본 생성자가 없으면 빈 생성자 추가
		FunctionDecl* ctor_fd = new FunctionDecl(new TypeNode(context_->GetVoidTy()), in_cd->GetName());
		ctor_fd->SetToken(in_cd->GetToken());
		ctor_fd->set_source_file(in_cd->source_file());
		ctor_fd->SetCtor(true);
		ctor_fd->implicitSpecialMember = true;
		ctor_fd->SetBody(new BlockNode());
		in_cd->AddMethod(ctor_fd);
	}

	// #1801 class 생성시 암시적으로 소멸자 생성
	if (!dtor)
	{ // 기본 소멸자가 없으면 빈 소멸자 추가
		FunctionDecl* dtor_fd = new FunctionDecl(new TypeNode(context_->GetVoidTy()), in_cd->GetName() + ".dtor");
		dtor_fd->SetToken(in_cd->GetToken());
		dtor_fd->set_source_file(in_cd->source_file());
		dtor_fd->SetDtor(true);
		dtor_fd->implicitSpecialMember = true;
		dtor_fd->SetBody(new BlockNode());
		in_cd->AddFrontMethod(dtor_fd);
	}

	// Array lists need an assignment context, just like local initializers.
	// Prepend in reverse declaration order. The base constructor is prepended
	// below, so it runs first. Each constructor needs an independent AST.
	auto& fields = in_cd->GetOwnFields();
	for (auto it = fields.rbegin(); it != fields.rend(); ++it)
	{
		auto* field = *it;
		auto* allocation = dynamic_cast<NewOpNode*>(field->GetInitializer());
		auto* list = allocation ? dynamic_cast<ExprListNode*>(allocation->GetInitExpr()) : nullptr;
		if (!list || list->GetExprListKind() != ExprListNode::EExprListNodeKind::eArrayInitializer)
			continue;

		bool first = true;
		for (auto* method : ms)
		{
			if (!method->IsCtor()) continue;
			auto* receiver = new VariableNode("this");
			receiver->SetToken(field->GetToken());
			auto* target = new MemberRefNode(receiver, field->GetName());
			target->SetToken(field->GetToken());
			auto* init = first ? allocation : static_cast<NewOpNode*>(allocation->Clone());
			first = false;
			auto* assign = new AssignNode(target, init);
			assign->declarationInitializer = true;
			assign->SetToken(init->GetToken());
			method->GetBody()->PushFrontStmt(new ExprStmtNode(assign));
		}
		field->hadInitializer = true;
		field->SetInitializer(nullptr);
	}

	// #1619 생성자/소멸자에 부모클래스의 생성자 소멸자 호출 추가
	if (in_cd->GetBaseClass())
	{
		std::vector<FunctionDecl*>& ms = in_cd->GetOwnMethods();
		for (auto m : ms)
		{
			if (m->IsCtor())
				m->SetDefaultCtorCall(in_cd->GetBaseClass()->GetName());
			if (m->IsDtor())
				m->SetDefaultDtorCall(in_cd->GetBaseClass()->GetName() + ".dtor");
		}
	}
}

void GenericsInstantiator::SetupClassDecl(ClassDecl* new_cd, GenericClassDecl* gcd,
	TypeReplacer& substitutions)
{
	new_cd->sourceDeclaration = gcd;
	auto resolve = [&](GenericType* pattern) {
		auto* type = ResolvePattern(pattern, substitutions);
		if (!type->IsClassTy())
			throw DumletGenericsException(gcd->GetToken(), "Expected a class or interface in hierarchy");
		auto* decl = static_cast<ClassType*>(type)->GetClassDecl();
		for (auto* base = decl; base; base = base->GetBaseClass())
			if (base == new_cd)
				throw DumletGenericsException(gcd->GetToken(), "Cyclic inheritance of " + gcd->GetName());
		return decl;
	};
	if (auto* base = gcd->GetBaseClassTy())
		new_cd->SetBaseClass(resolve(base));
	for (auto* iface : gcd->GetInterfaceTys())
		new_cd->AddInterface(resolve(iface));
	SetupCtorDtor(new_cd);
}

bool dumlet::GenericsInstantiator::IsTypeVar(GenericClassDecl* mother_gcd, GenericType* in_gtv)
{
	for (auto gtv : mother_gcd->GetGenericTypeParams())
	{
		if (gtv->GetName() == in_gtv->GetName())
			return true;
	}
	return false;
}

Type* dumlet::GenericsInstantiator::InstantiateType(GenericType* gty)
{
    if (context_->asyncRoot && gty->GetName() == "Task") {
        const auto& args = gty->GetTypeVars();
        if (args.empty()) return context_->TaskOf(context_->GetVoidTy());
        if (args.size() != 1 || args[0]->IsVoidTy() || args[0]->IsTaskTy() ||
            (args[0]->IsGenericTy() && args[0]->GetName() == "Task"))
            throw DumletGenericsException(cur_err_token_, "ASYNC_TYPE: invalid Task result");
        auto* type = args[0]->IsGenericTy() ? InstantiateType(static_cast<GenericType*>(args[0])) : args[0];
        return context_->TaskOf(type);
    }
	// 이미 instantiation 된 ClassType 이 있는지 검사
	Type* ty = context_->FindClassType(gty->GetGenericName());
	if (ty)
		return ty;

	// Enum 이 아닌지 검사
	ty = context_->FindEnumType(gty->GetGenericName());
	if (ty)
		return ty;

	// 재귀적으로 Type argument 를 instantiation 한다.
	// AA<AA<int, float>, float> bb; 와 같이 generic 타입안에 generic 타입이 내포된 경우를 처리한다.
	std::vector<Type*> type_args;
	for (auto type_arg : gty->GetTypeVars())
	{
		if (type_arg->IsGenericTy())
			type_args.push_back(InstantiateType(static_cast<GenericType*>(type_arg)));
		else
			type_args.push_back(type_arg);
	}

	// type instantiation 을 하기 위해 GenericClassDecl 검색
	GenericClassDecl* gcd = context_->FindGenericClassDecl(gty->GetName());
	if (!gcd)
	{
		if (gty->GetName() == "Type" && gty->GetTypeVars().empty())
			throw DumletGenericsException(cur_err_token_, "unknown type 'Type'; use 'type' for reflection");
		std::string err = "Generics 오류 : 타입 " + gty->GetName() + "의 정의를 찾을 수 없습니다.";
		throw DumletGenericsException(cur_err_token_, err);
	}

	// Resolve hierarchy dependencies before publishing the specialization.
	// Member references are processed later, after publication.
	if (!resolving_.insert(gcd).second)
		throw DumletGenericsException(cur_err_token_ ? cur_err_token_ : gcd->GetToken(),
			"Cyclic specialization of " + gcd->GetName());
	struct Resolution {
		std::set<GenericClassDecl*>& active;
		GenericClassDecl* decl;
		~Resolution() { active.erase(decl); }
	} resolution{ resolving_, gcd };
	TypeReplacer substitutions(context_);
	ClassDecl* instantiated_cd = InstantiateGenericClassDecl(gcd, type_args, substitutions);
	if (!instantiated_cd)
	{
		std::string err = "Generics 오류 : 일반 타입 " + gty->GetName() + "을 실체화(instantiation) 할 수 없습니다.";
		throw DumletGenericsException(cur_err_token_, err);
	}

	/*
	* generic 클래스 명 설정
		ex) AA<AA<int, float>, float> => AA.AA.int_float__float_
	*/
	instantiated_cd->SetName(gty->GetGenericName());

	SetupClassDecl(instantiated_cd, gcd, substitutions);

	// ASTContext 에 추가
	//context_->AddClassDecl(instantiated_cd);
	worklist_for_classes_.push_back(instantiated_cd);
	ClassType* new_cty = context_->GetClassTypeFromDecl(instantiated_cd);
    if (!type_args.empty()) {
        std::string readable = gcd->GetName() + "<";
        for (size_t i = 0; i < type_args.size(); ++i) {
            if (i) readable += ",";
            readable += type_args[i]->ReflectionName();
        }
        new_cty->specializationName = readable + ">";
    }
	context_->AddClassType(new_cty);

	SetThisPtrToClassDeclMethods(new_cty, instantiated_cd);

	return new_cty;
}

ClassDecl* dumlet::GenericsInstantiator::InstantiateGenericClassDecl(GenericClassDecl* gcd, std::vector<Type*>& type_args, TypeReplacer& substitutions)
{
	if (!gcd)
		assert(0 && "invalid GenericClassDecl.");

	// type_args 는 모두 실체화된 타입들만 들어와야 한다. GenericType 이 섞여 있으면 오류이다.
	for (auto type_arg : type_args)
	{
		if (type_arg->IsGenericTy())
		{
			std::string err = "Generics 오류 : generic 클래스 " + gcd->GetName() + "의 실체화 타입 인자에 generic 타입이 섞여 있습니다.";
			throw DumletGenericsException(cur_err_token_ ? cur_err_token_ : gcd->GetToken(), err);
		}
	}

	// GenericClassDecl 에서 Type parameter 목록을 얻는다.
	std::vector<GenericType*>& type_params = gcd->GetGenericTypeParams();
	if (type_params.size() != type_args.size())
	{
		std::string err = "Generics 오류 : 일반 타입 " + gcd->GetName() + "의 타입 파라미터와 타입 인자의 개수가 다릅니다. 실체화를 할 수 없습니다.";
		throw DumletGenericsException(cur_err_token_ ? cur_err_token_ : gcd->GetToken(), err);
	}

	substitutions.SetTypeParamsArgsPair(type_params, type_args);
	CheckBounds(type_params, type_args, substitutions);
	ClassDecl* cloned_cd = gcd->CloneToClassDecl();
	substitutions.Replace(cloned_cd);
	return cloned_cd;
}

FunctionDecl* dumlet::GenericsInstantiator::InstantiateGenericFunctionDecl(GenericFunctionDecl* gfd, std::vector<Type*>& type_args)
{
	// type_args 는 모두 실체화된 타입들만 들어와야 한다. GenericType 이 섞여 있으면 오류이다.
	for (auto type_arg : type_args)
	{
		if (type_arg->IsGenericTy())
		{
			std::string err = "Generics 오류 : generic 함수 " + gfd->GetName() + "() 의 실체화 타입 인자에 generic 타입이 섞여 있습니다.";
			throw DumletGenericsException(gfd->source_file(), gfd->GetToken(), err);
		}
	}

	// GenericFunctionDecl 에서 Type parameter 목록을 얻는다.
	std::vector<GenericType*>& type_params = gfd->GetGenericTypeParams();
	if (type_params.size() != type_args.size())
	{
		std::string err = "Generics 오류 : generic 함수 " + gfd->GetName() + "의 타입 파라미터와 타입 인자의 개수가 다릅니다. 실체화를 할 수 없습니다.";
		throw DumletGenericsException(gfd->source_file(), gfd->GetToken(), err);
	}

	// GenericFunctionDecl 에서 Clone() 으로 ClassDecl 생성
	FunctionDecl* cloned_fd = gfd->CloneToFunctionDecl();
	if (!cloned_fd)
		return nullptr;

	// 타입 대체기 실행
	TypeReplacer type_replacer(context_);
	type_replacer.SetTypeParamsArgsPair(type_params, type_args);
	CheckBounds(type_params, type_args, type_replacer);
	type_replacer.Replace(cloned_fd);

	return cloned_fd;
}

void dumlet::GenericsInstantiator::SetThisPtrToClassDeclMethods(ClassType* cty, ClassDecl* cd)
{
	if (cty == nullptr || cd == nullptr)
		return;

	std::vector<FunctionDecl*> methods = cd->GetOwnMethods();
	for (auto method : methods)
	{
		method->SetThisPtr(cty);
	}
}

std::string dumlet::GenericsInstantiator::GenInstantiatedFunctionName(std::string func_name, std::vector<Type*>& type_args)
{
	/*
	* 이름 변경 규칙은 class 와 동일함
	* 예)
	foo 를 int, float 으로 실체화
		=> foo.int_float_ 으로 변경
	*/
	std::string new_func_name = func_name;

	if (!type_args.empty())
		new_func_name += ".";

	// Operator specializations already use the backend's private symbol
	// mapping. Preserve their source names for overloads and debug metadata.
	const bool op = func_name.compare(0, 8, "operator") == 0 &&
		func_name.find_first_of("+-*/&|^~<>=![", 8) == 8;
	for (auto type : type_args)
		new_func_name += (!op && type->IsArrayTy() ? GetShortTypeName(type) : type->GetName()) + "_";

	return new_func_name;
}

std::any dumlet::GenericsInstantiator::Visit(VarDecl* node)
{
	if (node->GetTypeNode())
		Visit(node->GetTypeNode());

	if (node->GetInitializer())
		Visit(node->GetInitializer());
	return std::any();
}

std::any dumlet::GenericsInstantiator::Visit(FunctionDecl* node)
{
	if (node->GetReturnTypeNode())
		Visit(node->GetReturnTypeNode());

	// parameter 순회
	auto& params = node->GetParams();
	for (auto param : params)
	{
		if (param)
			Visit(param);
	}

	// body 순회
	if (node->GetBody())
		Visit(node->GetBody());
	return std::any();
}

std::any dumlet::GenericsInstantiator::Visit(ClassDecl* node)
{
	std::vector<VarDecl*>& fields = node->GetOwnFields();
	for (auto field : fields)
	{
		field->Accept(this);
	}

	std::vector<FunctionDecl*>& methods = node->GetOwnMethods();
	for (auto method : methods)
	{
		method->Accept(this);
	}
	return std::any();
}

std::any dumlet::GenericsInstantiator::Visit(TypeNode* node)
{
	cur_err_token_ = node->GetToken();
	// VarDecl 의 type 을 instantiation
	Type* var_ty = node->GetType();
	if (!var_ty)
		return std::any();

	if (var_ty->IsGenericTy())
	{
		GenericType* generic_var_ty = static_cast<GenericType*>(var_ty);
		// 현재 type 이 instantiation 되었는지 검사
		Type* instantiated_ty = InstantiateType(generic_var_ty); // 타입치환
		instantiated_ty->SetGenericOriginTy(generic_var_ty);
		node->SetType(instantiated_ty);
		//delete generic_var_ty;
	}
	else if (var_ty->IsArrayTy())
	{
		ArrayType* arrty = static_cast<ArrayType*>(var_ty);
		if (arrty->GetOriginTy()->IsGenericTy())
		{
			GenericType* generic_arr_ty = static_cast<GenericType*>(arrty->GetOriginTy());
			// 현재 type 이 instantiation 되었는지 검사
			Type* instantiated_ty = InstantiateType(generic_arr_ty); // 타입치환
			instantiated_ty->SetGenericOriginTy(generic_arr_ty);
			if (instantiated_ty->IsTaskTy())
                throw DumletGenericsException(cur_err_token_, "ASYNC_LIFETIME: Task arrays are not supported");
            arrty->SetOriginTy(instantiated_ty);
		}
	}
	else if (var_ty->IsFunctionTy())
	{
		FunctionType* fty = static_cast<FunctionType*>(var_ty);
		auto& paramtys = fty->GetParamTys();
		for (auto itr = paramtys.begin(); itr != paramtys.end(); itr++)
		{
			if ((*itr)->IsGenericTy())
			{
				GenericType* generic_var_ty = static_cast<GenericType*>((*itr));
				Type* instantiated_ty = InstantiateType(generic_var_ty); // 타입치환
				instantiated_ty->SetGenericOriginTy(generic_var_ty);
				(*itr) = instantiated_ty;
			}
		}

		if (fty->GetReturnTy()->IsGenericTy())
		{
			GenericType* generic_var_ty = static_cast<GenericType*>(fty->GetReturnTy());
			Type* instantiated_ty = InstantiateType(generic_var_ty); // 타입치환
			instantiated_ty->SetGenericOriginTy(generic_var_ty);
			fty->SetReturnTy(instantiated_ty);
		}
	}

	return std::any();
}


