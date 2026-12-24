
#include <sstream>
#include <charconv>
#include <utility>
#include "Utils.h"
#include "ObjDatabase.h"
#include "DebugCommander.h"
#include "../dvm/dvm_task.h"
#include "rapidjson/document.h"

// DebugCommander =======================================

DebugCommander::DebugCommander(dvm_ctx* vm, ObjDatabase* obj_db, SourceListing listing)
    : vm_(vm), obj_db_(obj_db), listing_(std::move(listing))
{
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
    if (!last_hit_loc_info_.file_id && (dc.kind == EDebugCommand::CONTINUE ||
        dc.kind == EDebugCommand::STEP_INTO || dc.kind == EDebugCommand::STEP_OVER)) {
        std::cout << "중단된 실행이 없습니다." << std::endl;
        return;
    }
    
    if (vm_->tasks && (dc.kind == EDebugCommand::RUN || dc.kind == EDebugCommand::CONTINUE ||
        dc.kind == EDebugCommand::STEP_INTO || dc.kind == EDebugCommand::STEP_OVER)) {
        AsyncRun(dc.kind);
        return;
    }
    switch (dc.kind)
    {
    case EDebugCommand::LIST:
    {
        if (!dc.filename.empty() && dvm_debug_get_file_id(vm_->debug, dc.filename.c_str()) < 0) {
            std::cerr << "Unknown debug source: " << dc.filename << std::endl;
            return;
        }
        const auto& loc = last_hit_loc_info_;
        const char* current = loc.file_id ? dvm_debug_get_file(vm_->debug, loc.file_id) : "";
        listing_.Show(dc.filename, dc.line, current, loc.line);
        break;
    }
    case EDebugCommand::RUN:
        Run();
        break;

    case EDebugCommand::CONTINUE:
        Continue();
        break;

    case EDebugCommand::BREAKPOINT:
        SetBreakPoint(dc);
        break;

    case EDebugCommand::PRINT:
        Print(dc.var_name);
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

    auto end = command.find_first_of(" \t");
    auto verb = command.substr(0, end);
    if (verb == "list" || verb == "l") {
        if (end != std::string::npos) {
            auto arg = Trim(command.substr(end));
            if (arg.size() >= 2 && arg.front() == '"' && arg.back() == '"')
                arg = arg.substr(1, arg.size() - 2);
            else if (arg.find_first_of(" \t") != std::string::npos)
                return dc;
            if (arg.find('"') != std::string::npos)
                return dc;
            auto colon = arg.rfind(':');
            if (colon != std::string::npos) {
                if (!colon) return dc;
                dc.filename = arg.substr(0, colon);
                arg.erase(0, colon + 1);
            }
            const auto* last = arg.data() + arg.size();
            auto result = std::from_chars(arg.data(), last, dc.line);
            if (result.ec != std::errc{} || result.ptr != last || dc.line <= 0)
                return dc;
        }
        dc.kind = EDebugCommand::LIST;
    }
    else if (command.front() == 'r')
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

        std::istringstream line(tokens[2]);
        if (!(line >> dc.line) || !line.eof() || dc.line <= 0)
            return dc;
        dc.kind = EDebugCommand::BREAKPOINT;
        dc.filename = tokens[1];
    }
    else if (command.front() == 'p')
    { // print
        std::vector<std::string> tokens = Split(command);

        dc.kind = EDebugCommand::PRINT;
        if (tokens.size() == 2) dc.var_name = tokens[1];
        if (tokens.size() == 3 && vm_->tasks) dc.var_name = tokens[1] + " " + tokens[2];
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

void DebugCommander::AsyncRun(EDebugCommand command) {
    auto& ip = vm_->mem->registers[EIP].i32;
    const auto mode = command == EDebugCommand::STEP_OVER ? DEBUG_RUN_STEP_OVER :
                      command == EDebugCommand::STEP_INTO ? DEBUG_RUN_STEP_INTO : DEBUG_RUN_NORMAL;
    const int depth = vm_->debug->call_stack->top;
    vm_->step_task = da_current(vm_->tasks);
    bool begin = command == EDebugCommand::RUN;
    if (begin) {
        da_free(vm_->tasks);
        vm_->tasks = da_new(1,nullptr);
        clock_.close();
        clock_.clear();
        if (!clock_path_.empty()) clock_.open(clock_path_);
        frame_ = 0;
    } else ++ip;
    for (;;) {
        if (begin) {
            uint64_t frame = frame_++, ms = frame * 16;
            if ((!clock_path_.empty() && !(clock_ >> frame >> ms)) ||
                !da_begin(vm_->tasks,frame,ms)) {
                std::cerr << "Invalid or exhausted async clock\n";
                break;
            }
            vm_->remaining = 10000000;
            dvm_reset_stack(vm_);
            ip = vm_->prog->start;
            vm_->debug->call_stack->top = -1;
            istack_push(vm_->debug->call_stack,ip);
        }
        auto loc = last_hit_loc_info_;
        last_inst_ptr = dvm_debug_run(vm_,&loc,mode,depth);
        if (da_error(vm_->tasks) || !vm_->remaining) {
            std::cerr << (da_error(vm_->tasks) ? da_error(vm_->tasks) : "async instruction limit") << '\n';
            break;
        }
        if (vm_->prog->instr[ip] != -1) {
            std::cout << "task " << da_current(vm_->tasks) << "\n";
            PrintBreakPoints(loc);
            return;
        }
        int status = da_end(vm_->tasks);
        if (status < 0) std::cerr << da_error(vm_->tasks) << '\n';
        if (status) break;
        if (da_has_events(vm_->tasks)) {
            std::cerr << "Async event requires an embedded host\n";
            break;
        }
        begin = true;
    }
    last_hit_loc_info_ = {};
}

void DebugCommander::Print(const std::string& name)
{
    if (vm_->tasks && name.find(' ') != std::string::npos) {
        std::istringstream input(name);
        uint32_t h, pc, kind, value;
        std::string var;
        if (input >> h >> var && da_snapshot(vm_->tasks,h,&kind,&pc,0,nullptr)) {
            int field = obj_db_->FrameField(kind,pc,var);
            if (field >= 0 && da_snapshot(vm_->tasks,h,&kind,&pc,unsigned(field),&value)) {
                std::cout << "task " << h << " saved " << var << " = " << int32_t(value) << '\n';
                return;
            }
        }
        std::cout << "No saved value for " << name << '\n';
        return;
    }
    if (!last_hit_loc_info_.file_id)
        return;
    auto* info = dvm_debug_get_func_info(vm_->debug, last_hit_loc_info_.func_id);
    obj_db_->set_cur_source_file(dvm_debug_get_file(vm_->debug, last_hit_loc_info_.file_id));
    obj_db_->set_cur_func(info->func_name);

    // 지역변수 정보 얻기
    auto local_vars = obj_db_->GetLocalVars();
    for (auto local_var : local_vars)
    {
        if (!name.empty() && name != local_var.name_) continue;
        int offset_addr = vm_->mem->registers[EBP].i32 - local_var.offset_;
        int value;
        std::memcpy(&value, (uint8_t*)vm_->mem->mem_space + offset_addr, sizeof value);
        std::cout << "지역변수 " << local_var.type_ << " " << local_var.name_ << " offset : " << local_var.offset_ << " value : " << value << std::endl;
    }

    // 파라미터 정보 얻기
    auto param_vars = obj_db_->GetParamVars();
    for (auto param_var : param_vars)
    {
        if (!name.empty() && name != param_var.name_) continue;
        int offset_addr = vm_->mem->registers[EBP].i32 - param_var.offset_;
        int value;
        std::memcpy(&value, (uint8_t*)vm_->mem->mem_space + offset_addr, sizeof value);
        std::cout << "파라미터 변수 " << param_var.type_ << " " << param_var.name_ << " offset : " << param_var.offset_ << " value : " << value << std::endl;
    }

}

void DebugCommander::SetBreakPoint(DebugCommand& dc)
{
    auto* debug = vm_->debug;
    int id = dvm_debug_get_file_id(debug, dc.filename.c_str());
    if (id < 0) {
        std::cerr << "소스 파일을 찾을 수 없습니다: " << dc.filename << std::endl;
        return;
    }
    if (!dvm_debug_remove_break_point(debug, id, dc.line)) {
        if (debug->num_break_point >= MAX_BREAK_POINT) {
            std::cerr << "중단점 개수 한도를 초과했습니다." << std::endl;
            return;
        }
        dvm_debug_add_break_point(debug, id, dc.line);
    }

    for (int i = 0; i < debug->num_break_point; ++i) {
        auto* bp = debug->break_points[i];
        std::cout << "break point : " << dvm_debug_get_file(debug, bp->file_id)
                  << " : " << bp->line << std::endl;
    }
}

void DebugCommander::PrintBreakPoints(dvm_debug_loc_info& loc_info)
{
    listing_.Reset();
    // Step-over uses the previous location as input, even on program exit.
    if (vm_->debug->call_stack->top < 0) {
        last_hit_loc_info_ = {};
        return;
    }
    last_hit_loc_info_ = loc_info;
    if (!loc_info.file_id)
        return;

    bool hit = dvm_debug_is_break_point(vm_->debug, loc_info.file_id, loc_info.line);
    std::cout << (hit ? "Break Point 에 걸림 : " : "실행 위치 : ")
              << dvm_debug_get_file(vm_->debug, loc_info.file_id)
              << " line : " << loc_info.line << std::endl;
    PrintCallStack();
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

