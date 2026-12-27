LJ_OUT ?= out/lightjit
LJ_BIN ?= out/dvm-lightjit
LJ_OPT ?= -O3 -ffp-contract=off -fwrapv
LJ_FLAGS = $(DVM_FLAGS) -I. -Idvm -DDVM_ENABLE_LIGHTJIT $(LJ_OPT)
LJ_SRC = $(DVM_SRC:./%=%) dvm/lightjit/runtime.c dvm/lightjit/verify.c dvm/lightjit/cache.c dvm/lightjit/emit.c
LJ_OBJ = $(patsubst %.c,$(LJ_OUT)/obj/%.o,$(LJ_SRC))
LJ_LIB = $(LJ_OUT)/libdvm-lightjit.a
.PHONY: lightjit test-lightjit
lightjit: $(LJ_BIN)
$(LJ_BIN): $(LJ_OUT)/obj/dvm/dvmi.o $(LJ_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -lm -o $@
$(LJ_LIB): $(LJ_OBJ)
	$(AR) rcs $@ $^
$(LJ_OUT)/obj/%.o: %.c vm.mk dvm/lightjit/build.mk
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LJ_FLAGS) -MMD -MP -c $< -o $@
-include $(LJ_OBJ:.o=.d) $(LJ_OUT)/obj/dvm/dvmi.d
$(LJ_OUT)/host: $(LJ_OUT)/obj/test/lightjit/host.o test/lightjit/abi.S $(LJ_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -lm -o $@
LJ_EMBED_SRC = $(LJ_SRC) embed/dvm_embed.c
LJ_EMBED_OBJ = $(patsubst %.c,$(LJ_OUT)/embedded/%.o,$(LJ_EMBED_SRC))
LJ_EMBED_LIB = $(LJ_OUT)/libdvm-embedded-lightjit.a
.PHONY: lightjit-embedded
lightjit-embedded: $(LJ_EMBED_LIB)
$(LJ_EMBED_LIB): $(LJ_EMBED_OBJ)
	$(AR) rcs $@ $^
$(LJ_OUT)/embedded/%.o: %.c vm.mk dvm/lightjit/build.mk
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LJ_FLAGS) -Iembed -DDVM_EMBEDDED -MMD -MP -c $< -o $@
$(LJ_OUT)/embed-test: $(LJ_OUT)/embedded/test/lightjit/embedded.o $(LJ_EMBED_LIB)
	$(CC) $(CFLAGS) $(LDFLAGS) $^ -Wl,--wrap=clock_gettime -lm -o $@
-include $(LJ_EMBED_OBJ:.o=.d) $(LJ_OUT)/embedded/test/lightjit/embedded.d $(LJ_OUT)/obj/test/lightjit/host.d
$(LJ_OUT)/arc-probe: test/backend/arc/probe.c $(LJ_LIB) dvm/lightjit/build.mk
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LJ_FLAGS) -DLJ_ARC_PROBE -MMD -MP -MF $@.d -MT $@ $< $(LJ_LIB) $(LDFLAGS) -lm -o $@
-include $(LJ_OUT)/arc-probe.d
.PHONY: lightjit-hosts test-lightjit-language test-lightjit-arc
test-lightjit-arc: $(LJ_OUT)/arc-probe out/dumletc out/dvm out/arc-probe
	python3 test/lightjit/arc.py --probe $(LJ_OUT)/arc-probe
lightjit-hosts: lightjit $(LJ_OUT)/host $(LJ_OUT)/embed-test
test-lightjit-language: lightjit out/dumletc out/dl out/arc-probe
	python3 test/lightjit/language.py
test-lightjit: lightjit-hosts out/dumletc out/dvm
	python3 test/lightjit/run.py --suite all
