LLVM_CONFIG ?= llvm-config-21
JIT_OUT ?= out/jit
JIT_BIN ?= out/dumlet-jit
JIT_OBJ = $(JIT_OUT)/obj
JIT_OPT ?= -O3 -DNDEBUG -ffp-contract=off
JIT_CPPFLAGS = $(CPPFLAGS) -I. -Ijit -Idumlet
JIT_LIBS = $(shell $(LLVM_CONFIG) --ldflags --libs orcjit native passes jitlink --system-libs) -pthread -lm
JIT_VM = $(patsubst ./%.c,$(JIT_OBJ)/%.o,$(DVM_SRC)) $(JIT_OBJ)/dvm/jit/bridge.o
JIT_COMMON = $(filter-out out/dumlet/main.o,$(OBJ))
JIT_LLVM = $(addprefix $(JIT_OBJ)/jit/llvm/,Eligibility.o Lower.o Orc.o)
JIT_RUNTIME = $(JIT_OBJ)/jit/Session.o $(JIT_OBJ)/jit/Source.o
JIT_DRIVER = $(JIT_OBJ)/jit/cli/Main.o
JIT_LIB = $(JIT_RUNTIME) $(JIT_LLVM) $(JIT_COMMON) $(JIT_VM)

.PHONY: jit test-jit jit-check
jit: $(JIT_BIN) $(JIT_OUT)/libdumlet-jit.a
jit-check:
	@command -v "$(LLVM_CONFIG)" >/dev/null || { echo "JIT needs LLVM 21 development files. Set LLVM_CONFIG to llvm-config-21." >&2; exit 1; }
	@case "$$($(LLVM_CONFIG) --version)" in 21.*) ;; *) echo "JIT needs LLVM 21" >&2; exit 1;; esac
$(JIT_BIN): $(JIT_DRIVER) $(JIT_LIB) | jit-check
	$(CXX) $(LDFLAGS) $^ $(JIT_LIBS) -o $@
$(JIT_OUT)/libdumlet-jit.a: $(JIT_LIB)
	$(AR) rcs $@ $^
$(JIT_OBJ)/jit/llvm/%.o: jit/llvm/%.cpp jit/build.mk | jit-check
	@mkdir -p $(@D)
	$(CXX) $(JIT_CPPFLAGS) $(CXXFLAGS) $(shell $(LLVM_CONFIG) --cxxflags) -std=c++17 $(JIT_OPT) -MMD -MP -c $< -o $@
$(JIT_OBJ)/test/jit/%.o: JIT_OPT = -O2 -ffp-contract=off
$(JIT_OBJ)/%.o: %.cpp jit/build.mk
	@mkdir -p $(@D)
	$(CXX) $(JIT_CPPFLAGS) $(CXXFLAGS) -std=c++17 $(JIT_OPT) -MMD -MP -c $< -o $@
$(JIT_OBJ)/%.o: %.c jit/build.mk vm.mk
	@mkdir -p $(@D)
	$(CC) $(JIT_CPPFLAGS) $(CFLAGS) $(DVM_FLAGS) -DDVM_ENABLE_JIT $(JIT_OPT) -fwrapv -MMD -MP -c $< -o $@

$(JIT_OUT)/orc-test: $(JIT_OBJ)/test/jit/orc.o $(JIT_OBJ)/test/jit/orc_host.o $(JIT_LLVM) $(JIT_COMMON)
	$(CXX) $(LDFLAGS) $^ $(JIT_LIBS) -o $@
$(JIT_OUT)/vm-test: $(JIT_OBJ)/test/jit/vm.o $(JIT_VM)
	$(CC) $(LDFLAGS) $^ -lm -o $@
$(JIT_OUT)/api-test: $(JIT_OBJ)/test/jit/api.o $(JIT_OUT)/libdumlet-jit.a
	$(CXX) $(LDFLAGS) $^ $(JIT_LIBS) -o $@
test-jit: jit all out/arc-probe $(JIT_OUT)/orc-test $(JIT_OUT)/vm-test $(JIT_OUT)/api-test
	$(JIT_OUT)/orc-test
	$(JIT_OUT)/vm-test
	$(JIT_OUT)/api-test
	python3 test/jit/run.py --bin out --suite all --out $(JIT_OUT)/tests
	python3 test/jit/debugger.py --bin out --out $(JIT_OUT)/tests
	python3 test/nested/run.py --bin out --backend jit

-include $(JIT_DRIVER:.o=.d) $(JIT_RUNTIME:.o=.d) $(JIT_LLVM:.o=.d) $(JIT_VM:.o=.d) $(wildcard $(JIT_OBJ)/test/jit/*.d)
