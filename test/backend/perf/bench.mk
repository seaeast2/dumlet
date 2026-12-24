# Recompile the timed host for each build. Do not reuse CLI or probe objects.
VM ?= .
include $(VM)/vm.mk
PERF_DIR := $(dir $(firstword $(MAKEFILE_LIST)))
HOST ?= out/bench-dvm
.PHONY: host
host:
	mkdir -p "$(dir $(HOST))"
	gcc $(DVM_FLAGS) -O3 -DNDEBUG -ffp-contract=off $(RUNTIME_FLAGS) \
	    -DUSE_DVM "$(PERF_DIR)run.c" $(DVM_SRC) -lm -o "$(HOST)"
