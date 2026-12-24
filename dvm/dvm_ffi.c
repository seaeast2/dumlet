#include "dvm.h"
#include "dvm_task.h"
#include "dvm_string.h"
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
	return (char*)dvm_string_data(g_vm->mem, addr);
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

static void cv_dr_alloc(void)
{
    int addr = dvm_mem_vmalloc(g_vm, REG(EDI), REG(ESI));
    dvm_set_type(g_vm->mem, addr, REG(EDX));
    REG(EAX) = addr;
}

static void cv_dr_type(void) { REG(EAX) = dvm_actual_type(g_vm->mem, REG(EDI), REG(ESI)); }
static void cv_dr_name(void) { REG(EAX) = dvm_type_name(g_vm->mem, REG(EDI)); }
static void cv_dr_is(void) { REG(EAX) = dvm_is_type(g_vm->mem, REG(EDI), REG(ESI)); }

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
#define TEXT_NAME(name) #name,
    static const char* const names[] = { DVM_TEXT_OPS(TEXT_NAME) };
#undef TEXT_NAME
    typedef char check_ffi_ranges[(DA_FFI_SLOT > 17 && DA_FFI_SLOT < 32 && 64+ds_count <= MAX_FFI) ? 1 : -1];
    (void)sizeof(check_ffi_ranges);
    dvm_ext_func_map[63] = "ds_host";
    for (int i = 0; i < ds_count; ++i)
        dvm_ext_func_map[64 + i] = names[i];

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
    dvm_ext_func_map[14] = "dr_alloc";
    ffi_converter_ptrs[14] = cv_dr_alloc;
    dvm_ext_func_map[15] = "dr_type";
    ffi_converter_ptrs[15] = cv_dr_type;
    dvm_ext_func_map[16] = "dr_name";
    ffi_converter_ptrs[16] = cv_dr_name;
    dvm_ext_func_map[17] = "dr_is";
    ffi_converter_ptrs[17] = cv_dr_is;
}

static void task_resource(void *owner, int kind, uint32_t value, int retain)
{
    dvm_mem *mem = (dvm_mem *)owner;
    if (kind == DA_LOCAL_STRING) dvm_string_release(mem,value);
    else if (kind == DA_LOCAL_OBJECT) dvm_arc_decref(mem,value);
    else if (kind == DA_STRING) {
        if (retain) dvm_string_retain(mem, value);
        else dvm_string_release(mem, value);
    } else if (kind == DA_OBJECT) {
        if (retain) dvm_arc_pin(mem, value);
        else dvm_arc_unpin(mem, value);
    }
}

void call_external_func(dvm_ctx* vm, int idx)
{
	g_vm = vm;
    if (vm->tasks && idx == DA_FFI_SLOT) {
        da_set_resource(vm->tasks, task_resource, vm->mem);
        REG(EAX) = (int32_t)da_invoke(vm->tasks, REG(EDI), REG(ESI), REG(EDX), REG(ECX));
#ifdef DVM_EMBEDDED
        if (da_error(vm->tasks)) dvm_trap(da_error(vm->tasks));
#endif
        return;
    }
    if (idx >= 64 && idx < 64 + ds_count) {
        enum dvm_text_op op = (enum dvm_text_op)(idx - 64);
        dvm_text_execute(vm->mem, op);
        if (op == ds_box_drop && REG(EAX)) dvm_mem_vmfree(vm, REG(EAX));
        return;
    }
    if (idx == 63) {
        /* The host owns the returned bytes only until its next invocation. */
        typedef const char* (*host_string)(const char*);
        host_string host = (host_string)ffi_ptrs[63];
        if (!host) die("missing ds_host callback");
        const char* result = host(get_string(REG(EDI)));
        REG(EAX) = result ? dvm_string_copy(vm->mem, result, strlen(result)) : 0;
        return;
    }
    if (idx >= 32)
        bind_external_vm((reg_u*)vm->mem->registers, vm->mem->mem_space,
                         idx == 34 ? get_string(REG(EDI)) : NULL);
    ffi_converter_ptrs[idx]();
}


#ifdef DVM_EMBEDDED
#define DVM_PRINT dvm_print
#else
#define DVM_PRINT printf
#endif
static void gprintf(dvm_ctx* vm, const char* fmt)
{
	int icnt = 0, fcnt = 0;
	int ireg[] = { REG(ESI), REG(EDX), REG(ECX), REG(R08), REG(R09) };
	float freg[] = { SSEREG(XMM0), SSEREG(XMM1), SSEREG(XMM2), SSEREG(XMM3), SSEREG(XMM4) };

	const char* p = fmt; // format 문자열 포인터
	while (*p) // format 문자열 끝까지 반복
	{
#ifdef DVM_EMBEDDED
        if (*p == '%' && (!p[1] || (p[1] == 'f' && fcnt >= 5) ||
                          (strchr("dcs", p[1]) && icnt >= 5)))
            dvm_trap("invalid printf arguments");
#endif
        if (*p == '%') // % 기호를 만나면
		{
			p++; // 다음 문자로 이동
			switch (*p) // 다음 문자에 따라 분기
			{
			case 'd': // 정수 출력
			{
				DVM_PRINT("%d", ireg[icnt++]);
				break;
			}
			case 'f': // 실수 출력
			{
				DVM_PRINT("%f", freg[fcnt++]);
				break;
			}
			case 'c': // 문자 출력
			{
				char c = (char)ireg[icnt++];
				DVM_PRINT("%c", c); // 표준 출력 함수로 출력
				break;
			}
			case 's': // 문자열 출력
			{
				char* s = get_string(ireg[icnt++]);
				//puts(s); // 표준 출력 함수로 출력
				DVM_PRINT("%s", s);
				break;
			}
			default: // 그 외의 경우
			{
				DVM_PRINT("%c", '%'); // % 기호 그대로 출력
				DVM_PRINT("%c", *p); // 다음 문자 그대로 출력
				break;
			}
			}
		}
		else // % 기호가 아니면
		{
			DVM_PRINT("%c", *p); // 그대로 출력
		}
		p++; // 다음 문자로 이동
	}
}
