#pragma once

#include "ASTNode.h"

namespace dumlet
{
	class Type;	
	class ClassType;
	class ExprNode;
	class Scope;
	class BlockNode;
	class FunctionType;
	class ClassDecl;
	class GenericClassDecl;
	class TypeNode;
	class AssignNode;

	// modifier 
	struct ModifierOpt
	{
		//bool public_;
		//bool protected_;
		bool const_;
		//bool static_;
		bool local_;

		ModifierOpt()
		{
			//public_ = false;
			//protected_ = false;
			const_ = false;
			//static_ = false;
			local_ = false;
		}
	};

	// Declaration 을 표현하는 class
	class Decl : public StmtNode {
	protected:
		/*
		mother_class_ 는 포함 관계일 때 해당 Decl 을 가지고 있는 class 를 나타낸다.

		class BB
		{};

		class AA : BB		// ClassDecl의 base_class_ 는 BB
		{
			int b;			// VarDecl의 mother_class_ 는 AA
			void foo() {}	// FunctionDecl의 mother_class_ 는 AA
		};
		*/
		std::string source_file_; // 소스 파일명
		ClassDecl* mother_class_; // 포함 관계일 때 상위 클래스

		// modifier 
		ModifierOpt modifier_;

		TypeNode* typenode_; // TODO : field 내리기 적용 검토 할 것.

		std::string name_;

		int refcount_; // 참조 횟수. 0 이면 소스 내에서 사용이 없는 것.

	public:
		Decl();
		virtual ~Decl();

		void set_source_file(std::string source_file);
		std::string source_file();

		// 현재 Decl이 class 의 멤버일 때 해당 class의 정의(mother class 로 부르기로 함)
		void SetMotherClass(ClassDecl* parent);
		ClassDecl* GetMotherClass();

		// 한정자들
		void SetModifier(ModifierOpt modifier);
		//bool IsPublic();
		//bool IsProtected();
		bool IsConst();
		//bool IsStatic();
		bool IsLocal();

		void SetTypeNode(TypeNode* t);
		TypeNode* GetTypeNode();
		void ClearTypeNode(); // typenode_ 를 nullptr 로 설정
		void SetType(Type* type);
		Type* GetType(); // short cut

		std::string GetName();
		void SetName(std::string n);

		void Refered(); // increase reference count
	};
	

	// 변수 선언
	// int a; 
	class VarDecl : public Decl
	{
	private:
		// 변수 초기화 표현
		ExprNode* initializer_;

		// 이 변수 선언이 함수의 parameter 인지 여부
		bool is_param_;

		// Sema 이후에 설정=======================
		// IR 단계에서 동일한 이름의 선언이 있을 경우 구분하기 위한 번호
		int value_count_;

		// Capture 변수 Boxing 처리 관련 변수들 =============
		// 이 VarDecl 이 포획변수 인지 여부
		bool is_captured_;
		// 이 VarDecl 을 참조하는 VariableNode, MemberRefNode 목록
		std::vector<LHSNode*> ref_nodes_;
		// 포획된 this 클래스 여부. 클래스 멤버함수 안에서 클래스 멤버 변수를 포획했을때 클래스 전체를 포획
		bool is_captured_class_; 

	public:
		bool capturedStringBox = false;
		VarDecl() = delete;
		VarDecl(TypeNode* type, std::string name, ExprNode* init);
		virtual ~VarDecl();

		void SetInitializer(ExprNode* init);
		ExprNode* GetInitializer();

		void SetParam(bool is_param);
		bool hadInitializer = false;
		bool IsParam();

		// IR 단계에서 동일한 이름의 선언이 있을 경우 구분하기 위한 번호
		void SetValueCount(int count);
		int GetValueCount();
		std::string GetValueCountStr();

		// Capture 변수 Boxing 관련 함수들
		void SetIsCaptured(bool is_captured);
		bool IsCaptured();

		void AddRefNode(LHSNode* node);
		std::vector<LHSNode*>& GetRefNodes();

		void SetIsCapturedClass(bool v);
		bool IsCapturedClass();

		// Initializer 를 AssignNode 로 분리. initializer_ 는 nullptr 로 초기화 됨.
		AssignNode* TakeInitializer();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// 함수 선언
	class FunctionDecl : public Decl
	{
	private:
		TypeNode* retty_node_;
		std::vector<VarDecl* > params_;
		BlockNode* body_;

		bool ctor_{ false }; // 생성자 여부
		bool dtor_{ false }; // 소멸자 여부
		bool intrinsic_{ false }; // intrinsic 함수 여부
		bool interface_{ false }; // interface 함수 여부

		// Sema 이후에 설정됨 ==============================
		Scope* local_scope_;
		std::string mangled_name_;
		FunctionDecl* interface_method_; // 인터페이스 메소드 decl

	public:
		FunctionDecl() = delete;
		bool implicitSpecialMember = false;
		FunctionDecl(TypeNode* retty, std::string name);
		virtual ~FunctionDecl();

		void SetReturnTypeNode(TypeNode* retty);
		int kernel = 0;
		SourceSpan asyncSpan;
		bool IsAsync() const { return bool(asyncSpan); }
		TypeNode* GetReturnTypeNode();
		Type* GetReturnType();
		Type* BodyResult();

		void AddParam(VarDecl* vd);
		void SetParams(std::vector<VarDecl*>& params);
		std::vector<VarDecl*>& GetParams();
		void ClearParams();

		void SetBody(BlockNode* body);
		BlockNode* GetBody();
		void PushFrontStmt(StmtNode* sn); // body 의 선두에 stmt 추가

		void SetCtor(bool ctor);
		bool IsCtor();
		bool IsDefaultCtor(); // 기본 생성자 여부

		void SetDtor(bool dtor);
		bool IsDtor(); // 소멸자는 1개밖에 존재 할 수 없기 때문에 default dtor 를 고민할 필요가 없다.

		// TODO : 현재로서 intrinsic 함수는 함수 정의(function body)가 존재하지 않는 외부 함수를 의미.
		void SetIntrinsic(bool intrinsic);
		bool IsIntrinsic();

		// interface 함수는 intrinsic 함수와 비슷하게 정의가 존재하지 않지만, 재정의될 함수이다.
		void SetInteface(bool i);
		bool IsInterface();

		// Sema 이후에 설정됨 ==============================
		void SetScope(Scope* s);
		Scope* GetScope();

		// 현재 함수의 interface 선언이 있다면 연결
		void SetInterfaceMethod(FunctionDecl* fd);
		FunctionDecl* GetInterfaceMethod();

		// interface 함수를 재정의한 함수인지 여부. 맞으면 IR 방출시 thunk 함수를 생성해야 한다.
		bool IsInterfaceImplemented();
		
		FunctionType* BuildFunctionTy();

		// ==== class member 함수 처리 =========================
		std::string GetMangledName(); // mangled function name
		std::string GetMethodName(); // class name + mangled function name
		// 클래스 멤버 함수일 경우 첫번째 원소에 this pointer 추가
		void SetThisPtr(ClassType* cty); 
		// Body 의 가장 앞에 생성자 호출 추가
		void SetDefaultCtorCall(std::string name); 
		// Body 의 가장 앞에 소멸자 호출 추가
		void SetDefaultDtorCall(std::string name); 

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;

	private:
		void GenMangledName();
		std::string GetMangledTypeName(Type* ty);
	};

	class GenericFunctionDecl : public Decl {
		std::vector<GenericType*> generic_type_params_; // Type Parameters

		TypeNode* retty_node_;
		std::vector<VarDecl*> params_;
		BlockNode* body_;

		bool ctor_{ false }; // 생성자 여부
		bool dtor_{ false }; // 소멸자 여부
		bool intrinsic_{ false }; // intrinsic 함수 여부
		bool interface_{ false }; // interface 함수 여부

		// Sema 이후에 설정됨 ==============================
		std::string mangled_name_;

	public:
		GenericFunctionDecl();
		GenericFunctionDecl(TypeNode* retty, std::string name);
		virtual ~GenericFunctionDecl();

		// 타입 변수 등록
		void AddGenericTypeParam(GenericType* type_var);
		std::vector<GenericType*>& GetGenericTypeParams();

		void SetReturnTypeNode(TypeNode* retty);
		int kernel = 0;
		SourceSpan asyncSpan;
		bool IsAsync() const { return bool(asyncSpan); }
		TypeNode* GetReturnTypeNode();

		// 파라미터 등록
		void AddParam(VarDecl* vd);
		std::vector<VarDecl*>& GetParams();
		std::vector<Type*> GetParamTypes();

		void SetBody(BlockNode* body);
		BlockNode* GetBody();

		void SetCtor(bool ctor);
		void SetDtor(bool dtor);
		bool IsDtor();
		void SetIntrinsic(bool intrinsic);
		void SetInteface(bool i);

		std::string GetMangledName(); // mangled function name

		// type param 이 없는경우 FunctionDecl 로 변환
		FunctionDecl* Convert(); // Convert GenericFunctionDecl to FunctionDecl
		FunctionDecl* CloneToFunctionDecl(); // Clone 후 FunctionDecl 로 생성

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;

	private:
		void GenMangledName();
		std::string GetMangledTypeName(Type* ty);
	};

	class EnumDecl : public Decl
	{
	private:
		std::vector<EnumConstantNode*> items_;
		int start_num_{0}; // 자동할당되는 시작 숫자

	public:
		EnumDecl();
		EnumDecl(std::string name);
		virtual ~EnumDecl();

		void AddEnum(std::string key);
		void AddEnum(std::string key, int value);
		void AddEnum(EnumConstantNode* en);
		ExprNode* GetEnumValue(std::string key);
		EnumConstantNode* GetEnum(std::string key);
		std::vector<EnumConstantNode*>& GetEnums();
		void ClearEnums();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;
	};

	// class or interface 선언
	class ClassDecl : public Decl
	{
	protected:
		ClassDecl* base_class_; // 상속관계일 때 기본(base) 클래스
		/*
		class 일 경우에는 implements 멤버로 인식, 
		interface 일 경우에는 extends 멤버로 인식 
		*/
		std::vector<ClassDecl* > interfaces_; // interface 목록
		std::vector<VarDecl* > fields_;
		std::vector<FunctionDecl* > methods_;

		std::vector<GenericFunctionDecl* > generic_methods_;
		bool is_interface_; // interface 여부

		// Sema 이후에 추가 ===================
		Scope* local_scope_;
		std::vector<int> interface_vtable_offsets_; // vtable 내에서 각 interface 의 시작 offset
		std::vector<std::string> vtable_func_names_; // vtable 함수명

	public:
		// All specializations share the same source declaration.
		GenericClassDecl* sourceDeclaration = nullptr;
		ClassDecl();
		ClassDecl(std::string name);
		virtual ~ClassDecl();

		// base class 관련 함수들 ======================
		void SetBaseClass(ClassDecl* base_class);
		ClassDecl* GetBaseClass();
		// 입력한 ClassDecl 이 base class 인지 여부를 반환
		bool IsBaseClassOf(ClassDecl* cd);

		// interface 관련 함수들 ======================
		void AddInterface(ClassDecl* d);
		// 인터페이스 목록을 반환
		std::vector<ClassDecl*>& GetInterfaces();
		// interface 의 vtable 내 offset 추가
		void AddInterfaceVtableOffset(int offset);
		// interface 의 vtabel 내 offset 목록 반환
		std::vector<int>& GetInterfaceVtableOffsets();
		// vtable 내 함수 이름 목록 추가
		void AddVtableFuncNames(std::string func_name);
		// vtable 함수 목록 반환
		std::vector<std::string>& GetVtableFuncNames();
		// interface 여부 설정
		void SetIsInterface(bool b);// interface 면 true, 아니면 false
		// interface 여부
		bool IsInterface();
		// interface 의 모든 함수들의 목록 얻기 (기본 interface 함수들 포함)
		std::vector<FunctionDecl*> GetInterfaceMethods(ClassDecl* cd = nullptr); 
		// interface 의 index 를 반환. interface 를 찾을 수 없으면 -1 반환
		int GetInterfaceIndex(ClassDecl* interface_cd);
		void ClearInterfaces();

		// field 관련 함수들 ======================
		// field 추가
		void AddField(VarDecl* field);
		// 현재 class 의 field 목록을 설정
		void SetOwnFields(std::vector<VarDecl*>& fields);
		// 현재 class 의 field 만 반환
		std::vector<VarDecl*>& GetOwnFields(); 
		// base class 의 field 를 포함하여 반환
		std::vector<VarDecl*> GetAllFields();
		// 이름이 일치하는 field 의 offset 을 반환
		int GetFieldOffset(std::string name);
		// 이름이 일치하는 field 의 선언을 반환
		VarDecl* GetField(std::string name);
		// 모든 field 들의 offset 크기를 반환
		int GetClassOffset();
		void ClearFields();

		// method 관련 함수들 ======================
		// method 추가
		void AddMethod(FunctionDecl* method);
		// method 맨 앞에 추가
		void AddFrontMethod(FunctionDecl* method);
		// method 목록 설정
		void SetOwnMethods(std::vector<FunctionDecl*>& methods);
		// method 목록 반환 (기본클래스 함수들 제외)
		std::vector<FunctionDecl*>& GetOwnMethods();
		// method 목록 반환 (기본클래스 함수들 포함)
		std::vector<FunctionDecl*> GetAllMethods();
		// method 목록 반환 (override 로 가려지는 함수들 제외)
		std::vector<FunctionDecl*> GetVtableMethods(); 
		// 이름으로 method 반환
		FunctionDecl* FindMethod(std::string method_name); 
		// mangling 된 이름으로 검색하여 method 반환
		FunctionDecl* FindMethodWithMangledName(std::string mangled_method_name); 
		// 이름으로 method index 반환
		int GetMethodIndex(std::string mangled_method_name); 
		// vtable 내에서 마지막 소멸자를 반환. 즉 클래스 본체의 소멸자의 인덱스를 반환
		int GetLastDtorIndexInVtable();
		// interface 함수를 구현한 실체를 반환. (this 의 type 만 다르고 다른것은 모두 동일한 함수)
		FunctionDecl* GetInterfaceImplementedMethod(FunctionDecl* interface_method);
		void ClearMethods();
		// 이 클래스의 소멸자 얻기
		FunctionDecl* GetDtor();

		// generic method 관련 함수들 ======================
		void AddGenericMethod(GenericFunctionDecl* gm);
		std::vector<GenericFunctionDecl*>& GetOwnGenericMethods();

		// 기타 함수들 =====================
		void SetScope(Scope* s);
		Scope* GetScope();

		// Sema 단계에서 ClassType 생성 하기
		//ClassType* BuildClassTy(ClassType* cty);

		virtual std::string toString() override;
		virtual ASTNode* Clone() override;

	private:
		// 전달된 class 에서 interface 구현 함수가 있는지 검색
		FunctionDecl* FindInterfaceImplementedMethod(FunctionDecl* interface_method, ClassDecl* cd);
	};

	// generics 가 지원되는 class
	class GenericClassDecl : public Decl {
	protected:
		std::vector<GenericType*> generic_type_params_; // Type Parameters
		/*
		* Generic class 를 상속 받는 경우를 처리 하기 위한 구조
		class AA<T> extends BB<T> {..}
		*/
		GenericType* generic_base_class_type_; // 상속관계일 때 부모 클래스
		// class 일 경우에는 implements 멤버로 인식, interface 일 경우에는 extends 멤버로 인식
		std::vector<GenericType* > generic_interface_types_; // interface 목록
		
		std::vector<VarDecl* > fields_;
		
		std::vector<GenericFunctionDecl* > methods_;

		bool is_interface_; // interface 여부

	public:
		GenericClassDecl();
		GenericClassDecl(std::string name);
		virtual ~GenericClassDecl();

		// generic type variable 관련 함수들 ======================
		void AddGenericTypeParam(GenericType* type_var);
		std::vector<GenericType*>& GetGenericTypeParams();
		GenericType* FindGenericTypeParam(std::string type_var_name);

		// base class 관련 함수들 ======================
		void SetBaseClassTy(GenericType* base_type);
		GenericType* GetBaseClassTy();
		
		// interface 관련 함수들 ======================
		void AddInterfaceTy(GenericType* interface_type);
		std::vector<GenericType* >& GetInterfaceTys();
		void SetIsInterface(bool b);
		bool IsInterface();
		
		// field 관련 함수들 ======================
		void AddField(VarDecl* field);
		// 현재 class 의 field 만 반환
		std::vector<VarDecl*>& GetOwnFields();
		void ClearField();

		// method 관련 함수들 ======================
		// methods_ 맨 뒤에 추가
		void AddMethod(GenericFunctionDecl* method);
		// methods_ 맨 앞에 추가
		void AddFrontMethod(GenericFunctionDecl* method);
		// method 목록 반환 (기본클래스 함수들 제외)
		std::vector<GenericFunctionDecl*>& GetOwnMethods();
		void ClearMethod();

		ClassDecl* CloneToClassDecl(); // Clone 후 ClassDecl 로 생성
		/*
		type parameter 가 없는 GenericClassDecl 을 ClassDecl 로 변환.
		->	generics 처리의 복잡함을 줄일기 위해 AST 구축 단계에서 무조건 GenericClassDecl 을 생성후
			generic 클래스가 아닌경우 ClassDecl 로 변환하는 과정을 거칠때 ConvertToClassDecl() 을 사용한다.
		*/
		ClassDecl* ConvertToClassDecl();

		virtual std::string toString() override;
		virtual ASTNode* Clone() override { return CloneToClassDecl(); };
	};

	// TODO : DeclListNode 와 StmtListNode 의 통합. DeclListNode 는 기능 중복으로 생각된다.
	class DeclListNode : public Decl 
	{
	public:
		enum class EDeclListNodeKind : int
		{
			eVarDecls,
			eParameters,
			eNone
		} list_kind_ = EDeclListNodeKind::eNone;

	private:
		std::vector<Decl*> items_;

	public:
		DeclListNode() = delete;
		DeclListNode(EDeclListNodeKind list_kind, std::vector<Decl*> items = std::vector<Decl*>{});

		virtual ~DeclListNode() = default;

		void SetDeclListKind(EDeclListNodeKind list_kind) { list_kind_ = list_kind; }
		EDeclListNodeKind GetDeclListKind() { return list_kind_; }

		void AddDecl(Decl * item);
		void SetDecls(std::vector<Decl*> items);
		std::vector<Decl*>& GetDecls() { return items_; }

		bool IsEmpty();
		int Size();

		Decl* operator[] (int index);

		virtual std::string toString() override;
		virtual ASTNode* Clone() override { return nullptr; }
	};

	
}
