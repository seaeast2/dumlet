#ifndef DVM_EXTERNAL_FFI_H_
#define DVM_EXTERNAL_FFI_H_

#if !defined(_WIN32)
#define DVMFFI_API
#elif defined(DVMFFI_EXPORTS)
#define DVMFFI_API __declspec(dllexport)
#else
#define DVMFFI_API __declspec(dllimport)
#endif

extern DVMFFI_API int ndvmffi;

DVMFFI_API int fndvmffi(void);


#define MAX_FFI 128

union reg_u {
	int i32;
	int* i32_ptr;
	float f32;

	union {
		short h;
		short l;
	} i16;
};
typedef union reg_u reg_u;

#ifdef _WIN32
typedef void(__cdecl* ffi_ptr)();
#else
typedef void(* ffi_ptr)();
#endif

extern DVMFFI_API const char* dvm_ext_func_map[MAX_FFI];
extern DVMFFI_API ffi_ptr ffi_ptrs[MAX_FFI];
extern DVMFFI_API ffi_ptr ffi_converter_ptrs[MAX_FFI]; // ffi 변환 함수들

#ifdef DVM
extern "C" DVMFFI_API void bind_external_vm(reg_u* regs, void* mem_space, const char* text);
extern "C" DVMFFI_API void init_external_ffi(reg_u * regs, void* mem_space);
extern "C" DVMFFI_API void set_ffi(ffi_ptr p, int idx);
#else
DVMFFI_API void bind_external_vm(reg_u* regs, void* mem_space, const char* text);
DVMFFI_API void init_external_ffi(reg_u* regs, void* mem_space);
DVMFFI_API void set_ffi(ffi_ptr p, int idx);
#endif


#endif
