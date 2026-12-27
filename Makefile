# Use the system RapidJSON headers unless a local include directory is provided.
RAPIDJSON_INCLUDE ?= $(wildcard ../rapidjson/include)
ifneq ($(RAPIDJSON_INCLUDE),)
CPPFLAGS += -isystem "$(RAPIDJSON_INCLUDE)"
endif
SOURCES := $(shell find dumlet -name '*.cpp' | sort)
OBJ := $(patsubst %.cpp,out/%.o,$(SOURCES))
VM := .
include vm.mk
VM_OBJ := $(patsubst ./%.c,out/runtime/%.o,$(DVM_SRC))
DDB_OBJ := $(patsubst ddb/%.cpp,out/debugger/%.o,$(wildcard ddb/*.cpp))
DL_OBJ := $(patsubst %.cpp,out/%.o,$(wildcard ddriver/ddriver_cpp/*.cpp))
# probe.c includes these implementations to instrument allocations and execution.
PROBE_OBJ := $(filter-out out/runtime/dvm/dvm.o out/runtime/dvm/dvm_memory.o out/runtime/dvm/allocator/fb_allocator.o,$(VM_OBJ))

.PHONY: all test clean
all: out/dumletc out/dl out/dvm out/ddb

out/dl: $(DL_OBJ) | out/dumletc
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $^ -o $@

out/arc-probe: test/backend/arc/probe.c $(PROBE_OBJ) vm.mk Makefile
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DVM_FLAGS) -MMD -MP -MF $@.d -MT $@ $< $(PROBE_OBJ) $(LDFLAGS) -lm -o $@

-include $(DL_OBJ:.o=.d) out/arc-probe.d

out/dumletc: $(OBJ)
	$(CXX) $(LDFLAGS) $^ -o $@

out/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Idumlet -MMD -MP -c $< -o $@

out/runtime/%.o: %.c vm.mk Makefile
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(DVM_FLAGS) -MMD -MP -c $< -o $@

out/debugger/%.o: ddb/%.cpp vm.mk Makefile
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 $(filter -I%,$(DVM_FLAGS)) -MMD -MP -c $< -o $@

-include $(OBJ:.o=.d) $(VM_OBJ:.o=.d) out/runtime/dvm/dvmi.d $(DDB_OBJ:.o=.d)

out/dvm: out/runtime/dvm/dvmi.o $(VM_OBJ)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -lm -o $@

out/ddb: $(DDB_OBJ) $(VM_OBJ)
	$(CXX) $(CXXFLAGS) $(LDFLAGS) $^ -lm -o $@

test: all
	out/dumletc --verify-ir -o out/arr.vm test/arr_01.dum
	@test "$$(out/dvm out/arr.vm)" = 100
	@echo "arr_01 passed (100)"

clean:
	rm -rf out

.PHONY: test-docs
test-docs: out/dumletc out/dvm
	python3 test/grammar/run.py out/dumletc
	python3 test/grammar/docs.py --bin out

.PHONY: test-linux
out/%-tests: test/backend/%_tests.cpp $(filter-out out/dumlet/main.o,$(OBJ))
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Idumlet $^ $(LDFLAGS) -o $@

.PHONY: test-backend
test-backend: out/ir-tests out/lowering-tests out/machine-tests
	out/ir-tests
	out/lowering-tests
	out/machine-tests out/

.PHONY: test-nested test-nested-all
test-nested: out/dumletc out/dvm
	python3 test/nested/run.py --bin out --backend dvm

test-nested-all: out/dumletc out/dvm jit
	python3 test/nested/run.py --bin out --backend all --cc "$(CC)"

test-linux: test out/arc-probe test-backend test-nested
	$(MAKE) -f embed/test.mk test
	python3 test/linux.py

.PHONY: test-native native-sdk
test-native: out/dumletc out/dl out/dvm
	python3 test/native/run.py --bin out --cc "$(CC)" --out out/native-c
	python3 test/nested/run.py --bin out --backend native-c --cc "$(CC)"

NATIVE_SDK ?= out/native-sdk
native-sdk: out/dumletc out/dl
	python3 ddriver/package.py --bin out --out "$(NATIVE_SDK)"

# Optional, and intentionally outside all / test-linux.
include jit/build.mk
include dvm/lightjit/build.mk
