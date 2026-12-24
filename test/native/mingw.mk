# Cross-compile the PE64 tools used by test/native/wine.py on Linux.
OUT ?= out/native-c/mingw
MINGW_CXX ?= x86_64-w64-mingw32-g++-posix
WINDRES ?= x86_64-w64-mingw32-windres
FLAGS := -std=c++17 -O0 -DNDEBUG -MMD -MP -Idumlet
ifneq ($(RAPIDJSON_INCLUDE),)
FLAGS += -isystem "$(RAPIDJSON_INCLUDE)"
endif
SOURCES := $(shell find dumlet -name '*.cpp' | sort) $(wildcard ddriver/ddriver_cpp/*.cpp)
OBJECTS := $(patsubst %.cpp,$(OUT)/%.o,$(SOURCES))
.PHONY: all
all: $(OUT)/dumlet.exe $(OUT)/dl.exe
$(OUT)/%.o: %.cpp test/native/mingw.mk
	@mkdir -p "$(@D)"
	$(MINGW_CXX) $(FLAGS) -c "$<" -o "$@"
$(OUT)/manifest.o: ddriver/utf8.manifest test/native/mingw.mk
	@mkdir -p "$(@D)"
	echo '1 24 "ddriver/utf8.manifest"' > "$(OUT)/app.rc"
	$(WINDRES) --preprocessor="$(MINGW_CXX)" --preprocessor-arg=-E --preprocessor-arg=-xc \
	    "$(OUT)/app.rc" -O coff -o "$@"
$(OUT)/dumlet.exe: $(filter $(OUT)/dumlet/%,$(OBJECTS)) $(OUT)/manifest.o
	$(MINGW_CXX) -static $^ -o "$@"
$(OUT)/dl.exe: $(filter $(OUT)/ddriver/%,$(OBJECTS)) $(OUT)/manifest.o
	$(MINGW_CXX) -static $^ -o "$@"
-include $(OBJECTS:.o=.d)
