#pragma once

namespace dumlet
{
	class Type;
	class PrimitiveType;
	class ObjectType;
	class ArrayType;
	class ClassType;
	class FunctionType;
	class EnumType;

	class VarDecl;
	class FunctionDecl;
	class ClassDecl;
	class GenericClassDecl;
	class StmtNode;
	enum class EResult;
	class EnumDecl;


	class ASTContext
	{
	private:
		// Type 은 중복을 허용하지 않으므로 ASTContext 에서 생성 관리
		PrimitiveType* voidty_;
		PrimitiveType* boolty_;
		PrimitiveType* intty_;
		PrimitiveType* floatty_;
		PrimitiveType* stringty_;
		PrimitiveType* reflectionty_;
		ObjectType* objectty_; // class, array 같은 heap 에 할당되는 타입의 집합

		std::vector<ArrayType*> array_types_;
		std::vector<FunctionType*> function_types_;
		std::vector<ClassType*> class_types_;
		std::vector<EnumType*> enum_types_;

		// TopLevel Decls 
		std::vector<VarDecl*> var_decls_;
		std::vector<FunctionDecl*> func_decls_;
		std::vector<ClassDecl*> class_decls_;
		std::vector<EnumDecl*> enum_decls_;

		// Generic 객체들
		std::vector<GenericFunctionDecl*> generic_func_decls_;
		std::vector<GenericClassDecl*> generic_class_decls_;

		std::vector<std::string> import_paths_; // import 파일 검색용 path
		std::vector<std::string> imported_files_; // import 된 파일 목록

		bool arc_enabled_; // arc 적용 여부
		bool has_error_; // 구문오류, 의미 오류등이 있을 때 오류를 출력하고 IR 까지 진행되지 않도록 함.
		bool debug_enabled_; // debug 정보 출력

	public:
		ASTContext();
		~ASTContext();

		// 타입 관련 함수들 =============================
		Type* GetVoidTy();
		Type* GetBoolTy();
		Type* GetIntTy();
		Type* GetFloatTy();
		Type* GetStringTy();
		Type* GetReflectionTy();
		bool reflection = false;
        SourceSpan asyncRoot;
        std::map<Type*, PrimitiveType*> taskTypes;
        Type* TaskOf(Type* result);
        void PrepareAsync();
		Type* GetObjectTy();

		// 배열 타입
		void AddArrayType(ArrayType* at);
		// int[3] 타입을 찾는다면, basety : int[], length : 3
		ArrayType* FindArrayType(Type* basety, int length);
		// int[][] 타입을 찾는다면, originty : int, dimension : 2
		ArrayType* FindArrayTypeWithDim(Type* originty, int dimension);
		// "int[][]" 으로 타입을 검색
		ArrayType* FindArrayType(std::string name);
		bool HasArrayType(ArrayType* at);
		std::vector<ArrayType*>& GetArrayTypes();

		// 함수 타입
		void AddFuncType(FunctionType* ft);
		FunctionType* FindFuncType(Type* retty, std::vector<Type*>& param);
		FunctionType* FindFuncType(std::string name);
		bool HasFuncType(FunctionType* ft);
		std::vector<FunctionType*>& GetFuncTypes();
		FunctionType* GetFuncTypeFromDecl(FunctionDecl* fd); // FunctionDecl 로 부터 FunctionType 얻기.

		// 클래스 타입
		void AddClassType(ClassType* ct);
		ClassType* FindClassType(std::string name);
		std::vector<ClassType*>& GetClassTypes();
		
		// enum type
		void AddEnumType(EnumType* et);
		EnumType* FindEnumType(std::string name);
		bool HasEnumType(EnumType* et);
		std::vector<EnumType*>& GetEnumTypes();

		// Decl 관련 함수들============================
		void AddVarDecl(VarDecl* vd);
		std::vector<VarDecl*>& GetVarDecls();
		std::vector<VarDecl*> GetVarDecls(std::string source_file); // source file 명이 일치하는 것들만 검색
		VarDecl* FindVarDecl(std::string name);

		void AddFuncDecl(FunctionDecl* fd);
		std::vector<FunctionDecl*>& GetFuncDecls();
		std::vector<FunctionDecl*> GetFuncDeclsInSourceFile(std::string source_file);
		FunctionDecl* FindFuncDecl(std::string name);

		void AddClassDecl(ClassDecl* cd);
		std::vector<ClassDecl*>& GetClassDecls();
		std::vector<ClassDecl*> GetClassDeclsInSourceFile(std::string source_file);
		ClassDecl* FindClassDecl(std::string name);
		// ClassDecl 에서 ClassType 생성
		ClassType* GetClassTypeFromDecl(ClassDecl* cd);
		// ClosureBase 의 이름을 반환한다.
		std::string GetClosureBaseName(Type* retty, std::vector<Type*>& paramtys);

		void AddEnumDecl(EnumDecl* ed);
		std::vector<EnumDecl*>& GetEnumDecls();
		std::vector<EnumDecl*> GetEnumDecls(std::string source_file);
		EnumDecl* FindEnumDecl(std::string name);

		void AddGenericFuncDecl(GenericFunctionDecl* gfd);
		std::vector<GenericFunctionDecl*>& GetGenericFuncDecls();
		GenericFunctionDecl* FindGenericFuncDecl(std::string func_name);

		void AddGenericClassDecl(GenericClassDecl* gd);
		std::vector<GenericClassDecl*>& GetGenericClassDecls();
		GenericClassDecl* FindGenericClassDecl(std::string name);

		// 이항 연산일 때, 암시적 타입 변환
		Type* TypePromotionInBinOp(Type* to_ty, Type* from_ty);
		// 할당 연산일 때, 암시적 타입 변환
		Type* ImplicitTypeCasting(Type* to_ty, Type* from_ty);
		// 명시적 타입 캐스팅 테이블
		Type* ExplicitTypeCasting(Type* to_ty, Type* from_ty);

		// void __global_var_init() 함수 생성 및 main() 에 호출 추가
		void CreateGlobalVarInitFunc(bool init_once);

		// import 파일 검색용 path
		void AddImportPath(const std::string& path);
		const std::vector<std::string>& GetImportPaths() const { return import_paths_; }
		std::string FindImportFile(const std::string& filename) const;

		void AddImportFile(const std::string importfile);
		bool IsImportedFile(const std::string importfile);
		std::vector<std::string>& imported_files();

		void set_arc_enabled(bool arc);
		bool arc_enabled();

		void set_has_error(bool has_error);
		bool has_error();

		void set_debug_enabled(bool debug);
		bool debug_enabled();
	};
}

