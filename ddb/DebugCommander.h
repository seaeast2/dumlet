#pragma once

#include <iostream>
#include <vector>
#include <list>
#include <string>

_EXTERN_C
#include "dvm.h"
_END_EXTERN_C

class ObjDatabase;

enum class EDebugCommand : int
{
	RUN,
	CONTINUE,
	BREAKPOINT,
	STEP_OVER,
	STEP_INTO,
	PRINT,
	NONE
};

struct DebugCommand {
	EDebugCommand kind;
	std::string filename; // 파일명
	std::string var_name; // 변수명
	int line;
	int col;
};

struct BreakPoint {
	std::string filename;
	int line;
	int col;

	int adjusted_line; // 가장 가까운 의미있는 아래 line
	int file_id; // vm 파일에 할당된 file id
	int func_id; // vm 내부에서 할당된 function id
};

// 디버거 명령어 해석 및 처리
class DebugCommander
{
	dvm_ctx* vm_ = nullptr;
	int last_inst_ptr = -1;
	std::vector<BreakPoint*> break_points_;
	ObjDatabase* obj_db_;

	BreakPoint* cur_break_point_; // 현재 걸린 break point
	dvm_debug_loc_info last_hit_loc_info_; // 마지막에 걸린 loc 정보

public:
	DebugCommander(dvm_ctx* vm, ObjDatabase* obj_db);
	~DebugCommander() = default;

	void set_obj_db(ObjDatabase* obj_db);
	ObjDatabase* obj_db();

	void Execute(std::string command);

private:
	DebugCommand Parse(std::string command);

	void Run();
	void Continue();
	void StepOver(); // n
	void StepInto(); // s

	void Print();

	void SetBreakPoint(DebugCommand& dc);
	BreakPoint* FindBreakPoint(int file_id, int line, int col);

	void PrintBreakPoints(dvm_debug_loc_info& loc_info);
	void PrintCallStack();
};

