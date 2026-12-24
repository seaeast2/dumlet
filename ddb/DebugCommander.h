#pragma once

#include <iostream>
#include <fstream>
#include <vector>
#include "SourceListing.h"
#include <string>

extern "C" {
#include "dvm.h"
}

class ObjDatabase;

enum class EDebugCommand : int
{
	RUN,
	CONTINUE,
	BREAKPOINT,
	STEP_OVER,
	STEP_INTO,
	PRINT,
	LIST,
	NONE
};

struct DebugCommand {
	EDebugCommand kind;
	std::string filename; // 파일명
	std::string var_name; // 변수명
	int line;
	int col;
};


// 디버거 명령어 해석 및 처리
class DebugCommander
{
	dvm_ctx* vm_ = nullptr;
    std::string clock_path_;
    std::ifstream clock_;
    uint64_t frame_ = 0;
    void AsyncRun(EDebugCommand command);
	int last_inst_ptr = -1;
	ObjDatabase* obj_db_;
	SourceListing listing_;

	dvm_debug_loc_info last_hit_loc_info_{};

public:
	DebugCommander(dvm_ctx* vm, ObjDatabase* obj_db, SourceListing listing);
    void SetClock(const std::string& path) { clock_path_ = path; }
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

    void Print(const std::string& name);

	void SetBreakPoint(DebugCommand& dc);

	void PrintBreakPoints(dvm_debug_loc_info& loc_info);
	void PrintCallStack();
};

