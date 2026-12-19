# Use the system RapidJSON headers unless a local include directory is provided.
RAPIDJSON_INCLUDE ?= $(wildcard ../rapidjson/include)
ifneq ($(RAPIDJSON_INCLUDE),)
CPPFLAGS += -isystem "$(RAPIDJSON_INCLUDE)"
endif
SOURCES := $(shell find dumlet -name '*.cpp' | sort)
OBJ := $(patsubst %.cpp,out/%.o,$(SOURCES))
VM := .
include vm.mk

.PHONY: all test clean
all: out/dumletc out/dvm

out/dumletc: $(OBJ)
	$(CXX) $(LDFLAGS) $^ -o $@

out/%.o: %.cpp Makefile
	@mkdir -p $(@D)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) -std=c++17 -Idumlet -MMD -MP -c $< -o $@
-include $(OBJ:.o=.d)

out/dvm: $(DVM_SRC) dvm/dvmi.c $(wildcard dvm/include/*.h dvm/*.inc dvm/*.h dvm_ffi/include/*.h dvm/allocator/*.h) vm.mk Makefile
	@mkdir -p out
	$(CC) $(CFLAGS) $(DVM_FLAGS) $(filter %.c,$^) $(LDFLAGS) -lm -o $@

test: all
	out/dumletc --verify-ir -o out/arr.vm test/arr_01.dum
	@test "$$(out/dvm out/arr.vm)" = 100
	@echo "arr_01 passed (100)"

clean:
	rm -rf out
