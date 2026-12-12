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
cqueue* g_deadmems; // ref count 가 0 된 죽은 메모리 목록
darray* g_tmpmems; // 이름없는 메모리 할당을 처리하기 위한 중간 객체

static void gprintf(dvm_ctx* vm, const char* fmt);
// VM 주소 위치 에서 머신 string 주소 반환
static char* get_string(int addr)
{
	return (char*)g_vm->mem->mem_space + addr;
}

// VM 주소 => 머신 주소로 반환
static unsigned int* get_native_addr(int addr)
{
	return (unsigned int*)((unsigned char*)g_vm->mem->mem_space + addr);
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
	// vmalloc
	REG(EAX) = dvm_mem_vmalloc(g_vm, REG(EDI), REG(ESI));
	// 생성된 메모리의 주소를 임시 메모리 목록에 등록
	if(g_vm->mem->arc)
		darray_push_back(g_tmpmems, REG(EAX));
}

static void cv_vmfree()
{
	// vmfree
	dvm_mem_vmfree(g_vm, REG(EDI));
}

static void cv_setref()
{ // refcnt 를 0으로 초기화
	/*
	* void setref(object o)
	* 모든 객체의 -4 에 type 정보, refcnt 정보 저장
	31  16bit     16bit 0
	+----------+--------+ <== -4
	| refcnt   | vtnum  |
	+----------+--------+ <== 0 : 여기 위치
	|      obj top      |
	|         ...       |
	*/
	if (!REG(EDI))
		return;

	uint32_t* obj_top = get_native_addr(REG(EDI));
	*(obj_top - 1) = *(obj_top - 1) & 0x0000ffff; // 상위 16bit 는 refcnt
}

static void cv_refcnt()
{
	/*
	* int refcnt(object o)
	* 모든 객체의 -4 에 type 정보, refcnt 정보 저장
	31  16bit     16bit 0      
	+----------+--------+ <== -4
	| refcnt   | vtnum  |
	+----------+--------+ <== 0 : 여기 위치
	|      obj top      |
	|         ...       |
	*/
	if (!REG(EDI))
	{
		REG(EAX) = -1;
		return;
	}

	// refence count 를 반환
	uint32_t* obj_top = get_native_addr(REG(EDI));
	uint32_t ref_cnt = *(obj_top - 1) >> 16; // 상위 16bit 는 refcnt
	REG(EAX) = ref_cnt;
}

static void cv_incref()
{
	/*
	* void incref(object o)
	* 모든 객체의 -4 에 type 정보, refcnt 정보 저장
	31  16bit     16bit 0
	+----------+--------+ <== -4
	| refcnt   | vtnum  |
	+----------+--------+ <== 0 : 여기 위치
	|      obj top      |
	|         ...       |
	*/
	if (!REG(EDI))
		return;

	// refence count 를 반환
	uint32_t* obj_top = get_native_addr(REG(EDI));
	uint32_t ref_cnt = *(obj_top - 1) >> 16; // 상위 16bit 는 refcnt
	if (!ref_cnt) { 
		// ref_cnt 가 0인경우 눈먼 메모리 임시 목록에서 제거
		darray_remove(g_tmpmems, REG(EDI));
		// Bug #3197 함수 리턴문에서 자동 삽입 decref() 에 의해 deadmem 에 등록되는 객체로 인한 오류
		// 혹시 앞의 함수 호출에서 decref() 에 의해 g_deadmems 에 등록되었으면 취소함
		if (g_deadmems->items[g_deadmems->rear] == REG(EDI)) {
			g_deadmems->items[g_deadmems->rear] = 0;
			if (g_deadmems->front == g_deadmems->rear)
				g_deadmems->front = g_deadmems->rear = -1;
			else
				g_deadmems->rear--;
		}
	}
	ref_cnt++;
	*(obj_top - 1) = ref_cnt << 16 | (*(obj_top - 1) & 0x0000ffff);
}

static void cv_decref()
{
	/*
	* void decref(object o)
	* 모든 객체의 -4 에 type 정보, refcnt 정보 저장
	31  16bit     16bit 0
	+----------+--------+ <== -4
	| refcnt   | vtnum  |
	+----------+--------+ <== 0 : 여기 위치
	|      obj top      |
	|         ...       |
	*/
	if (!REG(EDI))
		return;

	// refence count 를 반환
	uint32_t* obj_top = get_native_addr(REG(EDI));
	uint32_t ref_cnt = *(obj_top - 1) >> 16; // 상위 16bit 는 refcnt
	ref_cnt--;
	*(obj_top - 1) = ref_cnt << 16 | (*(obj_top - 1) & 0x0000ffff);
	
	// ref count 가 0 이 되면 죽은 메모리 목록에 등록
	if (ref_cnt == 0)
		cque_enqueue(g_deadmems, REG(EDI));
}

static void cv_deadmem()
{
	/*
	* object nullref() : 
	*/
	int deadmem = cque_dequeue(g_deadmems);
	if (deadmem < 0)
	{ 
		REG(EAX) = 0;
		return;
	}
	REG(EAX) = deadmem;
}

static void cv_vtnum()
{
	/*
	* void decref(object o)
	* 모든 객체의 -4 에 type 정보, refcnt 정보 저장
	31  16bit     16bit 0
	+----------+--------+ <== -4
	| refcnt   | vtnum  |
	+----------+--------+ <== 0 : 여기 위치
	|      obj top      |
	|         ...       |
	*/

	if (!REG(EDI)) 
	{
		REG(EAX) = -1;
		return;
	}

	uint32_t* obj_top = get_native_addr(REG(EDI));
	uint32_t vtnum = *(obj_top - 1) & 0xffff; // 하위 16bit 는 vtnum
	REG(EAX) = vtnum;
}

// 이름 없는 눈먼 메모리를 삭제 목록에 등록
/*
void foo() {
	new AA(); // 이름 없는 객체 생성시 g_tmpmems 에 등록 한다.
}
*/
static void cv_reg_deadmem()
{
	if (!g_tmpmems->size)
		return;

	// 눈먼 메모리들을 삭제 큐에 등록
	for (int i = 0; i < g_tmpmems->size; i++)
		cque_enqueue(g_deadmems, g_tmpmems->items[i]);
	g_tmpmems->size = 0;
}

// ffi 변환 함수들 끝 =======================================

void init_internal_ffi(dvm_ctx* vm)
{
	g_vm = vm;

	// 죽은 메모리 목록 초기화
	g_deadmems = (cqueue*)malloc(sizeof(cqueue));
	cque_init(g_deadmems);
	// 임시 메모리 목록 초기화
	g_tmpmems = (darray*)malloc(sizeof(darray));
	darray_init(g_tmpmems);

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