include vm.mk
BASE_FLAGS = $(DVM_FLAGS) -O3 -ffp-contract=off -fwrapv
.PHONY: base
base:
	$(CC) $(BASE_FLAGS) -DUSE_DVM test/backend/perf/run.c $(DVM_SRC) -lm -o $(WORK)/base
	$(CC) $(BASE_FLAGS) dvm/dvmi.c $(DVM_SRC) -lm -o $(WORK)/dvm
