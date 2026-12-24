#include "stdafx.h"
#include "ASTContext.h"

using namespace dumlet;

// TypeReplacer ======================
dumlet::TypeReplacer::TypeReplacer(ASTContext* context)
{
	context_ = context;
	is_in_generic_function_decl_ = false;
}

dumlet::TypeReplacer::~TypeReplacer()
{
}

void dumlet::TypeReplacer::SetTypeParamsArgsPair(std::vector<GenericType*>& type_params, std::vector<Type*>& type_args)
{
	for (int i = 0; i < type_params.size(); i++)
	{
		std::string param_name = type_params[i]->GetName();
		Type* type_arg = type_args[i];
		type_pairs_.insert(std::make_pair(param_name, type_arg));
	}
}

void dumlet::TypeReplacer::Replace(Decl* target)
{
	defer_class_types_ = target->GetNodeKind() == EAstNodeKind::eClassDecl;
	target->Accept(this);
}

Type* dumlet::TypeReplacer::ReplaceType(GenericType* param_ty)
{
	// 타입 파라미터가 단독으로 GenericType 을 형성 했을 때.
	auto it = type_pairs_.find(param_ty->GetName());
	if (it != type_pairs_.end() && param_ty->GetTypeVars().empty())
	{
		delete param_ty;
		return it->second;
	}
	
	for (auto ty_var_itr = param_ty->GetTypeVars().begin();
		ty_var_itr != param_ty->GetTypeVars().end(); ty_var_itr++)
	{
		if ((*ty_var_itr)->IsGenericTy())
		{
			GenericType* gty = static_cast<GenericType*>((*ty_var_itr));
			Type* replaced_ty = ReplaceType(gty);
			if (replaced_ty)
				(*ty_var_itr) = replaced_ty; // 타입 교환
		}
	}

	return nullptr;
}

bool dumlet::TypeReplacer::HasTypeParam(Type* ty)
{
	// 타입 내부에 타입 파라미터가 남아 있는지 검사. 있으면 오류
	auto it = type_pairs_.find(ty->GetName());
	if (it != type_pairs_.end())
	{
		return true;
	}

	if (!ty->IsGenericTy())
		return false;

	GenericType* gty = static_cast<GenericType*>(ty);

	bool res = false;
	for (auto param_ty_arg : gty->GetTypeVars())
	{
		if (param_ty_arg->IsGenericTy())
		{
			res |= HasTypeParam(static_cast<GenericType*>(param_ty_arg));
		}
	}

	return res;
}

Type* dumlet::TypeReplacer::ReplaceTypeImpl(GenericType* param_ty)
{
	/*
	* generics의 type 변수는 선언된 클래스에서 main 으로 사용될 수 없다.
	* 다만 다른 클래스의 type 변수로서 사용될 수는 있다.
	ex)
	class AA<T, S> {
		T<T, S> t1; // 오류
		T t2; // OK
		BB<T, S> b; // OK
		...
	*/
		
	auto it = type_pairs_.find(param_ty->GetName());
	if (it != type_pairs_.end() && !param_ty->GetTypeVars().empty())
	{
		std::string err = "Generics 오류 : 타입 파라미터 " + param_ty->GetName() + "의 사용이 잘못되었습니다. 타입 파라미터는 일반 타입으로 사용될 수 없습니다.";
		throw DumletGenericsException(nullptr, err);
	}

	Type* replaced_type = ReplaceType(param_ty);
	if (!replaced_type)
	{
		// A concrete named parameter (for example Mask in a generic
		// operator^(Mask, T)) is parsed as a GenericType too.
        if (context_->asyncRoot && param_ty->GetName() == "Task") {
            auto& args = param_ty->GetTypeVars();
            if (args.empty()) return context_->TaskOf(context_->GetVoidTy());
            if (args.size() != 1 || args.front()->IsVoidTy() || args.front()->IsTaskTy())
                throw DumletGenericsException(nullptr,"ASYNC_TYPE: invalid generic Task result");
            if (args.front()->IsGenericTy()) return param_ty;
            return context_->TaskOf(args.front());
        }
		const auto name = param_ty->GetGenericName();
		if (auto* type = context_->FindClassType(name))
			return type;
		if (auto* type = context_->FindEnumType(name))
			return type;
		// Class members are visited by the instantiation worklist after
		// registration. Keep the substituted type tree until then, so a
		// reference to this class or a later specialization uses that path.
		if (defer_class_types_ && context_->FindGenericClassDecl(param_ty->GetName()))
			return param_ty;
		return nullptr;
	}

	// GenericType 내부에 타입 파라미터가 남아 있으면 타입 치환이 완벽히 되지 않은 것이므로 오류이다. 이것을 검사한다.
	if (HasTypeParam(replaced_type))
	{
		return nullptr;
	}

	return replaced_type;
}

std::any dumlet::TypeReplacer::Visit(VarDecl* node)
{
	if (node->GetTypeNode())
		Visit(node->GetTypeNode());
	if (node->GetInitializer())
		Visit(node->GetInitializer());
	return std::any();
}

std::any dumlet::TypeReplacer::Visit(FunctionDecl* node)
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

std::any dumlet::TypeReplacer::Visit(GenericFunctionDecl* node)
{
	/*
	generic 클래스를 instantiation 할 때 generic 함수도 일부 instantiation 해야 하는데,
	이 때 generic 클래스와 generic 함수가 동일한 type parameter 를 쓰고 있을 때,
	generic 함수의 type parameter 를 우선시 해야 한다. 
	이를 처리 하기 위해 type_pairs_ 겹치는 type parameter 를 잠시 삭제하고 
	GenericFunctionDecl 처리가 완료되면 복구 한다.

	class AA<S, T> {
		S s;
		T t;

		<T> void foo(T b) {
			S s = 10;
			printf("hi%d%f", s, b);
		}
	};
	*/
	
	is_in_generic_function_decl_ = true;

	std::map<std::string, Type*> backup_type_pairs(type_pairs_); // 원본 백업

	for (auto generic_param : node->GetGenericTypeParams())
	{
		type_pairs_.erase(generic_param->GetName());
	}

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

	type_pairs_.clear();
	type_pairs_ = backup_type_pairs; // 복구

	is_in_generic_function_decl_ = false;
	return std::any();
}

std::any dumlet::TypeReplacer::Visit(ClassDecl* node)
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
	
	std::vector<GenericFunctionDecl*>& generic_methods = node->GetOwnGenericMethods();
	for (auto generic_method : generic_methods)
	{
		generic_method->Accept(this);
	}

	return std::any();
}

std::any dumlet::TypeReplacer::Visit(TypeNode* node)
{
	if (node->GetType() && node->GetType()->IsGenericTy())
	{
		GenericType* param_ty = static_cast<GenericType*>(node->GetType());
		Type* replaced_ty = ReplaceTypeImpl(param_ty);
		if (!replaced_ty)
		{
			if (is_in_generic_function_decl_)
				return std::any();
			else
			{
				std::string err = "Generics 오류 : 타입 파라미터 " + param_ty->GetName() + "의 타입 변환에 실패했습니다.";
				throw DumletGenericsException(nullptr, err);
			}
		}
		node->SetType(replaced_ty);

	}
	else if (node->GetType() && node->GetType()->IsArrayTy())
	{ // class 타입을 원소로 갖는 배열일 경우 특별하게 origin type 을 치환 해 주어야 한다.
		ArrayType* aty = static_cast<ArrayType*>(node->GetType());
		// ReplaceTypeImpl can consume the generic parameter. Locate the
		// innermost slot before substituting, while its element is still live.
		auto* inner = aty;
		while (auto* next = dynamic_cast<ArrayType*>(inner->GetBaseTy()))
			inner = next;
		if (auto* param_ty = dynamic_cast<GenericType*>(inner->GetBaseTy()))
		{
			Type* replaced_ty = ReplaceTypeImpl(param_ty);
			if (!replaced_ty)
			{
				if (is_in_generic_function_decl_)
					return std::any();
				else
				{
					std::string err = "Generics 오류 : 타입 파라미터 " + param_ty->GetName() + "의 타입 변환에 실패했습니다.";
					throw DumletGenericsException(nullptr, err);
				}
			}
			inner->SetBaseTy(replaced_ty);
			if (inner != aty) aty->UpdateSizeAndName();
		}
	}
	
	return std::any();
}
