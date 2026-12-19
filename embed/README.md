# Linux embedded DVM

Include `vm.mk` then `embed/build.mk`. Compile EMBED_SRC with EMBED_FLAGS as
C objects separately from the standalone DVM. The two builds share the
instruction loop. Use only trusted compiler output. No thread safety or
sandboxing is provided. Call from a single thread, outside any host callback.

1. Compile with `dumletc --verify-ir -d --depfile out.deps -o out.vm ...`.
   The optional dependency file contains NUL-terminated source paths in parse
   order, including imports. The debug option adds file and line locations.
2. Pass the bytes of out.vm and host bindings to dvm_program_load. Instances
   retain the program. Release the caller's reference when done.
3. Each instance owns its data, heap, stack and saved registers. A program
   owns a stable register bank referenced by the parser. dvm_resume copies
   registers in and out. Return DVM_SUSPEND from a host function to yield.
   The next resume supplies its return value. Drain dvm_output after each
   successful call. Output is limited to 4095 bytes per call.
4. Stop on DONE, LIMIT or ERROR. Read dvm_last_error immediately on failure.
   Destroy suspended or completed instances with dvm_instance_destroy.
   No interpreter state may be used across threads or re-entered. Native
   callbacks must be bounded and must not throw across the C boundary.

Run `make -f embed/test.mk test` with Linux GCC and ASan/UBSan.
