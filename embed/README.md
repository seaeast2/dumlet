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

## Async programs

Compile an `async Task main()` with the same compiler. Load the complete file
including its `!async_v1` header. The instance owns its scheduler and preserves
its globals between calls. Use `dvm_tick` on the instance's owner thread.
`dvm_resume` remains the entry point for synchronous programs.

```c
dvm_result state = dvm_tick(instance, frame_no, game_time_ms, 1000000, 200000);
if (state == DVM_FRAME || state == DVM_DONE)
    fputs(dvm_output(instance), stdout);
else
    fprintf(stderr, "%s\n", dvm_last_error());
```

- Pass nondecreasing unsigned 64-bit frame numbers and integer milliseconds.
  A repeated frame can deliver external results and elapsed timers.
  `nextFrame()` only wakes on a larger frame number.
- Each tick shares one instruction and CPU microsecond budget across tasks.
  Read the output before the next tick. Call again on `DVM_FRAME`. On
  `DVM_DONE`, `DVM_LIMIT` or a terminal error, destroy the instance.
  A wrong entry point or reversed clock is rejected before execution and
  can be corrected. Callbacks must return promptly. Returning `DVM_SUSPEND`
  during a tick fails the instance.
- Between ticks, call `dvm_request_token(instance, key, &token)` for the oldest
  unposted registration. For `waitKey(k)`, use the nonnegative key. For
  `waitAnimation(k)`, set bit 31 on the key. Deliver one registration with
  `dvm_post_event(instance, token, 1, result)`. Repeat the lookup to serve
  more listeners. An early event has no registration and is discarded.
  The next tick delivers accepted results in registration order.
- Posting returns 1 on acceptance, 0 for a stale, duplicate or foreign token
  and -1 on failure. Report provider failure with success set to zero.
  Retire host registrations before destruction. Never call through a freed
  instance pointer. Worker threads must marshal completion onto the owner.
- For the GPU example, bind `da_submit_increment` to an available slot in
  32–62. Submit work and return a unique integer request key. Once the fence
  signals and the output is visible to the CPU, post the matching token.
  Keep driver resources alive until in-flight work has drained.

See the [host tests](../test/async/runtime/embedded.c) and the
[Vulkan example](../test/async/vulkan/host.c). Run the instrumented suite
with `python3 test/async/run.py --target embedded --all-modes --sanitize --out out/async`.
