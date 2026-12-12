#include "dvm.h"
#include "dvm_ffi.h"
#include "dvm_external_ffi.h"


#define REG(x) g_vm->mem->registers[(x)].i32
#define SSEREG(x) g_vm->mem->registers[(x)].f32

typedef int		(*int_func_void)();				// int func()
typedef int		(*int_func_int)(int);			// int func(int)
typedef int		(*int_func_str)(char*);			// int func(char*)
typedef int		(*int_func_str_str_int_int_int)(char*, char*, int, int, int); // int func(char*, char*, int, int, int)
typedef void	(*void_func_int_int)(int, int); // void func(int, int)
typedef void	(*void_func_int)(int);			// void func(int)
typedef float	(*float_func_int_int)(int, int);// float func(int, int)
typedef void	(*void_func_int_int_float)(int, int, float); // void func(int, int, float)

dvm_ctx* g_vm;
static void gprintf(dvm_ctx* vm, const char* fmt);
// VM 주소 위치 에서 머신 string 주소 반환
static char* get_string(int addr)
{
	return (char*)g_vm->mem->mem_space + addr;
}

// ffi 변환 함수들 =======================================
/*
정수 인자 레지스터 : EDI, ESI, EDX, ECX, R8, R9,
정수 반환 레지스터 : EAX
실수 인자 레지스터 : XMM0 ~ XMM14
실수 반환 레지스터 : XMM0
*/
static void cv_printf()
{
	// str = (char*)vm->mem->mem_space + REG(EDI);
	gprintf(g_vm, get_string(REG(EDI)));
}

static void cv_vmalloc()
{
	REG(EAX) = dvm_mem_vmalloc(g_vm, REG(EDI), REG(ESI));
}

static void cv_vmfree()
{
	dvm_mem_vmfree(g_vm, REG(EDI));
}

static void cv_setref()
{
	dvm_arc_setref(g_vm->mem, REG(EDI));
}

static void cv_refcnt()
{
	REG(EAX) = REG(EDI) ? (int)(dvm_arc_header(g_vm->mem, REG(EDI)) >> 16) : -1;
}

static void cv_incref()
{
	dvm_arc_incref(g_vm->mem, REG(EDI));
}

static void cv_decref()
{
	dvm_arc_decref(g_vm->mem, REG(EDI));
}

static void cv_deadmem()
{
	REG(EAX) = dvm_arc_deadmem(g_vm->mem);
}

static void cv_vtnum()
{
	REG(EAX) = REG(EDI) ? (int)(dvm_arc_header(g_vm->mem, REG(EDI)) & UINT16_MAX) : -1;
}

static void cv_reg_deadmem()
{
	dvm_arc_reg_deadmem(g_vm->mem);
}

static void cv_arc_pin()
{
	dvm_arc_pin(g_vm->mem, REG(EDI));
}

static void cv_arc_unpin()
{
	dvm_arc_unpin(g_vm->mem, REG(EDI));
}

static void cv_arc_array()
{
	dvm_arc_array(g_vm->mem, REG(EDI), REG(ESI));
}

static void cv_arc_delete()
{
	REG(EAX) = dvm_arc_delete(g_vm->mem, REG(EDI));
}

void init_internal_ffi(dvm_ctx* vm)
{
	g_vm = vm;

	dvm_ext_func_map[0] = "printf"; // 0
	ffi_converter_ptrs[0] = cv_printf;

	dvm_ext_func_map[1] = "vmalloc"; // 1
	ffi_converter_ptrs[1] = cv_vmalloc;

	dvm_ext_func_map[2] = "vmfree"; // 2
	ffi_converter_ptrs[2] = cv_vmfree;
	
	dvm_ext_func_map[3] = "setref"; // 3
	ffi_converter_ptrs[3] = cv_setref;
	
	dvm_ext_func_map[4] = "refcnt"; // 4
	ffi_converter_ptrs[4] = cv_refcnt;
	
	dvm_ext_func_map[5] = "incref"; // 5
	ffi_converter_ptrs[5] = cv_incref;
	
	dvm_ext_func_map[6] = "decref"; // 6
	ffi_converter_ptrs[6] = cv_decref;
	
	dvm_ext_func_map[7] = "deadmem"; // 7
	ffi_converter_ptrs[7] = cv_deadmem;
	
	dvm_ext_func_map[8] = "vtnum"; // 8
	ffi_converter_ptrs[8] = cv_vtnum;
	
	dvm_ext_func_map[9] = "reg_deadmem"; // 9
	ffi_converter_ptrs[9] = cv_reg_deadmem;

	dvm_ext_func_map[10] = "arc_pin";
	ffi_converter_ptrs[10] = cv_arc_pin;

	dvm_ext_func_map[11] = "arc_unpin";
	ffi_converter_ptrs[11] = cv_arc_unpin;

	dvm_ext_func_map[12] = "arc_array";
	ffi_converter_ptrs[12] = cv_arc_array;

	dvm_ext_func_map[13] = "arc_delete";
	ffi_converter_ptrs[13] = cv_arc_delete;
}

void call_external_func(dvm_ctx* vm, int idx)
{
	ffi_converter_ptrs[idx]();
}


static void gprintf(dvm_ctx* vm, const char* fmt)
{
	int icnt = 0, fcnt = 0;
	int ireg[] = { REG(ESI), REG(EDX), REG(ECX), REG(R08), REG(R09) };
	float freg[] = { SSEREG(XMM0), SSEREG(XMM1), SSEREG(XMM2), SSEREG(XMM3), SSEREG(XMM4) };

	const char* p = fmt; // format 문자열 포인터
	while (*p) // format 문자열 끝까지 반복
	{
		if (*p == '%') // % 기호를 만나면
		{
			p++; // 다음 문자로 이동
			switch (*p) // 다음 문자에 따라 분기
			{
			case 'd': // 정수 출력
			{
				printf("%d", ireg[icnt++]);
				break;
			}
			case 'f': // 실수 출력
			{
				printf("%f", freg[fcnt++]);
				break;
			}
			case 'c': // 문자 출력
			{
				char c = (char)ireg[icnt++];
				putchar(c); // 표준 출력 함수로 출력
				break;
			}
			case 's': // 문자열 출력
			{
				char* s = (char*)vm->mem->mem_space + ireg[icnt++];
				//puts(s); // 표준 출력 함수로 출력
				fputs(s, stdout);
				break;
			}
			default: // 그 외의 경우
			{
				putchar('%'); // % 기호 그대로 출력
				putchar(*p); // 다음 문자 그대로 출력
				break;
			}
			}
		}
		else // % 기호가 아니면
		{
			putchar(*p); // 그대로 출력
		}
		p++; // 다음 문자로 이동
	}
}