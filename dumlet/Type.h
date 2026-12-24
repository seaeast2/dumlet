#pragma once

namespace dumlet
{
    enum class ETypeKind;

    class ExprNode;
    class ClassType;

	class Type
	{
	friend class AstBuilder;
	friend class AstLifetime;
	protected:
		bool detached_ = false;
        ETypeKind kind_;
		std::string name_;
		int size_;

        // GenericType 에서 생성된 타입일 경우 원본 타입
        Type* generic_origin_ty_; // GenericType 이어야 함.

	public:
		Type();
		Type(const Type&);
		Type& operator=(const Type&) = default;
        virtual ~Type();

        ETypeKind GetKind();
        void SetKind(ETypeKind kind);

        void SetName(std::string name);
        std::string GetName();
        std::string ReflectionName();

        int GetSize();
        void SetSize(int size);

        // GenericType 에서 생성된 타입일 경우 원본 GenericType 설정
        void SetGenericOriginTy(Type* ty);
        Type* GetGenericOriginTy();

        // Only canonical task types owned by ASTContext carry a result.
        Type* taskResult = nullptr;
        bool IsTaskTy() const { return taskResult != nullptr; }
        bool IsVoidTy() const;
        bool IsBoolTy() const;
        bool IsIntTy() const;
        bool IsFloatTy() const;
        bool IsStringTy() const;
        bool IsReflectionTy() const;
        bool IsPrimitiveTy() const;

        bool IsObjectTy() const;
        bool IsArrayTy() const;
        bool IsClassTy() const;
        bool IsEnumTy() const;
        bool IsFunctionTy() const;
        bool IsClosureTy() const;

        bool IsGenericTy() const;

        bool operator==(const Type& other) const;
        bool operator!=(const Type& other) const;

        virtual std::string toString();
	};

    class PrimitiveType : public Type
    {
    public:
        PrimitiveType() = delete;
        PrimitiveType(std::string name, int size);

        bool operator==(const PrimitiveType& other) const;

        virtual std::string toString() override;
    };
    
    class ObjectType : public Type
    {
    public:
        ObjectType();

        bool operator==(const ObjectType& other) const;

        virtual std::string toString() override;
    };

    // TODO : StringType 정의
    // string 은 내부의 문자열의 크기에 따라 size 가 변하는데, 
    // 현재 PrimitiveType 으로는 처리가 힘들다.
    // 추후에 string 을 별도의 StringType 으로 정의 해야 한다.

    /*
    배열의 타입 확정 
    - 배열은 AST 구성 단계에서는 incomplete 타입으로 ASTContext 에 등록하고,
      Sema 단계에서 NewOpNode 에서 complete 타입으로 변경 하도록 한다.
     
    배열 타입의 이름
    - basetype[][]
    - ex) int[][], A[][], B[3][4][5], float[2]
    
    배열타입은 할당시 RHS 노드의 타입에 따라 크기가 변할 수 있다.
    TODO : 동적으로 배열 타입변경은 어떻게 처리할지 결정하자.
    int[] a;                // a : int[] 타입
    int[] b = {1, 2, 3};    // b : int[3] 타입
    a = b;                  // a : int[3] 타입으로 변경
    */
    class ArrayType : public ObjectType
    {
    protected:
        // Array의 type
        Type* basety_;
        int length_{0};
        
        // 표현식 형태로 length 가 주어 질 때. Type resolve 후에는 length_ 로 변환되고 사라져야 한다.
        ExprNode* length_expr_; 

    public:
        ArrayType() = delete;
        ArrayType(Type* basety, int length = 0);

        void SetBaseTy(Type* basety);
        Type* GetBaseTy();

        void SetLength(int length);
        // 현재 차원의 배열 길이를 반환
        int GetLength();

        void SetLengthExpr(ExprNode* length_expr);
        ExprNode* GetLengthExpr();

        // 다중 배열일 때 가장 근본 타입을 설정
        void SetOriginTy(Type* type);

        // int[][][] 타입일 때 int 를 반환
        Type* GetOriginTy();

        // 배열의 차원수를 반환
        int GetDimension();
        
        /*  
        배열의 차원별 step size 를 계산 
        ex) int[2][3][4] a; 에서
            dim: 0  1  2  3
            dim 0 : 2 * 3 * 4 * sizeof(int)
            dim 1 : 3 * 4 * sizeof(int)
            dim 2 : 4 * sizeof(int)
            dim 3 : sizeof(int) 
        */
        int GetStepSize(int dim);
        // GetStepSize 와 동일하나 마지막에 origin type 의 size 를 곱하지 않는 값
        int GetStep(int dim);

        // 배열 타입 크기 계산 및 이름 갱신
        void UpdateSizeAndName();

        bool operator==(const ArrayType& other) const;

        virtual std::string toString() override;

        // Origin type 이 GenericType 일 경우 복제
        ArrayType* CloneGenericTy();
    };

    /*
     FunctionType 이름
     - 형식 : (파라미터목록)->리턴타입
     - ex) ()->void
    */
    class FunctionType : public Type
    {
    protected:
        Type* retty_ = nullptr; // return type
        std::vector<Type*> paramtys_;

        // 이 함수 타입인 함수 정의 목록
        std::vector<class FunctionDecl*> decls_; 

    public:
        FunctionType();
        FunctionType(Type* retty, std::vector<Type*>& params);

        void SetReturnTy(Type* retty);
        Type* GetReturnTy();

        void AddParamTy(Type* paramty);
        void SetParamTys(std::vector<Type*> paramtys);
        std::vector<Type*>& GetParamTys();

        void AddFunctionDecl(FunctionDecl* decl);
        std::vector<FunctionDecl*>& GetFunctionDecls();

        /*
        FunctionType 이름 생성
        (부모클래스.this, 파라미터목록)->리턴타입
        (A.this, int, int)->void
        */
        std::string GenName();

        bool operator==(const FunctionType& other) const;

        virtual std::string toString() override;
    };

    /*
    * ClassType 의 타입 확정
    * - 배열타입과 마찬가지로 ClassType 은 AST 구성 단계에서는 incomplete 타입으로 등록만 하고
    *   Sema 단계에서 complete 타입으로 변경 하도록 한다.
    */
    class ClassType : public ObjectType
    {
    protected:
        class ClassDecl* decl_;

        bool is_interface_{ false }; // interface 여부

    public:
        ClassType() = delete;
        ClassType(std::string name);
        std::string specializationName; // Source spelling, independent of linker mangling.

        void SetClassDecl(ClassDecl* decl);
        ClassDecl* GetClassDecl();

        ClassType* GetBaseClassTy();
        // 입력된 class 가 Base class type 인지 여부
        bool IsKindOfBaseClassTy(ClassType* cty);
        // 입력된 class 가 interface type 인지 여부
        bool IsKindOfInterfaceTy(ClassType* ity);

        // 인터페이스
        std::vector<ClassType*> GetInterfaceTypes();

        std::vector<Type*> GetOwnFieldTys();
        // 기본클래스의 field type 까지 모두 합쳐서 반환
        std::vector<Type*> GetFieldTys(); 

        bool HasMethods(); // methods 존재 유무
        
        void SetIsInterface(bool b);
        bool IsInterface();

        bool operator==(const ClassType& other) const;

        virtual std::string toString() override;

    private:
        // class 의 size 를 계산
        void CalcSize();
    };

    class EnumType : public Type
    {
    protected:
        class EnumDecl* decl_;

    public:
        EnumType() = delete;
        EnumType(std::string name);
        virtual ~EnumType() = default;

        void set_decl(EnumDecl* decl);
        EnumDecl* get_decl();

        bool operator==(const EnumType& other) const;

        virtual std::string toString() override;
    };

    /*
    GenericType 의 가능한 조합
    T a;
    T<A, B> a;
    T<A, int> a;
    T<int, float> a;
    Hello a;
    Hello<A, B> a;
    Hello<A, int> a;
    Hello<int, float> a;
    */
    class GenericType : public Type
    {
    protected:
        Type* type_bound_;
        std::vector<Type*> type_vars_;

    public:
        GenericType();
        GenericType(std::string type_var_name, Type* bound);
        virtual ~GenericType();

        void SetTypeBound(Type* type_bound);
        Type* GetTypeBound();

        void AddTypeVar(Type* gtyvar);
        void SetTypeVars(std::vector<Type*>& tyvars);
        std::vector<Type*>& GetTypeVars();

        std::string GetGenericName(); // generics 가 적용된 이름
        /*
        generic class instantiation 이름 생성
        ex) AA<int, float> => AA.int_float_
        */
        static std::string GetGenericNameImpl(std::string class_name, std::vector<Type*> type_var);

        bool IsTerminal() const; // type variable 이 있는지 여부. 없으면 true, 있으면 false

        bool operator==(const GenericType& other) const;

        virtual std::string toString() override;

        GenericType* Clone();
    };

    // void => v, bool => b, int => i, float => f, string => s, 
    // int[] => ir : 배열은 타입뒤에 차원수 만큼 r 붙임 
    // class hello => chello : 클래스명은 앞에 c 붙이고 이름 그대로
    std::string GetShortTypeName(Type* ty);
}