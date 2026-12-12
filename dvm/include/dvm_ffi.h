#ifndef DVM_FFI_H_
#define DVM_FFI_H_

#ifdef DVM
extern "C" void init_internal_ffi(dvm_ctx* vm);
#else
void init_internal_ffi(dvm_ctx* vm);
#endif

#endif
