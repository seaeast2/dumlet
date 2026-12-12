
#include <iostream>
#include <vector>
#include <string>

_EXTERN_C
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"
_END_EXTERN_C

#include "Utils.h"
#include "ObjDatabase.h"
#include "DebugCommander.h"


int main(int argc, char** argv)
{
    int i;
    int input = 1;
    int run_twice = 0;
    int arc = 0;
    dvm_ctx* vm;

    if (argc == 1) {
        printf("Usage : ddb [-v|-t|-r] <input file>");
        return 0;
    }

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-v") == 0) {
            verbose = 1;
        }
        if (strcmp(argv[i], "-t") == 0) {
            run_twice = 1;
        }
        if (strcmp(argv[i], "-r") == 0) {
            arc = 1; // arc 설정
        }
        else
            input = i;
    }

    // obj.json 로드
    ObjDatabase obj_db;
    std::string vm_filename = std::string(argv[input]);
    std::string obj_filename = ExtractFilename(vm_filename) + ".obj.json";
    obj_db.Load(obj_filename);
    //obj.Print();

    // 가상머신 생성
    vm = dvm_vm_create(arc, 1);
    if (!vm) {
        std::cerr << "virtual machine 생성에 실패하였습니다." << std::endl;
        return 0;
    }

    // ffi 설정
    init_internal_ffi(vm);
    init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);

    if (dvm_interpret(vm, argv[input]) != 0) {
        std::cerr << "virtual machine 실행 코드의 해석에 실패하였습니다." << std::endl;
        return 0;
    }

    std::string command;
    std::cout << "명령을 입력하세요 ('exit' 입력 시 프로그램 종료):" << std::endl;
    DebugCommander* commander = new DebugCommander(vm, &obj_db);

    while (true) {
        std::cout << "> ";
        std::getline(std::cin, command);

        if (command.empty())
            continue;

        // "exit" 명령어가 입력되면 프로그램 종료
        if (command == "exit")
            break;

        commander->Execute(command);

        // 입력된 명령어를 그대로 출력
        std::cout << "입력된 명령: " << command << std::endl;
    }

    std::cout << "프로그램을 종료합니다." << std::endl;

	
	return 0;
}