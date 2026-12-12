
#include "Utils.h"
#include "ObjDatabase.h"
#include "DebugCommander.h"
#include "rapidjson/document.h"

// DebugCommander =======================================

DebugCommander::DebugCommander(dvm_ctx* vm, ObjDatabase* obj_db)
{
    vm_ = vm;
    obj_db_ = obj_db;
}

void DebugCommander::set_obj_db(ObjDatabase* obj_db)
{
    obj_db_ = obj_db;
}

ObjDatabase* DebugCommander::obj_db()
{
    return obj_db_;
}

void DebugCommander::Execute(std::string command)
{
    if (!vm_)
        return;

    DebugCommand dc = Parse(command);
    
    switch (dc.kind)
    {
    case EDebugCommand::RUN:
        cur_break_point_ = nullptr;
        Run();
        break;

    case EDebugCommand::CONTINUE:
        cur_break_point_ = nullptr;
        Continue();
        break;

    case EDebugCommand::BREAKPOINT:
        SetBreakPoint(dc);
        break;

    case EDebugCommand::PRINT:
        Print();
        break;

    case EDebugCommand::STEP_INTO:
        StepInto();
        break;

    case EDebugCommand::STEP_OVER:
        StepOver();
        break;

    default:
        std::cout << "명령어가 올바르지 않습니다." << std::endl;
        break;
    }
}



DebugCommand DebugCommander::Parse(std::string command)
{
    DebugCommand dc{ EDebugCommand::NONE, "", "", 0, 0};
    command = Trim(command);
    if (command.empty())
        return dc;

    if (command.front() == 'r') 
    { // run
        dc.kind = EDebugCommand::RUN;
    }
    else if (command.front() == 'c')
    { // continue
        dc.kind = EDebugCommand::CONTINUE;
    }
    else if (command.front() == 'b') 
    { // break point
        std::vector<std::string> tokens = Split(command);

        if (tokens.size() != 3)
            return dc;

        dc.kind = EDebugCommand::BREAKPOINT;
        dc.filename = tokens[1];
        dc.line = std::stoi(tokens[2]);
    }
    else if (command.front() == 'p')
    { // print
        std::vector<std::string> tokens = Split(command);

        dc.kind = EDebugCommand::PRINT;
        if (tokens.size() == 2)
            dc.var_name = tokens[1];
    }
    else if (command.front() == 's')
    { // step into
        dc.kind = EDebugCommand::STEP_INTO;
    }    
    else if (command.front() == 'n')
    { // step over
        dc.kind = EDebugCommand::STEP_OVER;
    }

    return dc;
}

void DebugCommander::Run()
{
    std::cout << "실행" << std::endl;
    
    dvm_reset_stack(vm_);
    dvm_mem_set_inst_ptr(vm_->mem, vm_->prog->start); // Run 은 항상 처음부터 시작한다.
    if (vm_->debug) /* 디버그 모드 일 때는 main 함수를 call stack 의 첫번째로 넣음 */
        istack_push(vm_->debug->call_stack, vm_->prog->start);

    dvm_debug_loc_info  hit_loc_info{0, 0, 0, 0};
    last_inst_ptr = dvm_debug_run(vm_, &hit_loc_info, DEBUG_RUN_NORMAL, 0);

    PrintBreakPoints(hit_loc_info);
}

void DebugCommander::Continue()
{
    std::cout << "계속 실행" << std::endl;

    vm_->mem->registers[EIP].i32++;
    dvm_debug_loc_info  hit_loc_info{ 0, 0, 0, 0 };
    last_inst_ptr = dvm_debug_run(vm_, &hit_loc_info, DEBUG_RUN_NORMAL, 0);
    PrintBreakPoints(hit_loc_info);
}

void DebugCommander::StepOver()
{
    std::cout << "Step Over" << std::endl;

    vm_->mem->registers[EIP].i32++;
    dvm_debug_loc_info  hit_loc_info{ 0, 0, 0, 0 };
    hit_loc_info = last_hit_loc_info_;
    
    last_inst_ptr = dvm_debug_run(vm_, &hit_loc_info, DEBUG_RUN_STEP_OVER, vm_->debug->call_stack->top); // TODO : StepOver 의 call_depth 제대로 넣기
    PrintBreakPoints(hit_loc_info);
}

void DebugCommander::StepInto()
{
    std::cout << "Step Into" << std::endl;
    /*
    step into 는 마주치는 다음 loc 에서 무조건 정지함
    */

    vm_->mem->registers[EIP].i32++;
    dvm_debug_loc_info  hit_loc_info{ 0, 0, 0, 0 };
    last_inst_ptr = dvm_debug_run(vm_, &hit_loc_info, DEBUG_RUN_STEP_INTO, 0);
    PrintBreakPoints(hit_loc_info);
}

void DebugCommander::Print()
{
    std::string filename, func_name;
    dvm_debug_func_info* func_info = nullptr;
    bool do_print = false;

    if (cur_break_point_)
    { // break point 에 걸렸을 때
        filename = cur_break_point_->filename;
        func_info = dvm_debug_get_func_info(vm_->debug, cur_break_point_->func_id);
        func_name = func_info->func_name;
        do_print = true;
    }
    else
    { // 실행 중일 때
        if (last_hit_loc_info_.file_id)
        {
            filename = dvm_debug_get_file(vm_->debug, last_hit_loc_info_.file_id);
            func_info = dvm_debug_get_func_info(vm_->debug, last_hit_loc_info_.func_id);
            func_name = func_info->func_name;
            do_print = true;
        }
    }

    if (do_print)
    {
        // 변수의 정보를 얻기 위하여 소스파일, 함수 설정
        obj_db_->set_cur_source_file(filename);
        obj_db_->set_cur_func(func_name);

        // 지역변수 정보 얻기
        auto local_vars = obj_db_->GetLocalVars();
        for (auto local_var : local_vars)
        {
            int offset_addr = vm_->mem->registers[EBP].i32 - local_var.offset_;
            int value = *(int*)((uint8_t*)vm_->mem->mem_space + offset_addr);
            std::cout << "지역변수 " << local_var.type_ << " " << local_var.name_ << " offset : " << local_var.offset_ << " value : " << value << std::endl;
        }

        // 파라미터 정보 얻기
        auto param_vars = obj_db_->GetParamVars();
        for (auto param_var : param_vars)
        {
            int offset_addr = vm_->mem->registers[EBP].i32 - param_var.offset_;
            int value = *(int*)((uint8_t*)vm_->mem->mem_space + offset_addr);
            std::cout << "파라미터 변수 " << param_var.type_ << " " << param_var.name_ << " offset : " << param_var.offset_ << " value : " << value << std::endl;
        }
    }
}

void DebugCommander::SetBreakPoint(DebugCommand& dc)
{
    BreakPoint* bp = new BreakPoint();
    bp->filename = dc.filename;
    bp->line = dc.line;
    bp->col = dc.col;
    bp->adjusted_line = -1;
    bp->file_id = -1;
    bp->func_id = -1;

    // TODO : break point line 조정. 소스상에 가장 가까운 의미 있는 아래 adjusted_line 으로 매칭

    // 중복이 있는지 검사
    auto it = std::find_if(break_points_.begin(), break_points_.end(), [bp](BreakPoint* input) {
        return input->file_id == bp->file_id && input->line == bp->line;
        });

    if (it != break_points_.end())
    {
        int file_id = dvm_debug_get_file_id(vm_->debug, bp->filename.c_str());
        if (file_id < 0)
        {
            assert(0 && "can't find file id with filename.");
            return;
        }
        dvm_debug_remove_break_point(vm_->debug, file_id, bp->line);
        //break_points_.remove(bp);// 중복이 있으면 삭제
        if (break_points_.size() == 1)
        {
            delete *it;
            break_points_.clear();
        }
        else
        {
            delete *it;
            *it = break_points_.back();
            break_points_.pop_back();
        }
    }
    else
    {
        int file_id = dvm_debug_get_file_id(vm_->debug, bp->filename.c_str());
        if (file_id < 0)
        {
            assert(0 && "can't find file id with filename.");
            return;
        }
        bp->file_id = file_id;

        dvm_debug_add_break_point(vm_->debug, bp->file_id, bp->line);
        break_points_.push_back(bp); // 중복이 없으면 추가
    }

    for (auto br : break_points_) 
    {
        std::cout << "break point : " << br->filename << " : " << std::to_string(br->line) << std::endl;
    }
}

BreakPoint* DebugCommander::FindBreakPoint(int file_id, int line, int col)
{
    for (auto itr = break_points_.begin(); itr != break_points_.end(); itr++)
    {
        if ((*itr)->file_id == file_id && (*itr)->line == line)
        {
            return (*itr);
        }
    }
    return nullptr;
}



void DebugCommander::PrintBreakPoints(dvm_debug_loc_info& loc_info)
{
    if (loc_info.file_id)
    { // break point 가 걸렸을 때.
        last_hit_loc_info_ = loc_info;

        std::string filename = dvm_debug_get_file(vm_->debug, loc_info.file_id);

        // file_id, line, col 정보로 현재 BreakPoint 정보 셋팅
        cur_break_point_ = FindBreakPoint(loc_info.file_id, loc_info.line, loc_info.col);
        if (cur_break_point_)
        {
            cur_break_point_->func_id = loc_info.func_id;
            std::cout << "Break Point 에 걸림 : " << filename << " line : " << loc_info.line << std::endl;
        }
        else
        {
            std::cout << "실행 위치 : " << filename << " line : " << loc_info.line << std::endl;
        }

        // 호출 스택 출력
        PrintCallStack();
    }
}

void DebugCommander::PrintCallStack()
{
    // 호출 스택 출력
    for (int i = 0; i < vm_->debug->call_stack->top + 1; i++)
    {
        int func_id = dvm_debug_get_func_id(vm_->debug, vm_->debug->call_stack->items[i]);
        dvm_debug_func_info* fi = dvm_debug_get_func_info(vm_->debug, func_id);
        std::cout << "call stack : " << fi->func_name << std::endl;
    }
}

