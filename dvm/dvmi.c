#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"

int main(int argc, char **argv) {
	int twice = 0, arc = 0, debug = 0;
	char *file = NULL;
	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-v")) verbose = 1;
		else if (!strcmp(argv[i], "-t")) twice = 1;
		else if (!strcmp(argv[i], "-r")) arc = 1;
		else if (!strcmp(argv[i], "-d")) debug = 1;
		else if (!file && argv[i][0] != '-') file = argv[i];
		else return 2;
	}
	if (!file) {
		fprintf(stderr, "Usage: dvm [-v] [-t] [-r] [-d] file.vm\n");
		return 2;
	}

	dvm_ctx *vm = dvm_vm_create(arc, debug);
	if (!vm) return 1;
	init_internal_ffi(vm);
	init_external_ffi((reg_u*)vm->mem->registers, vm->mem->mem_space);
	int status = dvm_interpret(vm, file);
	if (!status) {
		dvm_run(vm);
		if (twice) dvm_run(vm);
	}
	dvm_vm_destroy(vm);
	return status != 0;
}
