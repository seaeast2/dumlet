#include "stdafx.h"

#include "ASTContext.h"
#include "Sema.h"
#include "Scope.h"
#include "ValueEvaluator.h"
#include "TypeEvaluator.h"
#include "DebugObjWriter.h"
#include "QBEIRGen.h"

using namespace dumlet;

static int BB_COUNT = 0;
static int VALUE_COUNT = 0;
//static int GLOBAL_COUNT = 0;

#define VTABLE_OFFSET 12

namespace dumlet
{

std::array<std::string, (int)dumlet::EBinOpKind::eNone> op_to_int_ir =
{
	// binary op
	"add", // ePlus
	"sub", // eMinus
	"mul", // eMul
	"div", // eDiv
	"rem", // eMod

	// logical op
	"", // eLogicalAnd &&
	"", // eLogicalOr ||
	"neg", // eLogicalNot

	// bit op
	"and", // eBitAnd
	"or", // eBitOr
	"xor", // eBitXor
	"neg", // eBitNot
	"shl", // eBitLShift
	"shr", // eBitRShift

	// unary op
	"add", // eUnaryAdd
	"sub", // eUnarySub

	// assign
	"", // eAssign

	// binary op assign
	"add", // ePlusAssign
	"sub", // eMinusAssign
	"mul", // eMulAssign
	"div", // eDivAssign
	"rem", // eModAssign

	// bit op assign
	"and", // eBitAndAssign
	"or", // eBitOrAssign
	"xor", //eBitXorAssign
	"shl", // eBitLShiftAssign
	"shr", // eBitRShiftAssign

	// Conditional op
	"ceq", // eEqual : ceqw(word), ceql(long), ceqs(single), ceqd(double)
	"cne", // eNotEqual
	"csgt", // eGT
	"cslt", // eLT
	"csge", // eGE
	"csle", // eLE

	// 3항 연산자
	"" // eCondExpr
};

std::array<std::string, (int)dumlet::EBinOpKind::eNone> op_to_float_ir =
{
	// binary op
	"add", // ePlus
	"sub", // eMinus
	"mul", // eMul
	"div", // eDiv
	"rem", // eMod

	// logical op
	"", // eLogicalAnd &&
	"", // eLogicalOr ||
	"neg", // eLogicalNot

	// bit op
	"and", // eBitAnd
	"or", // eBitOr
	"xor", // eBitXor
	"neg", // eBitNot
	"shl", // eBitLShift
	"shr", // eBitRShift

	// unary op
	"add", // eUnaryAdd
	"sub", // eUnarySub

	// assign
	"", // eAssign

	// binary op assign
	"add", // ePlusAssign
	"sub", // eMinusAssign
	"mul", // eMulAssign
	"div", // eDivAssign
	"rem", // eModAssign

	// bit op assign
	"and", // eBitAndAssign
	"or", // eBitOrAssign
	"xor", //eBitXorAssign
	"shl", // eBitLShiftAssign
	"shr", // eBitRShiftAssign

	// Conditional op
	"ceq", // eEqual : ceqw(word), ceql(long), ceqs(single), ceqd(double)
	"cne", // eNotEqual
	"cgt", // eGT
	"clt", // eLT
	"cge", // eGE
	"cle", // eLE

	// 3항 연산자
	"" // eCondExpr
};
}

dumlet::QBEIRGen::QBEIRGen(Sema* sema)
{
	sema_ = sema;
	cur_scope_ = sema_->top_level_scope_;

	target_bit_ = 32;

	cur_cd_ = nullptr;
	cur_fd_ = nullptr;
	last_dbg_line_ = 0;

	debug_writer_ = new dumlet::debug::DebugObjWriter();
}

dumlet::QBEIRGen::~QBEIRGen()
{
	delete debug_writer_;
}

void dumlet::QBEIRGen::Generate()
{
	auto& gvars = sema_->context_->GetVarDecls();
	auto& gfunc = sema_->context_->GetFuncDecls();
	auto& clsss = sema_->context_->GetClassDecls();

	// 디버그용 타입정보 수집
	if (sema_->context_->debug_enabled())
	{
		for (auto aty : sema_->context_->GetArrayTypes())
		{
			debug_writer_->AddTypeInfo(aty);
		}

		for (auto cty : sema_->context_->GetClassTypes())
		{
			debug_writer_->AddTypeInfo(cty);
		}
	}

	// vtable 정보는 앞에서 먼저 수집한다.
	BuildVTableInfo();

	// dbgfile 명령어를 소스파일 단위로 출력하기 위하여 소스파일 기준으로 끊어서 AST 방문
	auto& imports = sema_->context_->imported_files();
	std::reverse(imports.begin(), imports.end());
	for (std::string source_file : imports)
	{
		// 디버그 파일 정보 출력
		if (sema_->context_->debug_enabled())
		{ // dbgfile "hello.cs" 형식으로 출력
			f_os_ << "dbgfile \"" << source_file << ".cs" << "\"\n";
		}
		set_last_dbg_line(-1);

		std::vector<ClassDecl*> cds = sema_->context_->GetClassDeclsInSourceFile(source_file + ".cs");
		for (auto cd : cds)
		{
			cur_scope_ = sema_->top_level_scope_;
			Visit(cd);
		}

		std::vector<FunctionDecl*> fds = sema_->context_->GetFuncDeclsInSourceFile(source_file + ".cs");
		for (auto fd : fds)
		{
			cur_scope_ = sema_->top_level_scope_;
			Visit(fd);
		}
	}

	// 전역 변수 처리
	for (auto gvar : gvars)
	{
		cur_scope_ = sema_->top_level_scope_;
		Visit(gvar);
	}


	EmitConstTable();
	EmitVTables2();

	
}

void dumlet::QBEIRGen::WriteDebugInfo(std::string filename)
{
	// 디버그 정보 출력
	if (sema_->context_->debug_enabled())
	{
		debug_writer_->set_obj_filename(filename);
		debug_writer_->WriteDebugObj();
	}
}

std::ostringstream& dumlet::QBEIRGen::GetTypeStream()
{
	return t_os_;
}

std::ostringstream& dumlet::QBEIRGen::GetIRStream()
{
	return r_os_;
}

std::ostringstream& dumlet::QBEIRGen::GetGlobalStream()
{
	return g_os_;
}

std::any dumlet::QBEIRGen::Visit(VarDecl* node)
{
	if (cur_scope_->IsGlobal())
	{ // 전역변수일 때는 data section 에 기록한다.
		ValueEvaluator ve;
		std::string initv = "0";
		if (node->GetType()->IsBoolTy() || node->GetType()->IsIntTy())
		{
			int eval_i = 0;
			ve.EvaluateInt(node->GetInitializer(), eval_i);
			initv = std::to_string(eval_i);
		}
		else if (node->GetType()->IsFloatTy())
		{
			float eval_f = 0;
			ve.EvaluateFloat(node->GetInitializer(), eval_f);
			initv = "s_" + std::to_string(eval_f);
		}
			
		g_os_ << "data $glo_" << node->GetName() << " = { " << ConvertType(node->GetType()) << " " << initv << " }" << std::endl;

		
		// TODO : 전역변수 디버그 정보 out 하기
		if (sema_->context_->debug_enabled())
		{
			debug_writer_->AddGlobalVarInfo(node);
		}
		
	}
	else
	{
		std::string named_var = CreateVarName(node);
		// TODO : 64bit pointer 크기에도 대응되도록 하기
		// array, class 는 pointer type 으로 취급되고, 나머지는 모두 4byte 형이니... 고민해 보자.
		//std::string type_size = std::to_string(node->GetType()->GetSize() ? node->GetType()->GetSize() : 4);
		//f_os_ << INDENT_PRINT() << var_name << " =w alloc4 " << type_size << std::endl;
		f_os_ << INDENT_PRINT() << named_var << " =w alloc4 4\n";
		f_os_ << INDENT_PRINT() << "storew 0, " << named_var << "\n";

		if (sema_->context_->debug_enabled())
		{
			debug_writer_->AddLocalVarInfo(node);
		}
	}

	return std::any();
}

/*
// 아래와 같은 형태로 ir 출력
export function w $func_name(w %t0) {
@l1
	%x =w alloca4 4
	storew %t0, %x
	...
}
*/
std::any dumlet::QBEIRGen::Visit(FunctionDecl* node)
{
	if (node->IsIntrinsic())
		return std::any();

	cur_fd_ = node;

	// 함수 디버그 정보 출력
	if (sema_->context_->debug_enabled())
	{
		debug_writer_->AddFunctionInfo(node);
	}

	// local variables
	int param_cnt = 0;
	std::string temp_var, type_size, var_name, param_str;
	char ir_ty, ret_ty;
	
	// local initialize
	auto& params = node->GetParams();
	cur_scope_ = node->GetScope();
	VALUE_COUNT = params.size(); // count reset
	ret_ty = ConvertType(node->GetReturnTypeNode()->GetType());

	// function name
	f_os_ << "export function " << std::string(1, ret_ty) << " $";
	if (node->GetMotherClass())
		f_os_ << node->GetMethodName() << "("; // 함수 시작
	else
		//f_os_ << node->GetName() << "("; // 함수 시작
		f_os_ << node->GetMangledName() << "("; // 함수 시작

	// parameters
	for (auto param : params)
	{ 
		ir_ty = ConvertType(param->GetType());
		if (param->GetType()->IsClassTy())
		{
			temp_var = CreateVarName(param);
		}
		else
			temp_var = CreateTempVar(param_cnt++);

		// w %t0, w %t1, ...
		param_str +=  std::string(1, ir_ty) + " " + temp_var + ", ";
	}
	if (!param_str.empty())
	{ // 마지막 ", " 삭제
		param_str.pop_back();
		param_str.pop_back();
	}
	f_os_ << param_str << ") {\n";
	INDENT_PUSH();

	// function body
	// local parameter 변수 생성
	param_cnt = 0;
	f_os_ << "@l" << std::to_string(BB_COUNT++) << "\n";
	for (auto param : params)
	{ 
		if (!param->GetType()->IsClassTy())
		{ // class 가 아닐 경우 로컬변수 할당
			ir_ty = ConvertType(param->GetType());
			type_size = std::to_string(param->GetType()->GetSize());
			var_name = CreateVarName(param);
			temp_var = CreateTempVar(param_cnt++);

			// %x =w alloc4 4
			//b_os_ << INDENT_PRINT() << var_name << " =" << irtype << " alloc4 " << type_size << "\n";
			f_os_ << INDENT_PRINT() << var_name << " =w alloc4 " << type_size << "\n";
			
			// storew %t0, %x
			f_os_ << INDENT_PRINT() << "store"<< std::string(1, ir_ty) << " " << temp_var << ", " << var_name << "\n";
		}
	}
	

	// 함수 Body 순회
	if (node->GetBody())
		Visit(node->GetBody());
	BlockNode* bn = node->GetBody();
	if (!bn->IsLastReturnNode())
		b_os_ << INDENT_PRINT() << "ret\n";
	INDENT_POP();
	b_os_ << "}\n"; // 함수 끝

	r_os_ << f_os_.str() << b_os_.str() << "\n";
	f_os_.str("");
	b_os_.str("");

	// 만약 interface 를 구현한 함수이면 thunk 함수를 생성한다.
	if (node->IsInterfaceImplemented())
		EmitThunkFunc(node);
	
	cur_fd_ = nullptr;

	

	return std::any();
}

std::any dumlet::QBEIRGen::Visit(ClassDecl* node)
{
	cur_scope_ = node->GetScope();
	cur_cd_ = node;

	// ClassDecl IR 출력 - 1. ClassType 을 qbe type 으로 생성하기
	if (!node->GetType() || !node->GetType()->IsClassTy())
		assert(0 && "invalid class type");
	ClassType* cty = static_cast<ClassType*>(node->GetType());
	EmitClassType(cty);

	if (!node->IsInterface())
	{// ClassDecl IR 출력 - 2. 멤버 함수 생성하기
		std::vector<FunctionDecl*>& ms = node->GetOwnMethods();
		for (auto m : ms)
			Visit(m);
		
		// 모든 interface 에 대해 소멸자 thunk 함수 생성
		std::vector<ClassDecl*>& interfaces = node->GetInterfaces();
		for (auto intrface : interfaces)
		{
			EmitDtorThunkFunc(node, intrface);
		}
	}
	cur_cd_ = nullptr;
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(ExprNode* node)
{
	return node->Accept(this);
}

std::any dumlet::QBEIRGen::Visit(TypeNode* node)
{
	std::any result;
	std::string arr_size("0");
	// ArrayType 일 경우 length_expr_ 순회.
	if (node->GetType()->IsArrayTy())
	{
		ArrayType* aty = static_cast<ArrayType*>(node->GetType());
		if (aty->GetLengthExpr())
		{
			result = Visit(aty->GetLengthExpr());
			arr_size = GetResult(result, "invalid array length");
			arr_size.pop_back(); // 타입 떼어내기
		}
		else
		{
			arr_size = std::to_string(aty->GetLength());
		}

		// array size = type size * array size
		// %t0 =w mul array_type_size, arr_size
		std::string tmp_var = CreateTempVar();
		// 배열을 할당할 때, 포인터크기로 할당한다
		//b_os_ << INDENT_PRINT() << tmp_var << " =w mul " << aty->GetOriginTy()->GetSize() << ", " << arr_size << "\n";
		b_os_ << INDENT_PRINT() << tmp_var << " =w mul " << POINTER_SIZE << ", " << arr_size << "\n";
		result = tmp_var + "w";
	}
	else
		result = arr_size + "w";
	return result;
}

std::any dumlet::QBEIRGen::Visit(AssignNode* node)
{
	std::any result;

	std::string lhs_ptr, rhs;
	char lhs_ty, rhs_ty, ir_ty;

	EmitDbgLoc(node); // 디버그 정보 출력

	if (!node->GetLHS())
		assert(0 && "invalid lhs");
	result = Visit(node->GetLHS());
	lhs_ptr = GetResult(result, "invalid lvalue");

	if (sema_->context_->arc_enabled())
	{ // ARC 처리
		if (node->DoArc())
		{
			std::string arc_tmp_var = CreateTempVar();
			std::string arc_tmp_lhs = GetDeref(lhs_ptr);
			arc_tmp_lhs.pop_back();
			if (arc_tmp_lhs != "0")
				b_os_ << INDENT_PRINT() << arc_tmp_var << " =w call $decref(w " << arc_tmp_lhs << ")\n";
		}
	}

	lhs_ty = lhs_ptr.back();
	lhs_ptr.pop_back(); // detach type


	if (!node->GetRHS())
		assert(0 && "invalid rhs");
	std::string named_var;
	result = Visit(node->GetRHS());
	named_var = GetResult(result, "invalid rvalue");
	rhs = GetDeref(named_var);
	rhs_ty = rhs.back();
	rhs.pop_back();
	if (!IsPtrIRTy(lhs_ty))
		assert(0 && "invalid store type");
	ir_ty = ConvertPtrToCanIRTy(lhs_ty);

	if (sema_->context_->arc_enabled())
	{ // ARC 처리
		if (node->DoArc() && rhs != "0")
		{
			std::string arc_tmp_var = CreateTempVar();
			b_os_ << INDENT_PRINT() << arc_tmp_var << " =w call $incref(w " << rhs << ")\n";
		}
	}
	
	b_os_ << INDENT_PRINT() << "store" << ir_ty << " " << rhs << ", " << lhs_ptr << "\n";

	return std::any();
}

std::any dumlet::QBEIRGen::Visit(OpAssignNode* node)
{
	std::any result;

	std::string lhs_ptr, lhs, rhs_ptr, rhs, result_temp_var, op;
	char lhs_ptr_ty, lhs_ty, rhs_ty, ir_ty;

	EmitDbgLoc(node); // 디버그 정보 출력

	// lhs
	if (!node->GetLHS())
		assert(0 && "invalid lhs");
	result = Visit(node->GetLHS());
	lhs_ptr = GetResult(result, "invalid lvalue");
	lhs = GetDeref(lhs_ptr);
	lhs_ty = lhs.back();
	lhs_ptr_ty = lhs_ptr.back();
	lhs.pop_back();
	lhs_ptr.pop_back();

	// rhs
	if (!node->GetRHS())
		assert(0 && "invalid rhs");
	result = Visit(node->GetRHS());
	rhs_ptr = GetResult(result, "invalid rvalue");
	rhs = GetDeref(rhs_ptr);
	rhs_ty = rhs.back();
	rhs.pop_back();

	// type
	if (!IsPtrIRTy(lhs_ptr_ty))
		assert(0 && "invalid store type");
	ir_ty = ConvertPtrToCanIRTy(lhs_ty);

	// op
	if (IsFloatIRTy(lhs_ty) || IsFloatIRTy(rhs_ty))
		op = op_to_float_ir[(int)node->GetOp()];
	else
		op = op_to_int_ir[(int)node->GetOp()];
	if (op.empty())
		assert(0 && "empty op");

	result_temp_var = CreateTempVar();
	b_os_ << INDENT_PRINT() << result_temp_var << " =" << std::string(1, ir_ty) << " " << op << " " << lhs << ", " << rhs << "\n";

	b_os_ << INDENT_PRINT() << "store" << ir_ty << " " << result_temp_var << ", " << lhs_ptr << "\n";
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(CastNode* node)
{
	std::any result;
	std::string cast_to, cast_from;
	char ir_ty;
	
	Type* to_ty = node->GetCastType()->GetType();
	if (to_ty->IsArrayTy() || to_ty->IsStringTy())
		assert(0 && "invalid type casting");
	

	result = Visit(node->GetExpr());
	if (to_ty->GetName() == "object.")
		return result; // class => object 캐스팅이면 아무것도 안함

	cast_from = GetResult(result, "invalid rvalue");
	cast_from = GetDeref(cast_from);
	cast_from.pop_back();
	cast_to = CreateTempVar();
	ir_ty = ConvertType(to_ty);

	if (to_ty->IsClassTy() &&
		node->GetCastType()->GetType()->IsClassTy())
	{
		/*
		interface 타입으로 캐스팅 시 this 포인터 위치 조정

		경우의 수
			=> (base_class_ty)class_instance : base class 로 upcasting. 아무 처리도 안함.
			=> (interface_ty)class_instance : interface type 으로 upcasting. vtable this pointer 를 재조정 해야 함.
				
		(derived_class_ty)interface_instacne : 오류. 앞의 문법 검사 과정에서 걸러짐.
		*/
		
		TypeEvaluator te(sema_->context_);
		Type* from_ty = te.Evaluate(node->GetExpr());
		if (!from_ty)
			assert(0 && "invalid cast type");
		
		// base class 로 up casting 일 경우에는 아무것도 안함.
		if (static_cast<ClassType*>(from_ty)->IsKindOfBaseClassTy(static_cast<ClassType*>(to_ty)))
			return result;
		
		// interface type 으로 upcasting.
		// ClassDecl 에서 interface 의 index 를 통해 vtable this offset 계산
		// %t1 =w add %bb0, -12
		ClassDecl* from_cd = sema_->context_->FindClassDecl(from_ty->GetName());
		ClassDecl* to_cd = sema_->context_->FindClassDecl(to_ty->GetName());
		int intface_index = from_cd->GetInterfaceIndex(to_cd) + 1;

		b_os_ << INDENT_PRINT() << cast_to << " =w add " << cast_from << ", " << intface_index * -4 << "\n";
	}
	else
	{ // 기본타입일 경우에는 cast 명령어 방출
		b_os_ << INDENT_PRINT() << cast_to << " =" << std::string(1, ir_ty) << " cast " << cast_from << "\n";
	}
	
	result = cast_to + std::string(1, ir_ty);
	
	return result;
}

std::any dumlet::QBEIRGen::Visit(BinaryOpNode* node)
{
	if (OpKindUtil::IsLogicalOp(node->GetOp()) || OpKindUtil::IsCondOp(node->GetOp()))
	{
		// Preserve short-circuit evaluation even when the result is a value.
		BoolLiteralNode yes(true), no(false);
		return EmitChoice(node, &yes, &no);
	}
	return EmitBinary(node);
}

std::string dumlet::QBEIRGen::EmitBinary(BinaryOpNode* node)
{

	// QBE BinaryOpNode 구현
	std::any result;
	std::string lhs, rhs, result_temp_var, op;
	char ret_ty, lhs_ty, rhs_ty;

	result = Visit(node->GetLHS());
	lhs = GetResult(result, "error for binary operator");
	lhs = GetDeref(lhs);
	lhs_ty = lhs.back();
	lhs.pop_back();

	result = Visit(node->GetRHS());
	rhs = GetResult(result, "error for binary operator");
	rhs = GetDeref(rhs);
	rhs_ty = rhs.back();
	rhs.pop_back();

	// TODO : lhs, rhs 타입이 다르면 ext 명령어를 추가하여 확장 해야 함.
	// 일단은 rhs type 으로 통일
	ret_ty = rhs_ty;

	if (IsFloatIRTy(lhs_ty) || IsFloatIRTy(rhs_ty))
		op = op_to_float_ir[(int)node->GetOp()];
	else
		op = op_to_int_ir[(int)node->GetOp()];
	if (op.empty())
		assert(0 && "empty op");
	
	result_temp_var = CreateTempVar();
	if (OpKindUtil::IsCondOp(node->GetOp()))
	{
		b_os_ << INDENT_PRINT() << result_temp_var << " =w " << op << ret_ty << " " << lhs << ", " << rhs << "\n";
		ret_ty = 'w';
	}
	else
		b_os_ << INDENT_PRINT() << result_temp_var << " =" << ret_ty << " " << op << " " << lhs << ", " << rhs << "\n";

	return result_temp_var + ret_ty;
}

std::any dumlet::QBEIRGen::Visit(CondExprNode* node)
{
	return EmitChoice(node->GetCond(), node->GetThenExpr(), node->GetElseExpr());
}

std::string dumlet::QBEIRGen::EmitChoice(ExprNode* cond, ExprNode* then_expr, ExprNode* else_expr)
{
	const int then_bb = BB_COUNT++;
	const int else_bb = BB_COUNT++;
	const int join_bb = BB_COUNT++;
	EmitCondExpr(cond, then_bb, else_bb);

	// Each path defines the same temporary. QBE's SSA pass merges the
	// definitions even if a nested expression introduced additional blocks.
	const auto temp = CreateTempVar();
	auto branch = [&](int bb, ExprNode* expr) {
		b_os_ << "@l" << bb << "\n";
		auto result = Visit(expr);
		auto value = GetDeref(GetResult(result, "missing conditional value"));
		const char type = value.back();
		value.pop_back();
		b_os_ << INDENT_PRINT() << temp << " =" << type << " copy " << value << "\n";
		b_os_ << INDENT_PRINT() << "jmp @l" << join_bb << "\n";
		return type;
	};
	const char result_type = branch(then_bb, then_expr);
	branch(else_bb, else_expr);
	b_os_ << "@l" << join_bb << "\n";
	return temp + result_type;
}

std::any dumlet::QBEIRGen::Visit(FuncCallNode* node)
{
	std::any result;

	std::vector<std::string> avs, op_loads;
	std::string op_call, func_name, ret_var, class_ptr;
	bool is_class_member = false;
	FunctionDecl* call_fd = nullptr;

	std::string vtable_pptr, vtable_ptr, func_ptr;
	int func_index;
	int vtable_offset = -VTABLE_OFFSET;
	ClassDecl* mcd;
	
	// Closure 는 우선 처리
	if (node->GetClosureVarDecl())
	{
		VarDecl* closure_vd = node->GetClosureVarDecl();
		call_fd = GetClosureFDFromVD(closure_vd);
	}
	else if (node->GetFuncDecl())
	{
		call_fd = node->GetFuncDecl();
	}
	else
		assert(0 && "invalid call");


	// 소멸자는 특별하게 처리
	if (call_fd->IsDtor())
	{ 
		func_name = call_fd->GetMangledName();
	}
	// vtable, this 접근 출력
	else if (node->GetFuncExpr()->GetNodeKind() == EAstNodeKind::eMemberRefNode)
	{
		/*
		+----------------------+ -20
		| vtable ...		   |
		+----------------------+ -16
		| vtable2 addr		   |
		+----------------------+ -12 <-- 첫번째 VTABLE 의 offset 위치
		| vtable1 addr		   |
		+----------------------+ -8
		| type info 		   |
		+-----------+----------+ -4
	  31| refcnt    |16 vt num |0
		+-----------+----------+ 0 <-- vmalloc return address
		| data section	 	   |
		+     ...			   +
		*/
		/*
		class 멤버 함수 호출
			- class 멤버 함수는 vtable 의 pointer 를 통해 호출
				ex) aa.foo();

				==> IR 변환
				%t0 =w loadw %aa	# class ptr
				%t1 =w add %t0, -VTABLE_OFFSET  # vtable pointer pointer 얻음
				%t2 =w loadw %t1	# vtable pointer 얻음
				%t3 =w add %t2, 4	# vtable 에서 offset 만큼 이동해서 function pointer 얻어옴

				%t4 =w call %t3(w %t0)	# 함수 호출

			- 일반 함수는 함수의 이름으로 호출
				%t0 =w $printf(w $glo, w %ss)
		*/
		mcd = call_fd->GetMotherClass();

		// class pointer 에서 vtable pointer pointer 얻기
		result = Visit(node->GetFuncExpr());
		class_ptr = GetResult(result, "invalid function name");
		avs.push_back(class_ptr); // %this
		class_ptr.pop_back();
		vtable_pptr = CreateTempVar();
		b_os_ << INDENT_PRINT() << vtable_pptr << " =w add " << class_ptr << ", " << vtable_offset << "\n";
		// vtable pointer pointer 에서 vtabel pointer 얻기
		vtable_ptr = CreateTempVar();
		b_os_ << INDENT_PRINT() << vtable_ptr << " =w loadw " << vtable_pptr << "\n";
		// vtable pointer 에서 함수 pointer 얻기
		func_ptr = CreateTempVar();
		func_index = mcd->GetMethodIndex(call_fd->GetMangledName());
		if (func_index < 0)
			assert(0 && "invalid function name");
		b_os_ << INDENT_PRINT() << func_ptr << " =w add " << vtable_ptr << ", " << func_index * 4 << "\n";
		func_name = func_ptr;

		is_class_member = true;
	}
	else if (node->GetFuncExpr()->GetNodeKind() == EAstNodeKind::eVariableNode)
	{
		VariableNode* vn = static_cast<VariableNode*>(node->GetFuncExpr());
		if (vn->GetThis())
		{
			/*
			class 멤버 함수 안에서 형제 class 멤버 함수를 호출

			ex)
				class AA
				{
					void hi() {}
					void hello()
					{
						hi();	// 자체 멤버 함수 호출 IR 변환
								// this.hi(); 와 동등
					}
				};

				====> IR 변환
				%t1 =w add %this, -VTABLE_OFFSET	# vtable pointer pointer 얻음
				%t2 =w loadw %t1		# vtable pointer 얻음
				%t3 =w add %t2, 4		# vtable 에서 offset 만큼 이동해서 function pointer 얻어옴

				%t4 =w call %t3(w %this)		# 함수 호출
			*/
			mcd = cur_cd_;

			class_ptr = "%this";

			vtable_pptr = CreateTempVar();
			b_os_ << INDENT_PRINT() << vtable_pptr << " =w add %this, "<< vtable_offset << "\n";

			vtable_ptr = CreateTempVar();
			b_os_ << INDENT_PRINT() << vtable_ptr << " =w loadw " << vtable_pptr << "\n";

			func_ptr = CreateTempVar();
			func_index = mcd->GetMethodIndex(node->GetFuncDecl()->GetMangledName());
			if (func_index < 0)
				assert(0 && "invalid function name");
			b_os_ << INDENT_PRINT() << func_ptr << " =w add " << vtable_ptr << ", " << func_index * 4 << "\n";
			func_name = func_ptr;

			avs.push_back(class_ptr + "w");
			is_class_member = true;
		}
		else
			func_name = call_fd->GetMangledName();
	}
	else
		assert(0 && "ArreyRefNode call");

	// return 출력
	char ret_ty = ConvertType(call_fd->GetReturnTypeNode()->GetType());

	// arguments 수집
	auto args = node->GetArgs()->GetExprs();
	for (auto arg : args)
	{
		result = Visit(arg);
		std::string res = GetResult(result, "invalid arg");
		avs.push_back(res);
	}

	ret_var = EmitFuncCall(ret_ty, func_name, avs, is_class_member);

	result = ret_var + ret_ty;

	return result;
}


std::any dumlet::QBEIRGen::Visit(ArrayRefNode* node)
{
	/*
	#===========================================
	// 예제 소스
	int[] a;
	a = new int[3];
	a[1] = 2;
			
	# IR ---------------------------------------
	# qbe ir 에서 변수에 pointer 타입은 없다. 
	# 단지 loadw 명령어가 dereferencing 을 할 뿐이다.
	# loadw %t0 라고 하면 %t0 의 타입이 무엇이든간에 포인터로 취급하여 
	# 해당하는 assembly 표현을 만들어 낸다.
	%a =w alloc4 4			# %a 는 pointer 로 취급. offset 이 저장됨.
	%t0 =w $vmalloc(w 12)	# %t0 에 offset 이 들어감.
	storew %t0, %a
	%t1 =w loadw %a			# %a 의 포인터를 불러온다.
	%t2 =w add %t1, 4		# a[1]
	storew $2, %t2			# a[1] = 2
	#===========================================
	
	
	int[][] a;
	...
	a[2][3] = 10; // 일 때 ArrayRefNode 는 아래와 같이 구성된다.
	// 따라서 Visit() 를 통해 부모 Node 부터 emit 하고 와야 한다.
	
	// AST Node 구성
	VariableNode : a
	+-- ArrayRefNode : [2]
		+-- ArrayRefNode : [3]
	
	// 다차원 배열의 주소 계산
	int[2][3][4] a;
	0                             23
	|++++/++++/++++|++++/++++/++++|
					^         ^
					a[1] 의 위치
							  a[1][2] 의 위치
	다차원 배열에서 가장 상위 차원의 배열의 step 크기는 하위 차원의 step 크기에 영향을 받는다.
	위의 예에서 a의 근원 타입이 int 이지만 a[1] 은 3*4*sizeof(int) 의 크기를 갖는다.
	컴파일러는 a[1] 이 3차원 배열의 첫번째 차원 접근이라는 사실을 알고 있다.
	따라서 하위 차원의 크기를 먼저 계산하여 현재 index 와 곱셈을 하여 offset 을 구해야 한다.
	a[1][2] 의 경우 'a[1] 까지의 offset * (index 2 * (하위 차원 크기 4 * sizeof(int)))' 처럼 되어야 한다.
	배열의 차원에 접근 할 때마다 주소 계산 코드가 들어가겠지만, constant folding 최적화가 들어가면 최종적으로 계산은 사라질 수 있다.
	*/
	std::any result;

	VarDecl* vd;
	ArrayType* aty;
	int step_size;
	std::string temp_var, offset_var, arr_var, arr_idx_var;
	char ir_ty;

	
	// 이 배열의 선언에서 타입정보를 얻는다.
	vd = node->GetVarDecl();
	if (!vd)
		assert(0 && "can't find array definition.");
	if (!vd->GetType()|| !vd->GetType()->IsArrayTy())
		assert(0 && "invalid array type");
	aty = static_cast<ArrayType*>(vd->GetType());
	// 배열의 step size 를 얻는다.
	
	step_size = aty->GetStep(node->GetDimension()) * 4;
		
	temp_var = CreateTempVar(); // 배열 dereference 임시 변수
	offset_var = CreateTempVar(); // 배열 index 를 담을 임시 변수

	// 배열 접근 표현 얻기
	result = Visit(node->GetNameExpr());
	arr_var = GetResult(result, "error on array reference");
	arr_var = GetDeref(arr_var);
	arr_var.pop_back(); // type 분리

	// 배열 index 표현 얻기
	// a[b+c+10] 이런 표현도 가능하기 때문에, 먼저 배열 index 를 emit 하여 결과를 받는다.
	result = Visit(node->GetIndexExpr());
	arr_idx_var = GetResult(result, "error on array reference");
	arr_idx_var = GetDeref(arr_idx_var);
	arr_idx_var.pop_back();

	b_os_ << INDENT_PRINT() << offset_var << " =w mul " << arr_idx_var << ", " << std::to_string(step_size) << "\n";
	b_os_ << INDENT_PRINT() << temp_var << " =w add " << arr_var << ", " << offset_var << "\n";

	ir_ty = ConvertType(aty);

	if (aty->GetDimension() == node->GetDimension())
		temp_var += std::string(1, ConvertCanToPtrIRTy(ir_ty)); // pointer
	else
		temp_var += std::string(1, ir_ty); // pointer

	result = temp_var;

	return result;
}

std::any dumlet::QBEIRGen::Visit(VariableNode* node)
{
	std::any result;

	if (node->GetVarDecl())
	{
		// local variables
		std::string temp_var, named_var;
		char can_ty, ptr_ty;

		can_ty = ConvertType(node->GetVarDecl()->GetType()); // 원본 타입
		named_var = CreateVarName(node);

		if (node->GetThis())
		{
			/*
			class {
				int a;
				int b;
				void foo() {
					b = 10; // 이 부분을 IR 로 변환
				}
			};

			==>
			%b =w add %this, 4; # offset 설정
			*/
			if (!node->GetMotherClass())
				assert(0 && "can't find mother class for VariableNode");
			ClassDecl* cd = node->GetMotherClass();
			int offset = -1;
			if (node->GetName() == "this")
				offset = 0;
			else
				offset = cd->GetFieldOffset(node->GetName());
			if (offset < 0)
				assert(0 && "invalid offset");
			b_os_ << INDENT_PRINT() << named_var << " =w add %this, " << offset << "\n";
		}

		if ((node->GetVarDecl()->IsParam() && 
			node->GetVarDecl()->GetType()->IsClassTy()) ||
			node->GetName() == "this") // this 직접 호출시 load 가 한번더 추가 되는 문제를 회피하기 위해 추가
		{
			result = named_var + std::string(1, can_ty);
		}
		else
		{
			ptr_ty = ConvertCanToPtrIRTy(can_ty);
			result = named_var + std::string(1, ptr_ty);
		}
	}
	else
		assert(0 && "invalid variable");
	
	return result;
}

std::any dumlet::QBEIRGen::Visit(MemberRefNode* node)
{
	std::any result;

	if (node->GetEnumDecl())
	{
		std::string item_name, item_value;

		EnumDecl* ed = node->GetEnumDecl();
		item_name = node->GetName();
		EnumConstantNode* ecn = ed->GetEnum(item_name);
		if (!ecn)
			assert(0 && "invalid enum name");

		result = Visit(ecn->GetValue());
		item_value = GetResult(result, "invalid enum");
		result = item_value;
	}
	else 
	{
		std::string parent_ptr, memref_ptr;
		VarDecl* vd;
		ClassDecl* mcd; // mother class
		int offset;

		// 1. 부모 pointer 얻기
		result = Visit(node->GetParentExpr());
		parent_ptr = GetResult(result, "invalid lvalue");
		parent_ptr = GetDeref(parent_ptr);
		parent_ptr.pop_back();

		// 2. VarDecl 에서 ClassDecl 을 얻는다.
		if (!node->GetVarDecl())
		{
			if (!node->IsFuncCall())
				assert(0 && "can't find VarDecl");

			result = parent_ptr + "w";
			return result;
		}

		mcd = node->GetVarDecl()->GetMotherClass();

		// 3. ClassDecl::GetFieldOffset() 을 통해 offset 을 얻는다.
		offset = mcd->GetFieldOffset(node->GetName());

		// 4. 상위 단계에서 얻은 offset 과 현재 offset 을 더한다.
		// 상위 객체의 포인터, offset
		memref_ptr = CreateVarName(node, parent_ptr);
		// %a =w add %ptr, offset
		b_os_ << INDENT_PRINT() << memref_ptr << " =w add " << parent_ptr << ", " << offset << "\n";


		// 5. 결과 ptr 반환
		VarDecl* field_vd = mcd->GetField(node->GetName());

		char ir_ty = ConvertType(field_vd->GetType());
		result = memref_ptr + std::string(1, ConvertCanToPtrIRTy(ir_ty));
	}

	return result;
}

std::any dumlet::QBEIRGen::Visit(IntegerLiteralNode* node)
{
	std::any result;

	// 상위 노드에서 변수의 타입이 필요한 경우를 위해서 뒤에 타입 정보를 붙여서 내보냄.
	std::string imm = std::to_string(node->GetValue()) + "w";
	
	result = imm;
	return result;
}

std::any dumlet::QBEIRGen::Visit(FloatLiteralNode* node)
{
	std::any result;

	// 2.0 => s_2.0s
	std::string imm = "s_" + std::to_string(node->GetValue()) + "s";

	result = imm;
	return result;
}

std::any dumlet::QBEIRGen::Visit(StringLiteralNode* node)
{
	std::any result;

	result = std::string("$glo") + std::to_string(node->GetConstantIndex()) + "w";

	return result;
}

std::any dumlet::QBEIRGen::Visit(BoolLiteralNode* node)
{
	std::any result;

	std::string b = node->GetValue() ? "1w" : "0w";
	result = b;

	return result;
}

std::any dumlet::QBEIRGen::Visit(NullLiteralNode* node)
{
	std::any result;

	std::string b = "0w";
	result = b;

	return result;
}

std::any dumlet::QBEIRGen::Visit(UnaryOpNode* node)
{
	if (node->GetOp() == EBinOpKind::eLogicalNot)
	{
		BoolLiteralNode yes(true), no(false);
		return EmitChoice(node->GetExpr(), &no, &yes);
	}
	auto result = Visit(node->GetExpr());
	auto value = GetDeref(GetResult(result, "missing unary operand"));
	if (node->GetOp() == EBinOpKind::ePlus)
		return value;

	const char type = value.back();
	value.pop_back();
	const auto temp = CreateTempVar();
	switch (node->GetOp())
	{
	case EBinOpKind::eBitNot:
		b_os_ << INDENT_PRINT() << temp << " =w xor " << value << ", -1\n";
		break;
	case EBinOpKind::eMinus:
		if (IsFloatIRTy(type))
			b_os_ << INDENT_PRINT() << temp << " =s mul " << value << ", s_-1.0\n";
		else
			b_os_ << INDENT_PRINT() << temp << " =w neg " << value << "\n";
		break;
	default:
		throw DumletSemaException(node->GetToken(), "Unsupported unary operator.");
	}
	return temp + type;
}

std::any dumlet::QBEIRGen::Visit(SuffixOpNode* node)
{
	// Evaluate the address only once, including any index or call side effects.
	auto result = Visit(node->GetExpr());
	auto address = GetResult(result, "missing postfix operand");
	const auto old_value = GetDeref(address);
	address.pop_back();
	const auto temp = CreateTempVar();
	const auto& op = op_to_int_ir[(int)node->GetOp()];
	b_os_ << INDENT_PRINT() << temp << " =w " << op << " " << old_value.substr(0, old_value.size() - 1) << ", 1\n";
	b_os_ << INDENT_PRINT() << "storew " << temp << ", " << address << "\n";
	return old_value;
}

std::any dumlet::QBEIRGen::Visit(NewOpNode* node)
{
	std::any result;
	std::string alloc_var;
	Type* ty;
	
	if (!node->GetTypeExpr())
		assert(0 && "invalid new operator type");
	if (node->GetTypeExpr()->GetNodeKind() != EAstNodeKind::eTypeNode)
		assert(0 && "invalid new operator type");
	ty = static_cast<TypeNode*>(node->GetTypeExpr())->GetType();

	alloc_var = CreateTempVar();
	if (ty->IsClassTy())
	{
		// class 의 경우 size 가 고정되어 있으므로 미리 계산된 크기로 메모리를 할당한다.
		// data 섹션이 없는 class 라도 dummy 4byte 를 할당하여 vtable 에 접근 가능하도록 한다.
		int alloc_size = ty->GetSize();
		if (alloc_size == 0)
			alloc_size = 4;

		ClassDecl* cd = sema_->context_->FindClassDecl(ty->GetName());
		b_os_ << INDENT_PRINT() << alloc_var << " =w call $vmalloc(w " << alloc_size << ", w " << (1 + cd->GetInterfaces().size()) << ")\n";

		// 인스턴스에 vtable pointer 저장
		if (static_cast<ClassType*>(ty)->HasMethods())
		{
			/*
			+----------------------+ -20
			| vtable ...		   |
			+----------------------+ -16
			| vtable2 addr		   |
			+----------------------+ -12
			| vtable1 addr		   |
			+----------------------+ -8
			| type info 		   |
			+-----------+----------+ -4
		  31| refcnt    |16 vt num |0
			+-----------+----------+ <-- vmalloc return address
			| data section	 	   |
			+     ...			   +
			*/

			// 인스턴스에 vtable pointer 저장
			//		%t2 =w add %t0, -12        # vtable 저장 위치 계산
			//		storew $AA.vtable, %t2    # vtable 저장
			/*std::string tmp_var = CreateTempVar();
			b_os_ << INDENT_PRINT() << tmp_var << " =w add " << alloc_var << ", -12\n";
			b_os_ << INDENT_PRINT() << "storew $" << ty->GetName() << ".vtable, " << tmp_var << "\n";*/
			EmitVtableOffsetStore(alloc_var, ty->GetName());

			// 생성자 호출
			if (node->GetCtorDecl())
			{
				ExprListNode* el = static_cast<ExprListNode*>(node->GetInitExpr());
				if (el->GetExprListKind() == ExprListNode::EExprListNodeKind::eArguments)
				{
					std::string op_call, ret_var;
					std::vector<std::string> avs, op_loads;

					FunctionDecl* ctor = node->GetCtorDecl();

					avs.push_back(alloc_var + "w"); // this pointer
					auto args = el->GetExprs();
					for (auto arg : args)
					{
						result = Visit(arg);
						std::string res = GetResult(result, "invalid arg");
						avs.push_back(res);
					}

					ret_var = EmitFuncCall(GetPtrIRTy(), ctor->GetMethodName(), avs, false); // 생성자를 직접 호출
				}
			}
		}
	}
	else if (ty->IsArrayTy()) {
		// 배열 타입의 경우 할당시, 변수에 따라 가변크기의 메모리를 할당할 수 있으므로 그에 해당하는 처리를 한다.
		// ex) new int[a + b]; // 변수 a, b 의 값에 따라 가변 크기의 메모리를 할당한다.
		std::string array_alloc_size;
		result = Visit(node->GetTypeExpr());
		array_alloc_size = GetResult(result, "invalid array size");
		array_alloc_size.pop_back();

		/*
		* TODO : 여기에 array 할당 정보에 대한 type description 추가하기
		*		아래 참고
		+----------------------+ -8
		| type info 		   |--------->|array depth | depth 0 size| depth 1 size | ...
		+-----------+----------+ -4
      31| refcnt    |16 vt num |0
		+-----------+----------+ <-- vmalloc return address
		| data section	 	   |
		+     ...			   +
		*/
		b_os_ << INDENT_PRINT() << alloc_var << " =w call $vmalloc(w " << array_alloc_size << ", w 0)\n";

		// 배열일 경우 배열 초기화 표현식이 있으면 초기화 코드 추가
		if (node->GetInitExpr())
		{
			// 각 초기화 원소의 offset 을 계산 해야 함.
			ArrayType* aty = static_cast<ArrayType*>(ty);
			EmitArrayInit(aty, static_cast<ExprListNode*>(node->GetInitExpr()), alloc_var, 1, 0);
		}
	}
	else
		assert(0 && "invalid NewOpNode");

	result = alloc_var + "w";

	return result;
}

std::any dumlet::QBEIRGen::Visit(DeleteOpNode* node)
{
	/*
	* delete 문은 먼저 삭제 대상이 클래스인지 조사하여 소멸자 호출 여부를 결정한다.
	* 만약 object 타입이라 문장에서 바로 소멸자 호출 여부를 판별할 수 없을 때는
	* 내장함수 vtnum() 을 이용하여 소멸자를 호출 한다.
	*/

	std::any result;
	std::string del_var_ptr, del_var, free_var, ret_var;
	bool call_dtor = false;
	bool is_interface = false;
	LHSNode* del_expr = nullptr; // 삭제할 변수

	// object 타입일 경우 if 문 생성에 필요한 변수들
	bool is_objtype = false;
	int then_bb_num = 0, exit_bb_num = 0;
	std::string then_bb, exit_bb;

	// 삭제 변수 순회
	result = Visit(node->GetExpr());
	del_var_ptr = GetResult(result, "invalid delete operation");
	del_var = GetDeref(del_var_ptr);

	if (node->GetExpr()->GetNodeKind() == EAstNodeKind::eVariableNode ||
		node->GetExpr()->GetNodeKind() == EAstNodeKind::eArrayRefNode ||
		node->GetExpr()->GetNodeKind() == EAstNodeKind::eMemberRefNode)
	{
		// DeleteOpNode::expr 이 가질 수 있는 노드 종류 
		//		VariableNode
		//		ArrayRefNode
		//		MemberRefNode
		del_expr = static_cast<LHSNode*>(node->GetExpr());
		if (del_expr->GetVarDecl()->GetType()->IsClassTy())
			call_dtor = true;
		else if (del_expr->GetVarDecl()->GetType()->IsObjectTy()) {
			if (!del_expr->GetVarDecl()->GetType()->IsArrayTy())
			{
				call_dtor = true;
				is_objtype = true;

				/*
				object 인 경우 소멸자 호출 여부를 판별하는 코드를 삽입 하기
					object 타입일 경우, array 혹은 class 타입일 수 있다.
					ffi 함수 vtnum() 으로 판별할 수 있다.
					0 : array
					1 이상 : class

				// 아래 코드를 IR 로 출력
				if (vtnum(aa) > 0)
					~AA(); // 소멸자 호출
				====>
					%t9 =w call $vtnum.io(w %t10)
					%t11 =w csgtw %t9, 0
					jnz %t11, @l3, @l4
				@l3
					# 이 부분에 소멸자 호출 코드 방출
				@l4
				*/
				std::string vtnum_tmp_var = CreateTempVar();
				std::string vtnum_del_var = del_var;
				vtnum_del_var.pop_back();
				b_os_ << INDENT_PRINT() << vtnum_tmp_var << " =w call $vtnum(w " << vtnum_del_var << ")\n";
				std::string tmp_var = CreateTempVar();
				b_os_ << INDENT_PRINT() << tmp_var << " =w csgtw " << vtnum_tmp_var << ", 0\n";
				then_bb_num = BB_COUNT++;
				exit_bb_num = BB_COUNT++;
				then_bb = "@l" + std::to_string(then_bb_num);
				exit_bb = "@l" + std::to_string(exit_bb_num);
				b_os_ << INDENT_PRINT() << "jnz "<< tmp_var << ", " << then_bb << ", " << exit_bb << "\n";
				b_os_ << then_bb << "\n";
				
			}
		}
		
	}
	else
		assert(0 && "invalid delete object");

	// 1. 소멸자 호출. 소멸자는 대상이 class 일 때만 호출해야 한다.
	if (call_dtor)
	{
		std::string op_call, func_name;
		std::vector<std::string> avs, op_loads;
		
		FunctionDecl* dtor = node->GetDtorDecl();
		if (!dtor && is_objtype == false)
		{ // 소멸자가 지정되지 않는경우 interface 가 아닌지 조사하여 인터페이스 소멸자 thunk를 호출하도록 한다.
			VarDecl* vd = del_expr->GetVarDecl();
			if (!vd->GetType()->IsClassTy())
				assert(0 && "invalid class type");
			ClassType* cty = static_cast<ClassType*>(vd->GetType());
			
			if (!cty->IsInterface())
				assert(0 && "invalid class type");

			// vtable 에 접근하여 소멸자 thunk 호출
			/*
			class 멤버 함수 호출
				- class 멤버 함수는 vtable 의 pointer 를 통해 호출
					ex) aa.foo();

					==> IR 변환
					%t0 =w loadw %aa	# class ptr
					%t1 =w add %t0, -VTABLE_OFFSET  # vtable pointer pointer 얻음
					%t2 =w loadw %t1	# vtable pointer 얻음
					%t3 =w add %t2, 4	# vtable 에서 offset 만큼 이동해서 function pointer 얻어옴

					%t4 =w call %t3(w %t0)	# 함수 호출

				- 일반 함수는 함수의 이름으로 호출
					%t0 =w $printf(w $glo, w %ss)
			*/
			std::string vtable_pptr, vtable_ptr, func_ptr;
			int func_index;
			int vtable_offset = -VTABLE_OFFSET;
			ClassDecl* mcd = nullptr; 

			mcd = cty->GetClassDecl();

			// class pointer 에서 vtable pointer pointer 얻기
			avs.push_back(del_var); // %this
			del_var.pop_back();
			vtable_pptr = CreateTempVar();
			b_os_ << INDENT_PRINT() << vtable_pptr << " =w add " << del_var << ", " << vtable_offset << "\n";
			// vtable pointer pointer 에서 vtabel pointer 얻기
			vtable_ptr = CreateTempVar();
			b_os_ << INDENT_PRINT() << vtable_ptr << " =w loadw " << vtable_pptr << "\n";
			// vtable pointer 에서 함수 pointer 얻기
			func_ptr = CreateTempVar();
			func_index = mcd->GetOwnMethods().size(); // 항상 마지막 멤버 함수가 소멸자 thunk 함수 이다.
			if (func_index < 0)
				assert(0 && "invalid function name");
			b_os_ << INDENT_PRINT() << func_ptr << " =w add " << vtable_ptr << ", " << func_index * 4 << "\n";
			func_name = func_ptr;
			is_interface = true;
		}
		else
		{
			// vtable 에 접근하여 소멸자 호출
			// 본체 클래스 소멸자는 항상 vtable 의 첫번째 함수로 설정되어 있다.
			// 따라서 vtable 내에 첫번째 함수에 접근하여 호출한다.
			std::string vtable_pptr, vtable_ptr, func_ptr;
			int func_index;
			int vtable_offset = -VTABLE_OFFSET;

			// class pointer 에서 vtable pointer pointer 얻기
			avs.push_back(del_var); // %this
			del_var.pop_back();
			vtable_pptr = CreateTempVar();
			b_os_ << INDENT_PRINT() << vtable_pptr << " =w add " << del_var << ", "<< vtable_offset <<"\n";
			// vtable pointer pointer 에서 vtabel pointer 얻기
			vtable_ptr = CreateTempVar();
			b_os_ << INDENT_PRINT() << vtable_ptr << " =w loadw " << vtable_pptr << "\n";
			// vtable pointer 에서 함수 pointer 얻기
			func_name = vtable_ptr;
		}

		// 소멸자 호출
		ret_var = EmitFuncCall(GetPtrIRTy(), func_name, avs, true);
	}

	if (is_objtype)
		b_os_ << exit_bb << "\n";

	// 2. void vmfree() 호출로 메모리 해제
	free_var = CreateTempVar();
	b_os_ << INDENT_PRINT() << free_var << " =w call $vmfree(";
	if (is_interface)
	{
		b_os_ << "w " << ret_var << ")\n";
	}
	else
	{
		if (!call_dtor)
			del_var.pop_back();
		b_os_ << "w " << del_var << ")\n";
	}

	// 3. 메모리 삭제후 해야 할 후속 작업 수행
	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}

	return std::any();
}

std::any dumlet::QBEIRGen::Visit(ClosureNode* node)
{
	std::any result;
	if (node->GetNewClosureExpr())
		result = Visit(node->GetNewClosureExpr());
	return result;
}

std::any dumlet::QBEIRGen::Visit(BlockNode* node)
{
	cur_scope_ = node->GetScope();
	auto& vars = node->GetVarDecls();
	for (auto var : vars)
	{
		if (var)
			Visit(var);
	}

	auto& stmts = node->GetStmts();
	for (auto stmt : stmts)
	{
		if (!stmt)
			break;

		if (stmt->GetNodeKind() == EAstNodeKind::eBreakNode ||
			stmt->GetNodeKind() == EAstNodeKind::eReturnNode)
		{ 
			// loop 안에 있고, 중간에 loop 탈출이 있을 경우 뒤쪽의 명령어는 emit 하지 않음.
			Visit(stmt);

			// return 명령어가 block 중간에 나올 경우 ret 뒤에 BB 를 하나 추가한다.
			if (stmt->GetNodeKind() == EAstNodeKind::eReturnNode)
				if (stmt != stmts.back())
					b_os_ << "@l" << BB_COUNT++ << "\n";
			break;
		}
		
		Visit(stmt);
	}

	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(SwitchNode* node)
{
	/*
	switch-case 문은 cond 와 case label 을 비교하여,
	같으면 case 문 실행, 아니면 다음 case 문 비교를 진행한다.
	default case 이외에 모든 case 를 비교했을 때,
	맞는 대상이 없으면 default case 가 있는 경우 default case 로 jump 한다.
	만약 default case 가 없는 경우 exit bb 로 jump 한다.

	switch (a)
	{
		case 1:
		printf("1");
		break;

		case 2:
		printf("2");
		break;

		default:
		printf("default");
		break;
	}

	// ==== qbe ir 로 변환하면 대략 이런 코드 ==
	@lcmp1
		%t1 =w ceqw a, 1				# a 와 1 비교
		%t2 =w jnz %t1, @l1, @lcmp2		# 값이 1이면 @l1 으로, 아니면 @lcmp1 으로 점프
	@lcmp2
		%t3 =w ceqw a, 2				# a 와 2 비교
		%t2 =w jnz %t1, @l2, @ldefault
	@l1									# case 1 body
		... printf() ...
		jmp @l4							# jmp to exit
	@l2									# case 2 body
		... printf() ...
		jmp @l4							# jmp to exit
	@ldefault							# default body
		...
		jmp @l4							# jmp to exit
	@l4									# exit
		...
	*/

	std::any result;
	std::string cond_var;
	int exit_bb = -1;

	EmitDbgLoc(node); // 디버그 정보 출력

	// 1. Visit(cond) 를 통하여 조건절의 결과를 얻어 온다.
	result = Visit(node->GetCond());
	cond_var = GetResult(result, "error on switch cond");
	cond_var = GetDeref(cond_var);
	cond_var.pop_back(); // 타입 떼어냄

	// 2. 사전 작업 - 전체 case node 들을 순회하여 bb 번호를 할당 받는다.
	std::vector<CaseNode*>& cases = node->GetCases();
	for (auto cs : cases)
		cs->SetBBCount(BB_COUNT++);
	if (node->GetDefaultCase())
	{
		CaseNode* default_case = node->GetDefaultCase();
		default_case->SetBBCount(BB_COUNT++);
	}
	// 3. 전체 case label node 를 순회하며 bb 번호를 할당
	auto case_labels = node->GetAllLabels();
	for (auto lb : case_labels)
		lb->SetBBCount(BB_COUNT++);

	exit_bb = BB_COUNT++;
	break_bb_.push(exit_bb);

	// 비교문 생성
	// false 일 경우 jump 할 bb 목록 생성
	std::vector<int> false_bbs;
	for (int i = 1; i < case_labels.size(); i++)
		false_bbs.push_back(case_labels[i]->GetBBCount());
	if (node->GetDefaultCase())
	{ // default case 가 있는 경우 마지막 점프 위치로 default 를 설정
		CaseNode* default_case = node->GetDefaultCase();
		false_bbs.push_back(default_case->GetBBCount());
	}
	else // default case 가 없는 경우 탈출 bb 로 마지막 jump 위치 설정
		false_bbs.push_back(exit_bb);

	for (int i = 0; i < case_labels.size(); i++)
	{
		int true_bb, false_bb;
		std::string tmp_var, case_value;
		tmp_var = CreateTempVar();
		case_value = GetDeref(EmitCaseLabel(case_labels[i]->GetExprName()));
		case_value.pop_back();

		// 비교 일치시 jump 위치
		if (case_labels[i]->GetParentNode()->GetNodeKind() != EAstNodeKind::eCaseNode)
			assert(0 && "invalid case node");
		true_bb = static_cast<CaseNode*>(case_labels[i]->GetParentNode())->GetBBCount();
		b_os_ << INDENT_PRINT() << tmp_var << " =w ceqw " << cond_var << ", " << case_value << "\n";
		b_os_ << INDENT_PRINT() << "jnz " << tmp_var << ", @l" << true_bb << ", @l" << false_bbs[i] << "\n";
		if (i < case_labels.size()-1)
			b_os_ << "@l" << std::to_string(false_bbs[i]) << "\n";
	}

	// case body 생성
	// SwitchNode stores default separately for lookup, but fallthrough
	// must follow the original order, including a non-final default.
	auto* pending_default = node->GetDefaultCase();
	for (auto* cs : cases)
	{
		if (pending_default && pending_default->GetToken().begin < cs->GetToken().begin)
		{
			Visit(pending_default);
			pending_default = nullptr;
		}
		Visit(cs);
	}
	if (pending_default)
		Visit(pending_default);

	b_os_ << "@l" << exit_bb << "\n";
	break_bb_.pop();
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(CaseNode* node)
{
	cur_scope_ = node->GetScope();

	b_os_ << "@l" << std::to_string(node->GetBBCount()) << "\n";
	EmitDbgLoc(node); // 디버그 정보 출력
	for (auto* variable : node->GetVarDecls())
		Visit(variable);
	for (auto s : node->GetStmts())
		Visit(s);

	return std::any();
}

std::any dumlet::QBEIRGen::Visit(BreakNode* node)
{
	if (break_bb_.empty())
		throw DumletSemaException(node->GetToken(), "A break requires an enclosing loop or switch.");

	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	EmitDbgLoc(node); // 디버그 정보 출력
	b_os_ << INDENT_PRINT() << "jmp @l" << break_bb_.top() << "\n";
	b_os_ << "@l" << BB_COUNT++ << "\n";
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(ContinueNode* node)
{
	if (continue_bb_.empty())
		throw DumletSemaException(node->GetToken(), "A continue requires an enclosing loop.");

	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}
	EmitDbgLoc(node); // 디버그 정보 출력
	b_os_ << INDENT_PRINT() << "jmp @l" << continue_bb_.top() << "\n";
	b_os_ << "@l" << BB_COUNT++ << "\n";
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(ExprStmtNode* node)
{
	EmitDbgLoc(node); // 디버그 정보 출력

	if (node->GetExpr())
		return Visit(node->GetExpr());
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(ForNode* node)
{
	// ForNode IR 변환
	std::any result;

	cur_scope_ = node->GetScope();

	EmitDbgLoc(node); // 디버그 정보 출력
	// 1. init
	if (!node->GetInitVarDecls().empty())
	{
		for (auto init_vd : node->GetInitVarDecls())
			Visit(init_vd);
	}
	if (!node->GetInitExprs().empty())
	{
		for (auto init_expr : node->GetInitExprs())
			Visit(init_expr);
	}
	
	// 2. while loop
	const int cond_bb = BB_COUNT++;
	const int body_bb = BB_COUNT++;
	const int update_bb = BB_COUNT++;
	const int exit_bb = BB_COUNT++;

	b_os_ << "@l" << cond_bb << "\n";
	if (node->GetCond())
		EmitCondExpr(node->GetCond(), body_bb, exit_bb);
	else
		b_os_ << INDENT_PRINT() << "jmp @l" << body_bb << "\n";

	b_os_ << "@l" << body_bb << "\n";
	break_bb_.push(exit_bb);
	continue_bb_.push(update_bb);
	if (node->GetBody())
		Visit(node->GetBody());

	// A continue still executes the update, even if another path returns.
	b_os_ << "@l" << update_bb << "\n";
	if (node->GetInc())
		Visit(node->GetInc());
	b_os_ << INDENT_PRINT() << "jmp @l" << cond_bb << "\n";
	break_bb_.pop();
	continue_bb_.pop();
	b_os_ << "@l" << exit_bb << "\n"; // loop bb
	
	return std::any();
}

std::any dumlet::QBEIRGen::Visit(IfNode* node)
{
	std::any result;

	bool bkret = false;
	int bbcnt = BB_COUNT;
	BB_COUNT += 3;

	EmitDbgLoc(node); // 디버그 정보 출력
	if (node->GetCond())
		EmitCondExpr(node->GetCond(), bbcnt, bbcnt+1);

	// then bb 생성
	b_os_ << "@l" << bbcnt << "\n";
	if (node->GetThenBody()) 
	{
		Visit(node->GetThenBody());
		if (node->GetElseBody() && !HasReturnOrBreak(node->GetThenBody()))
		{ // 중간에 return 이 없을경우 exit bb 로 점프
			b_os_ << INDENT_PRINT() << "jmp " << "@l" << bbcnt + 2 << "\n";
		}
	}

	// else or exit bb 생성
	b_os_ << "@l" << bbcnt + 1<< "\n";
	if (node->GetElseBody()) 
	{
		Visit(node->GetElseBody());
		// exit bb 생성
		b_os_ << "@l" << bbcnt + 2 << "\n";
	}

	return std::any();
}


std::any dumlet::QBEIRGen::Visit(ReturnNode* node)
{
	std::any result;
	std::string s;
	EmitDbgLoc(node); // 디버그 정보 출력
	if (node->GetExpr())
	{
		result = node->GetExpr()->Accept(this);
		s = GetResult(result, "error on QBEIRGen::Visit(ReturnNode)");
		s = GetDeref(s);
		s.pop_back();
	}

	auto& f_actions = node->GetFinalizeActions();
	for (auto f_action : f_actions)
	{
		if (f_action)
			Visit(f_action);
	}

	b_os_ << INDENT_PRINT() << "ret " << s << "\n";

	return std::any();
}

std::any dumlet::QBEIRGen::Visit(WhileNode* node)
{
	// while loop
	int cond_bb, body_bb, exit_bb;
	cond_bb = BB_COUNT++;
	body_bb = BB_COUNT++;
	exit_bb = BB_COUNT++;
	
	b_os_ << "@l" << cond_bb << "\n"; // cond bb
	EmitDbgLoc(node); // 디버그 정보 출력
	if (node->GetCond())
		EmitCondExpr(node->GetCond(), body_bb, exit_bb);
	else
	{ // 조건 검사가 없으면 무한 루프로 처리
		IntegerLiteralNode One(1);
		EmitCondExpr(&One, body_bb, exit_bb);
	}

	b_os_ << "@l" << body_bb << "\n"; // loop bb
	break_bb_.push(exit_bb); // break 탈출 bb # 저장
	continue_bb_.push(cond_bb); // break 탈출 bb # 저장
	// body
	if (node->GetBody())
		Visit(node->GetBody());
	if (!node->GetBody() || !HasReturnOrBreak(node->GetBody()))
		b_os_ << INDENT_PRINT() << "jmp @l" << cond_bb << "\n";

	break_bb_.pop();
	continue_bb_.pop();
	b_os_ << "@l" << exit_bb << "\n"; // exit bb

	return std::any();
}

std::any dumlet::QBEIRGen::Visit(DoWhileNode* node)
{
	int do_bb, cond_bb, exit_bb;
	do_bb = BB_COUNT++;
	cond_bb = BB_COUNT++;
	exit_bb = BB_COUNT++;
	
	// do
	b_os_ << "@l" << do_bb << "\n";
	break_bb_.push(exit_bb); // break 탈출 bb # 저장
	continue_bb_.push(cond_bb); // break 탈출 bb # 저장
	EmitDbgLoc(node); // 디버그 정보 출력
	if (node->GetBody())
		Visit(node->GetBody());
	break_bb_.pop();
	continue_bb_.pop();

	// cond
	b_os_ << "@l" << cond_bb << "\n";
	if (node->GetCond())
		EmitCondExpr(node->GetCond(), do_bb, exit_bb);
	else
	{ // 조건 검사가 없으면 무한 루프로 처리
		IntegerLiteralNode One(1);
		EmitCondExpr(&One, do_bb, exit_bb);
	}
	
	b_os_ << "@l" << exit_bb << "\n"; // exit bb
	return std::any();
}

void dumlet::QBEIRGen::set_last_dbg_line(int last_dbg_line)
{
	last_dbg_line_ = last_dbg_line;
}

int dumlet::QBEIRGen::last_dbg_line()
{
	return last_dbg_line_;
}

char dumlet::QBEIRGen::ConvertType(Type* ty)
{
	if (ty->IsVoidTy())
		return 'w'; // void 도 일단 w 반환 하는 걸로... QBE 에서 void return type 이 없는것 같음.
	else if (ty->IsBoolTy())
		return 'w';
	else if (ty->IsIntTy())
		return 'w';
	else if (ty->IsFloatTy())
		return 's';
	else if (ty->IsStringTy())
		return 'w'; // TODO : 32bit => w, 64bit => l
	else if (ty->IsClassTy())
		return 'w'; // TODO : 32bit => w, 64bit => l
	else if (ty->IsEnumTy())
		return 'w'; // TODO : 32bit => w, 64bit => l
	else if (ty->IsArrayTy())
		return 'w'; // TODO : 32bit => w, 64bit => l
	else if (ty->IsFunctionTy())
		return 'w'; // TODO : 32bit => w, 64bit => l
	else if (ty->IsObjectTy())
		return 'w';// TODO : 32bit => w, 64bit => l

	assert(0 && "wrong type");

	return 0;
}

std::string dumlet::QBEIRGen::CreateVarName(ASTNode* node, std::string prefix)
{
	std::string name;
	if (!prefix.empty())
		name = prefix + ".";

	if (node->GetNodeKind() == EAstNodeKind::eVarDecl)
	{
		VarDecl* vd = static_cast<VarDecl*>(node);
		if (vd->GetValueCount() < 0)
			vd->SetValueCount(VALUE_COUNT++);

		if (vd->GetName() == "this")
			name += vd->GetName();
		else
			name += vd->GetName() + vd->GetValueCountStr();
	}
	else if (node->GetNodeKind() == EAstNodeKind::eVariableNode)
	{
		VariableNode* vn = static_cast<VariableNode*>(node);
		if (vn->GetVarDecl())
			name += vn->GetName() + vn->GetVarDecl()->GetValueCountStr();
		else
			name += vn->GetName();

		if (cur_scope_->IsGlobalVar(name) == EResult::eSuccess)
		{ // 전역변수일 경우 특별하게 처리
			return "$glo_" + name;
		}

		if (vn->GetThis())
			//name = "this." + name + vn->GetName();
			name = "this." + name;
	}
	else if (node->GetNodeKind() == EAstNodeKind::eMemberRefNode)
	{
		MemberRefNode* mrn = static_cast<MemberRefNode*>(node);

		name += mrn->GetName();
		/*
		if (mrn->GetVarDecl() && mrn->GetVarDecl()->GetMotherClass())
			name = mrn->GetVarDecl()->GetMotherClass()->GetName() + "." + mrn->GetName();
		else
			name = mrn->GetName();
		*/
	}
	else
		assert(0 && "invalid named node");

	if (name.empty())
		assert(0 && "invalid named node");

	if (name.front() == '%')
		return name;
	return "%" + name;
}

std::string dumlet::QBEIRGen::CreateTempVar(int cnt)
{
	if (cnt < 0)
		return "%t" + std::to_string(VALUE_COUNT++);
	
	return "%t" + std::to_string(cnt);
}

std::string dumlet::QBEIRGen::GetResult(std::any& res, std::string error_msg)
{
	if (!res.has_value())
	{
		assert(0 && error_msg.c_str());
		return std::string();
	}

	std::string val = std::any_cast<std::string>(res);
	return val;
}

std::string dumlet::QBEIRGen::GetResultNullable(std::any& res, std::string error_msg)
{
	if (!res.has_value())
	{
		std::cout << error_msg << "\n";
		return std::string();
	}

	std::string val = std::any_cast<std::string>(res);
	return val;
}

std::string dumlet::QBEIRGen::GetDeref(std::string var)
{
	/*
	ir type table
	can : canonical type
	ptr : pointer type
	+------+---+---+
	|type  |can|ptr|
	+======+===+===+
	|int   | w | x |
	|long  | l | m |
	|float | s | t |
	|double| d | e |
	+------+---+---+
	*/
	char ir_ty = var.back();
	if (IsPtrIRTy(ir_ty))
	{
		char can_ty = ConvertPtrToCanIRTy(ir_ty);
		std::string temp_var = CreateTempVar(); // %t0
		var.pop_back();
		
		// %t1 =w loadw %t0;
		b_os_ << INDENT_PRINT() << temp_var << " =" << can_ty << " load" << can_ty << " " << var << "\n";
		var = temp_var + std::string(1, can_ty);
	}

	return var;
}

void dumlet::QBEIRGen::EmitCondExpr(ExprNode* cond, int true_bb, int false_bb)
{
	std::any result;

	if (cond->GetNodeKind() == EAstNodeKind::eBinaryOpNode)
	{
		BinaryOpNode* bn = static_cast<BinaryOpNode*>(cond);

		if (bn->GetOp() == EBinOpKind::eLogicalOr)
		{
			int bb = BB_COUNT++;
			EmitCondExpr(bn->GetLHS(), true_bb, bb);
			b_os_ << "@l" << bb << "\n";
			EmitCondExpr(bn->GetRHS(), true_bb, false_bb);
			return;
		}
		else if (bn->GetOp() == EBinOpKind::eLogicalAnd)
		{
			int bb = BB_COUNT++;
			EmitCondExpr(bn->GetLHS(), bb, false_bb);
			b_os_ << "@l" << bb << "\n";
			EmitCondExpr(bn->GetRHS(), true_bb, false_bb);
			return;
		}
	}
	
	//result = cond->Accept(this);
	// DVM comparison instructions produce branch flags, not a value.
	if (cond->GetNodeKind() == EAstNodeKind::eBinaryOpNode)
		result = EmitBinary(static_cast<BinaryOpNode*>(cond));
	else
		result = Visit(cond);
	std::string cond_var = GetResult(result, "error on EmitcondExpr()");
	cond_var = GetDeref(cond_var);
	cond_var.pop_back(); // 타입 떼어냄
	b_os_ << INDENT_PRINT() << "jnz " << cond_var << ", @l" << true_bb << ", @l" << false_bb << "\n";
}

void dumlet::QBEIRGen::EmitConstTable()
{
	for (auto c : sema_->GetConstTable())
	{
		if (c->GetNodeKind() == EAstNodeKind::eStringLiteralNode)
		{
			StringLiteralNode* sn = static_cast<StringLiteralNode*>(c);
			auto value = sn->GetValue();
			// Both quoted literal forms are strings in the AST. QBE data
			// requires double quotes, including for a single character.
			if (value.size() >= 3 && value.front() == '\'')
			{
				auto text = value.substr(1, value.size() - 2);
				if (text == "\"") text = "\\\"";
				if (text == "\\'") text = "'";
				value = "\"" + text + "\"";
			}
			g_os_ << "data $glo" << sn->GetConstantIndex() << " = { b " << value << ", b 0 }\n";
		}
	}
}

void dumlet::QBEIRGen::BuildVTableInfo()
{
	// vtable 정보 생성
	auto& clsss = sema_->context_->GetClassDecls();
	for (auto clss : clsss)
	{
		if (clss->IsInterface())
			continue;

		BuildVTableInfoImpl(clss);
	}
}

void dumlet::QBEIRGen::BuildVTableInfoImpl(ClassDecl* cd)
{
	// class 본체 메서드
	std::vector<FunctionDecl*> methods = cd->GetVtableMethods();
	for (auto m : methods)
	{
		cd->AddVtableFuncNames(m->GetMethodName());
	}

	// interface 메서드
	std::vector<ClassDecl*>& interfaces = cd->GetInterfaces();
	for (auto intface : interfaces)
	{
		int offset = cd->GetVtableFuncNames().size()*4;
		cd->AddInterfaceVtableOffset(offset);

		std::vector<FunctionDecl*> imethods = intface->GetVtableMethods();
		for (auto im : imethods)
		{
			// interface 함수들의 thunk 함수 입력
			cd->AddVtableFuncNames(cd->GetName() + "." + im->GetMangledName() + ".thunk");
		}
		// interface thunk 함수의 가장 마지막은 항상 thunk 소멸자로 지정
		cd->AddVtableFuncNames(cd->GetName() + "." + intface->GetName() + ".dtor.v.thunk");
	}
}

void dumlet::QBEIRGen::EmitVTables2()
{
	/*
	vtable 형식 :
		data $AA.vtable = { w $AA.foo, ... }
	*/
	auto& clsss = sema_->context_->GetClassDecls();
	for (auto clss : clsss)
	{
		std::string fn_str;		
		std::vector<std::string>& vt_func_names = clss->GetVtableFuncNames();
		if (vt_func_names.empty())
			continue;

		g_os_ << "data $" << clss->GetName() << ".vtable = { ";
		for (auto vt_func_name : vt_func_names)
		{
			// TODO : 64bit 환경에서는 type 을 l 로 설정하기.
			fn_str += "w $" + vt_func_name + ", ";
		}
		if (!fn_str.empty()) {
			fn_str.pop_back();
			fn_str.pop_back();
		}
		g_os_ << fn_str << " }\n";
	}
}

void dumlet::QBEIRGen::EmitClassType(ClassType* cty)
{
	// IR 형태 : type :type_name = { type, type, type }
	std::string tmp;
	std::vector<Type*> clss_field_types = cty->GetFieldTys();
	if (clss_field_types.empty())
		return;

	t_os_ << "type :" << cty->GetName() << " = { ";
	for (auto ty : clss_field_types)
	{
		tmp += std::string(1, ConvertType(ty)) + ", ";
	}
	tmp.pop_back(); 
	tmp.pop_back(); // 마지막 ", " 삭제
	t_os_ << tmp;
	t_os_ << " }\n";
}

std::string dumlet::QBEIRGen::EmitFuncCall(char ret_ty, std::string func_name, std::vector<std::string>& avs, bool is_indirect_call)
{
	std::any result;

	std::vector<std::string> op_loads;
	std::string op_call, result_temp_var;

	result_temp_var = CreateTempVar();
	// return 출력
	op_call = INDENT_PRINT() + result_temp_var + " =" + std::string(1, ret_ty);

	if (!is_indirect_call)
		func_name = "$" + func_name; // 직접 호출 일경우 $ 붙임
	op_call += " call " + func_name + "("; // class 멤버 함수의 경우 간접 호출

	// arguments 출력
	for (auto av : avs)
	{
		char argty = av.back();
		//std::string argty(1, av.back());
		av.pop_back();
		if (IsPtrIRTy(argty))
		{// type 이 pointer 일 때 load 문 추가
			std::string load;
			std::string arg_temp_var = CreateTempVar();
			argty = ConvertPtrToCanIRTy(argty);

			load = INDENT_PRINT() + arg_temp_var + " =" + std::string(1, argty) + " load" + std::string(1, argty) + " " + av + "\n";
			op_loads.push_back(load);

			av = arg_temp_var;
		}
		op_call += std::string(1, argty) + " " + av + ", ";
	}
	if (!avs.empty())
	{
		op_call.pop_back();
		op_call.pop_back();
	}

	op_call += ")\n";

	for (auto ld : op_loads)
		b_os_ << ld;
	b_os_ << op_call;

	return result_temp_var;
}

std::string dumlet::QBEIRGen::EmitCaseLabel(ExprNode* label)
{	// switch-case 의 case label 를 emit.
	// 일반 label 은 Visit(LabelNode*) 에서 emit 하도록 한다.
	std::any result;
	
	result = Visit(label);
	std::string value = GetResult(result, "invalid lvalue");
	return value;
}

/*
	aty : 매칭되는 배열 타입
	node : ExprListNode 형식의 array initializer 목록
	arr_alloc : 할당받은 배열 주소의 첫머리
	depth : 차원 깊이
	item_index : 현재 ExprListNode 의 순서
*/
void dumlet::QBEIRGen::EmitArrayInit(ArrayType* aty, ExprListNode* node, std::string arr_alloc, int depth, int offset)
{
	std::any result;
	std::string init_value_var, offset_var;

	if (node->GetExprListKind() != ExprListNode::EExprListNodeKind::eArrayInitializer)
		assert(0 && "invalid array initializer");

	int dim = aty->GetDimension();
	
	if (dim == depth)
	{
		// 배열의 최종 깊이에 도달하면 emit 함.
		std::vector<ExprNode*>& inits = node->GetExprs();
		int i = 0;
		for (auto init : inits)
		{
			char ir_ty;
			// emit value
			result = Visit(init);
			init_value_var = GetResult(result, "invalid array init");
			ir_ty = init_value_var.back();
			init_value_var.pop_back();
			// %t0 =w add arr_alloc, (offset + i) * size # 배열 시작 위치 + (offset 위치 * item 원소크기)
			// storew value, %t0
			offset_var = CreateTempVar();
			b_os_ << INDENT_PRINT() << offset_var << " =w add " << arr_alloc << ", " << (offset + i)* 4 << "\n";
			b_os_ << INDENT_PRINT() << "store" << std::string(1, ir_ty) << " " << init_value_var << ", " << offset_var << "\n";
			i++;
		}
	}
	else
	{
		// 배열의 최종 깊이에 도달하지 않았으면 계속 ExprListNode 을 까면서 내부로 진입함.
		std::vector<ExprNode*>& inits = node->GetExprs();
		for (int i = 0; i < inits.size(); i++)
		{
			ExprNode* init = inits[i];
			if (init && init->GetNodeKind() == EAstNodeKind::eExprListNode)
				EmitArrayInit(aty, static_cast<ExprListNode*>(init), arr_alloc, depth + 1, offset + i * aty->GetStep(depth));
			// ExprListNode 가 아니면 단순히 무시함.
		}
	}
}

void dumlet::QBEIRGen::EmitThunkFunc(FunctionDecl* node)
{
	/*
	* thunk function layout
	export function w $AA.hello.v.thunk(w %this, w %params... ) {
	@l0
		%this.adj =w add %this, 8
		%t1 =w call $AA.hello.v(w this.adj, w %param...);
		ret %t1
	}
	*/

	// local variables
	int param_cnt = 0;
	std::string temp_var, type_size, var_name, param_str;
	char ir_ty, ret_ty;
	std::vector<std::string> avs;

	avs.push_back("%this.adjw"); // 함수 호출용 인자목록

	auto& params = node->GetParams();
	VALUE_COUNT = 0; // count reset
	ret_ty = ConvertType(node->GetReturnTypeNode()->GetType());

	// function name
	f_os_ << "export function " << std::string(1, ret_ty) << " $";
	f_os_ << node->GetMethodName() << ".thunk" << "("; // 함수 시작

	// parameters
	for (auto param : params)
	{
		ir_ty = ConvertType(param->GetType());
		if (param->GetType()->IsClassTy())
		{
			temp_var = CreateVarName(param);
		}
		else
			temp_var = CreateTempVar(param_cnt++);
		
		// w %t0, w %t1, ...
		param_str += std::string(1, ir_ty) + " " + temp_var + ", ";

		if (param->GetName() == "this")
			continue;
		avs.push_back(temp_var + std::string(1, ir_ty));
	}
	if (!param_str.empty())
	{ // 마지막 ", " 삭제
		param_str.pop_back();
		param_str.pop_back();
	}
	f_os_ << param_str << ") {\n";
	f_os_ << "@l" << std::to_string(BB_COUNT++) << "\n";
	INDENT_PUSH();
	
	// this 포인터 adjust 크기 구하기
	// 현재 클래스 멤버함수의 interface 정의 함수에서 interface 클래스를 얻음
	FunctionDecl* interface_fd = node->GetInterfaceMethod();
	ClassDecl* interface_cd = interface_fd->GetMotherClass();
	// 현재 클래스 멤버함수의 부모 class에서 interface 클래스의 목록에서 
	// 앞에서 구한 interface 클래스와 일치하는 클래스의 index 를 얻어옴
	ClassDecl* mcd = node->GetMotherClass();
	if (!mcd)
		assert(0 && "invalid ClassDecl");

	// interface vtable 의 offset 계산을 위한 index 구하기
	int interface_index = 1;
	for (auto intrface_cd : mcd->GetInterfaces())
	{
		if (intrface_cd == interface_cd)
			break;
		interface_index++;
	}
	// adjust size = interface 의 정렬 index 순서 * 4
	int adjust_offset = interface_index*4;
	b_os_ << INDENT_PRINT() << "%this.adj =w add %this, " << adjust_offset << "\n";

	// 함수 호출
	std::string ret_var;
	// arguments 수집
	ret_var = EmitFuncCall(ret_ty, node->GetMethodName(), avs, false);
	b_os_ << INDENT_PRINT() << "ret " << ret_var << "\n";

	INDENT_POP();
	b_os_ << "}\n"; // 함수 끝

	r_os_ << f_os_.str() << b_os_.str() << "\n";
	f_os_.str("");
	b_os_.str("");
}

void dumlet::QBEIRGen::EmitDtorThunkFunc(ClassDecl* mother_cd, ClassDecl* interface_cd)
{
	// interface 를 delete 할 경우 thunk 소멸자를 호출한다.
	/*
	* destructor thunk function layout
	export function w $AA.BB.dtor.v.thunk(w %this) {
	@l0
		%this.adj =w add %this, 8
		%t1 =w call $AA.BB.dtor.v(w this.adj);
		ret %this.adj
	}
	*/
	char ir_ty;
	std::vector<std::string> avs;
	avs.push_back("%this.adjw"); // 함수 호출용 인자목록

	// function name
	f_os_ << "export function w $" << mother_cd->GetName() << "." << interface_cd->GetName() << ".dtor.v.thunk" << "(w %this) {\n";
	f_os_ << "@l" << std::to_string(BB_COUNT++) << "\n";
	INDENT_PUSH();

	// interface vtable 의 offset 계산을 위한 index 구하기
	int interface_index = 1;
	for (auto intrface_cd : mother_cd->GetInterfaces())
	{
		if (intrface_cd == interface_cd)
			break;
		interface_index++;
	}
	// this adjusted size = interface 의 정렬 index 순서 * 4
	int adjusted_offset = interface_index * 4;
	b_os_ << INDENT_PRINT() << "%this.adj =w add %this, " << adjusted_offset << "\n";

	// 함수 호출
	EmitFuncCall('w', mother_cd->GetDtor()->GetMethodName(), avs, false);
	b_os_ << INDENT_PRINT() << "ret %this.adj\n";

	INDENT_POP();
	b_os_ << "}\n"; // 함수 끝

	r_os_ << f_os_.str() << b_os_.str() << "\n";
	f_os_.str("");
	b_os_.str("");

}

void dumlet::QBEIRGen::EmitVtableOffsetStore(const std::string& alloc_var, const std::string& class_name)
{
	/*
	+----------------------+ -20
	| vtable ...		   |
	+----------------------+ -16
	| vtable2 addr		   |
	+----------------------+ -12 <-- 첫번째 VTABLE 의 offset 위치
	| vtable1 addr		   |
	+----------------------+ -8
	| type info 		   |
	+-----------+----------+ -4
  31| refcnt    |16 vt num |0
	+-----------+----------+ 0 <-- vmalloc return address
	| data section	 	   |
	+     ...			   +
	*/
	// class 일 경우 인스턴스에 vtable pointer 저장
	//		%t2 =w add %t0, -VTABLE_OFFSET        # vtable 저장 위치 계산
	//		storew $AA.vtable, %t2    # vtable 저장
	/*std::string tmp_var = CreateTempVar();
	b_os_ << INDENT_PRINT() << tmp_var << " =w add " << alloc_var << ", -VTABLE_OFFSET\n";
	b_os_ << INDENT_PRINT() << "storew $" << ty->GetName() << ".vtable, " << tmp_var << "\n";*/

	int vtable_offset = -VTABLE_OFFSET;
	std::string vtable_ptr_pos, vtable_offset_var;
	std::string vtable_name = "$" + class_name + ".vtable";
	ClassDecl* cd = sema_->context_->FindClassDecl(class_name);
	if (!cd)
		assert(0 && "invalid class declaration");

	// primary vtable
	vtable_ptr_pos = CreateTempVar();
	b_os_ << INDENT_PRINT() << vtable_ptr_pos << " =w add " << alloc_var << ", "<< vtable_offset <<"\n";
	b_os_ << INDENT_PRINT() << "storew " << vtable_name <<", " << vtable_ptr_pos << "\n";

	// interface vtable pointer 방출
	if (cd->GetInterfaces().empty())
		return;

	std::vector<ClassDecl*>& interfaces = cd->GetInterfaces();
	for (int i = 0; i < interfaces.size(); i++)
	{
		// vtable pointer index 위치 계산 방출
		vtable_ptr_pos = CreateTempVar();
		vtable_offset += -4;
		b_os_ << INDENT_PRINT() << vtable_ptr_pos << " =w add " << alloc_var << ", " << vtable_offset << "\n";
		// vtable offset 위치 방출
		vtable_offset_var = CreateTempVar();
		b_os_ << INDENT_PRINT() << vtable_offset_var << " =w add " << vtable_name << ", " 
			<< cd->GetInterfaceVtableOffsets()[i] << "\n";
		// vtable offset 을 vtable pointer index 에 저장
		b_os_ << INDENT_PRINT() << "storew " << vtable_offset_var << ", " << vtable_ptr_pos << "\n";
	}
}

bool dumlet::QBEIRGen::IsPtrIRTy(char t)
{
	if (t == 'x' || t == 'm' || t == 't' || t == 'e')
		return true;
	return false;
}

bool dumlet::QBEIRGen::IsFloatIRTy(char t)
{
	return t == 's';
}

char dumlet::QBEIRGen::ConvertPtrToCanIRTy(char t)
{
	if (t == 'x' || t == 'w')
		return 'w';
	if (t == 'm' || t == 'l')
		return 'l';
	if (t == 't' || t == 's')
		return 's';
	if (t == 'e' || t == 'd')
		return 'd';

	assert(0 && "invalid ir type");
	return 0;
}

char dumlet::QBEIRGen::ConvertCanToPtrIRTy(char t)
{
	if (t == 'x' || t == 'w')
		return 'x';
	if (t == 'm' || t == 'l')
		return 'm';
	if (t == 't' || t == 's')
		return 't';
	if (t == 'e' || t == 'd')
		return 'e';

	assert(0 && "invalid ir type");
	return 0;
}

char dumlet::QBEIRGen::GetPtrIRTy()
{
	if (target_bit_ == 32)
		return 'w';
	return 'l';
}

int dumlet::QBEIRGen::GetPtrIRTySize()
{
	if (target_bit_ == 32)
		return 4;
	return 8;
}

FunctionDecl* dumlet::QBEIRGen::GetClosureFDFromVD(VarDecl* vd)
{
	if (!vd->GetType()->IsClosureTy())
		assert(0 && "invalid closure type");
	// closure 의 파라미터 타입 수집
	if (!vd->GetType()->IsClassTy())
		assert(0 && "invalid closure type");

	ClassType* cty = static_cast<ClassType*>(vd->GetType());
	ClassDecl* cd = cty->GetClassDecl();
	FunctionDecl* func_fd = cd->FindMethod("func");
	if (!func_fd)
		assert(0 && "invalid closure type");
	
	return func_fd;
}

bool dumlet::QBEIRGen::HasReturnOrBreak(StmtNode* body)
{
	bool skip_jump = false;
	if (body->GetNodeKind() == EAstNodeKind::eReturnNode ||
		body->GetNodeKind() == EAstNodeKind::eBreakNode)
	{
		skip_jump = true;
	}
	if (body->GetNodeKind() == EAstNodeKind::eBlockNode)
	{
		BlockNode* bn = static_cast<BlockNode*>(body);
		if (bn->HasReturnOrBreak())
			skip_jump = true;
	}
	return skip_jump;
}

void dumlet::QBEIRGen::EmitDbgLoc(ASTNode* node)
{
	if (sema_->context_->debug_enabled())
	{ // .loc 삽입
		if (node->GetToken())
		{
			if (node->GetToken().Line() != last_dbg_line())
			{
				b_os_ << INDENT_PRINT() << "dbgloc " << node->GetToken().Line() << ", " << node->GetToken().Column() << "\n";
				set_last_dbg_line(node->GetToken().Line());

				debug_writer_->AddLineInfo(node->GetToken().Line(), std::string()); // 디버그 라인정보 입력
			}
		}
	}
}

