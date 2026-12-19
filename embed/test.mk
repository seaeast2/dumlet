VM := .
include vm.mk
include embed/build.mk
.PHONY: test
test: out/test-embed
	$(MAKE) out/dumletc
	out/dumletc --verify-ir -d -o out/isolation.vm embed/isolation.dum
	timeout 10 out/test-embed
out/test-embed: $(EMBED_SRC) $(EMBED_HEADERS) embed/test.c embed/test.mk
	mkdir -p out
	$(CC) $(EMBED_FLAGS) -g -O1 -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie $(EMBED_SRC) embed/test.c -lm -o $@
