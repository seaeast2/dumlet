VM := .
include vm.mk
include embed/build.mk
TEST_FLAGS := -O1 -g -Wall
ifeq ($(SANITIZE),1)
TEST_FLAGS += -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie
endif
OUT ?= out
.PHONY: async-embed scheduler async-gpu
async-embed: $(EMBED_SRC) $(EMBED_HEADERS) test/async/runtime/embedded.c test/async/runtime/tests.mk
	$(CC) $(EMBED_FLAGS) $(TEST_FLAGS) $(EMBED_SRC) test/async/runtime/embedded.c -lm -o "$(OUT)/$@"
scheduler: dvm/dvm_task.c dvm/dvm_task.h test/async/runtime/scheduler.c
	$(CC) -std=c99 -Idvm $(TEST_FLAGS) -Werror dvm/dvm_task.c test/async/runtime/scheduler.c -o "$(OUT)/$@"
async-gpu: $(EMBED_SRC) $(EMBED_HEADERS) test/async/vulkan/host.c
	$(CC) $(EMBED_FLAGS) -I"$(VULKAN_INCLUDE)" -O2 $(EMBED_SRC) test/async/vulkan/host.c -lm -l:libvulkan.so.1 -o "$(OUT)/$@"
