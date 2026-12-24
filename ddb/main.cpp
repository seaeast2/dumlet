
#include <iostream>
#include <vector>
#include <string>

extern "C" {
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
}

#include "Utils.h"
#include "ObjDatabase.h"
#include "DebugCommander.h"


int main(int argc, char** argv)
{
    std::string clock;
    int input = 0;
    int arc = 0;
    std::vector<std::string> sourceDirs;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "-v") == 0) verbose = 1;
        else if (!strncmp(argv[i], "--async-clock=", 14)) clock = argv[i]+14;
        else if (strcmp(argv[i], "-r") == 0) arc = 1;
        else if (strcmp(argv[i], "-t") == 0) continue; // Legacy no-op.
        else if (strcmp(argv[i], "--source-dir") == 0 && i + 1 < argc && *argv[i + 1])
            sourceDirs.emplace_back(argv[++i]);
        else if (!input && argv[i][0] != '-') input = i;
        else { input = 0; break; }
    }
    if (!input) {
        std::cerr << "Usage: ddb [-v] [-r] [--source-dir DIR]... file.vm" << std::endl;
        return 2;
    }

    ObjDatabase obj_db;
    std::string vm_filename = std::string(argv[input]);
    std::string obj_filename = ExtractFilename(vm_filename) + ".obj.json";
    if (!obj_db.Load(obj_filename))
        return 1;

    // 가상머신 생성
    auto* vm = dvm_vm_create(arc, 1);
    if (!vm) {
        std::cerr << "virtual machine 생성에 실패하였습니다." << std::endl;
        return 1;
    }

    // ffi 설정
    init_internal_ffi(vm);
    init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);

    if (dvm_interpret(vm, argv[input]) != 0) {
        std::cerr << "virtual machine 실행 코드의 해석에 실패하였습니다." << std::endl;
        dvm_vm_destroy(vm);
        return 1;
    }

    std::string command;
    std::cout << "명령을 입력하세요 ('exit' 입력 시 프로그램 종료):" << std::endl;
    DebugCommander commander(vm, &obj_db, SourceListing(sourceDirs, vm_filename));

    commander.SetClock(clock);
    while (true) {
        std::cout << "> ";
        if (!std::getline(std::cin, command))
            break;

        if (command.empty())
            continue;

        // "exit" 명령어가 입력되면 프로그램 종료
        if (command == "exit")
            break;

        commander.Execute(command);

        // 입력된 명령어를 그대로 출력
        std::cout << "입력된 명령: " << command << std::endl;
    }

    dvm_vm_destroy(vm);
    std::cout << "프로그램을 종료합니다." << std::endl;
    return 0;
}
