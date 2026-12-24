# Run from the tree whose DVM runtime is being measured.
HOST := $(dir $(abspath $(lastword $(MAKEFILE_LIST))))host.c
VM := .
include vm.mk
include embed/build.mk
.PHONY: host check-alignment
host:
	$(CC) $(EMBED_FLAGS) -Wall -O3 -DNDEBUG -ffp-contract=off $(EXTRA) $(EMBED_SRC) "$(HOST)" -Wl,--wrap=da_new -lm -o "$(OUT)"
check-alignment:
	$(CC) $(DVM_FLAGS) -O1 -g -fsanitize=undefined -fno-sanitize-recover=all \
	    $(addprefix dvm/allocator/,fb_allocator.c x_allocator.c fault_linux.c) "$(dir $(HOST))alignment.c" -o "$(OUT)"
	"$(OUT)"
