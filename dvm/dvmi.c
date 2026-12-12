
#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

int main(int argc, char **argv) {
	int i;
	int input = 1;
	int run_twice = 0;
	int arc = 0;
	int debug = 0;
	dvm_ctx* vm;

	if (argc == 1) {
		printf("Usage : dvm [-v|-t|-r] <input file>");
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
		if (strcmp(argv[i], "-d") == 0) {
			debug = 1; // arc 설정
		}
		else
			input = i;
	}

	// 가상머신 생성
	vm = dvm_vm_create(arc, debug);

	init_internal_ffi(vm);
	init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);

	if (vm != NULL && dvm_interpret(vm, argv[input]) == 0) {
		dvm_run(vm);
	}

	if (run_twice) {
		//for (i = 0; i < 5; i++)
			dvm_run(vm);
	}

	dvm_vm_destroy(vm);

	return 0;
}
