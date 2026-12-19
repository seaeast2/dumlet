// dvm_external_ffi.c : Defines the exported functions for the DLL.
//

#include "framework.h"
#include "dvm_external_ffi.h"



// This is an example of an exported variable
DVMFFI_API int ndvmffi = 0;

// This is an example of an exported function.
DVMFFI_API int fndvmffi(void)
{
	return 0;
}

enum REG
{
	EAX,	// 0
	EBX,	// 1
	ECX,	// 2
	EDX,	// 3
	ESI,	// 4
	EDI,	// 5
	ESP,	// 6
	EBP,	// 7
	EIP,	// 8
	R08,	// 9
	R09,	// 10
	R10,	// 11
	R11,	// 12
	R12,	// 13
	R13,	// 14
	R14,	// 15
	R15,	// 16
	XMM0,	// 17 /* sse */
	XMM1,	// 18
	XMM2,	// 19
	XMM3,	// 20
	XMM4,	// 21
	XMM5,	// 22
	XMM6,	// 23
	XMM7,	// 24
	XMM8,	// 25
	XMM9,	// 26
	XMM10,	// 27
	XMM11,	// 28
	XMM12,	// 29
	XMM13,	// 30
	XMM14,	// 31
	XMM15,	// 32
};

#define REG(x) g_registers[(x)].i32
#define SSEREG(x) g_registers[(x)].f32


typedef int		(*int_func_void)();				// int func()
typedef int		(*int_func_int)(int);			// int func(int)
typedef int		(*int_func_int_str)(int, char*);// void func(int, char*)
typedef int     (*int_func_int_int_float)(int, int, float); // void func(int, int, float)
typedef int		(*int_func_str)(char*);			// int func(char*)
typedef int		(*int_func_str_str_int_int_int)(char*, char*, int, int, int); // int func(char*, char*, int, int, int)

typedef void	(*void_func_int)(int);			// void func(int)
typedef void	(*void_func_int_int)(int, int); // void func(int, int)
typedef void    (*void_func_int_int_int)(int, int, int); // void func(int, int, int)
typedef void	(*void_func_int_int_float)(int, int, float); // void func(int, int, float)
typedef void	(*void_func_str)(char*);		// void func(char*)
typedef void	(*void_func_str_int)(char*, int);// void func(char*, int)

typedef float   (*float_func_void)();           // float func()
typedef float	(*float_func_int_int)(int, int);// float func(int, int)

//                              return-f-params
int_func_void					ifv;
int_func_int					ifi;
int_func_int_str				ifis;
int_func_int_int_float          ifiif;
int_func_str					ifs;
int_func_str_str_int_int_int	ifssiii;

void_func_int					vfi;
void_func_int_int				vfii;
void_func_int_int_int           vfiii;
void_func_int_int_float			vfiif;
void_func_str					vfs;
void_func_str_int				vfsi;

float_func_void                 ffv;
float_func_int_int				ffii;


reg_u* g_registers = 0; // dvm 레지스터 포인터 시작위치
void* g_mem_space = 0; // dvm 가상머신 메모리 포인터 시작위치

DVMFFI_API const char* dvm_ext_func_map[MAX_FFI];
DVMFFI_API ffi_ptr ffi_ptrs[MAX_FFI];
DVMFFI_API ffi_ptr ffi_converter_ptrs[MAX_FFI];



DVMFFI_API void set_ffi(ffi_ptr p, int idx)
{
	ffi_ptrs[idx] = p;
}


// ffi 변환 함수들 =======================================
//	정수 인자 레지스터 : EDI, ESI, EDX, ECX, R8, R9,
//	정수 반환 레지스터 : EAX
//	실수 인자 레지스터 : XMM0 ~ XMM14
//	실수 반환 레지스터 : XMM0

// VM 주소 위치 에서 머신 string 주소 반환
static char* get_string(int addr)
{
	return (char*)g_mem_space + addr;
}

static void cv_dumlet_scene_create()
{
	// const dumlet_object_id dumlet_scene_create(); 
	/*ifv = (int_func_void)(void*)ffi_ptrs[32];
	REG(EAX) = ifv();*/
}

static void cv_dumlet_sprite_create()
{
	// const dumlet_object_id dumlet_sprite_create();
	/*ifv = (int_func_void)(void*)ffi_ptrs[33];
	REG(EAX) = ifv();*/
}

static const char* borrowed_text;
static void cv_dumlet_image_create()
{
	// const dumlet_object_id dumlet_image_create(const char* _path);
	int_func_str create = (int_func_str)ffi_ptrs[34];
	REG(EAX) = create ? create(borrowed_text ? (char*)borrowed_text : get_string(REG(EDI))) : 0;
}


static void cv_dumlet_text_create_ansi()
{
	// "dumlet_text_create_ansi"
	/*
	const dumlet_object_id dumlet_text_create_ansi(const char* _font_path,
			const char* _utf8_str,
			int32_t _font_size = 12,
			uint32_t _color = 0xFFFFFFFFU,
			dumlet_align _align = dumlet_align::middleLeft
		);
	*/
	/*ifssiii = (int_func_str_str_int_int_int)(void*)ffi_ptrs[35];
	REG(EAX) = ifssiii(get_string(REG(EDI)), get_string(REG(ESI)),
		REG(EDX), REG(ECX), REG(R08));*/
}

static void cv_dumlet_text_create_utf8()
{

	// "dumlet_text_create_utf8"
	/*
	const dumlet_object_id dumlet_text_create_utf8(const char* _font_path,
			const char* _utf8_str,
			int32_t _font_size = 12,
			uint32_t _color = 0xFFFFFFFFU,
			dumlet_align _align = dumlet_align::middleLeft
		);
	*/
	/*ifssiii = (int_func_str_str_int_int_int)(void*)ffi_ptrs[36];
	REG(EAX) = ifssiii(get_string(REG(EDI)), get_string(REG(ESI)),
		REG(EDX), REG(ECX), REG(R08));*/
}

static void cv_dumlet_addChild()
{
	// void dumlet_addChild(const dumlet_object_id _parent_id, const dumlet_object_id _child_id);
	/*vfii = (void_func_int_int)(void*)ffi_ptrs[37];
	vfii(REG(EDI), REG(ESI));*/
}

static void cv_dumlet_removeChild()
{
	// void dumlet_removeChild(const dumlet_object_id _child_id);
	/*vfi = (void_func_int)(void*)ffi_ptrs[38];
	vfi(REG(EDI));*/
}

static void cv_dumlet_removeChildren()
{
	// void dumlet_removeChildren(const dumlet_object_id _parent_id);
	/*vfi = (void_func_int)(void*)ffi_ptrs[39];
	vfi(REG(EDI));*/
}

static void cv_dumlet_getVisible()
{
	// bool dumlet_getVisible(const dumlet_object_id _id);
	/*ifi = (int_func_int)(void*)ffi_ptrs[40];
	REG(EAX) = ifi(REG(EDI));*/
}

static void cv_dumlet_setVisible()
{
	// void dumlet_setVisible(const dumlet_object_id _id, bool _state);
	/*vfii = (void_func_int_int)(void*)ffi_ptrs[41];
	vfii(REG(EDI), REG(ESI));*/
}

static void cv_dumlet_get()
{
	// float dumlet_get(dumlet_object_id _id, const dumlet_item_properties _prop);
	/*ffii = (float_func_int_int)(void*)ffi_ptrs[42];
	SSEREG(XMM0) = ffii(REG(EDI), REG(ESI));*/
}

static void cv_dumlet_set()
{
	// void dumlet_set(dumlet_object_id _id, const dumlet_item_properties _prop, const float _value);
	/*vfiif = (void_func_int_int_float)(void*)ffi_ptrs[43];
	vfiif(REG(EDI), REG(ESI), SSEREG(XMM0));*/
}

static void cv_dumlet_action_create()
{
	//const dumlet_object_id dumlet_action_create(
	//	const dumlet_object_id _target_id,
	//	const dumlet_item_properties _type,
	//	const float _value
	//);
	/*ifiif = (int_func_int_int_float)(void*)ffi_ptrs[44];
	REG(EAX) = ifiif(REG(EDI), REG(ESI), SSEREG(XMM0));*/
}

static void cv_dumlet_addEventListener()
{
	//void dumlet_addEventListener(
	//	const dumlet_object_id _id,
	//	const dumlet_engine_event _event_type,
	//	const dumlet_object_id _action_id
	//);
	/*vfiii = (void_func_int_int_int)(void*)ffi_ptrs[45];
	vfiii(REG(EDI), REG(ESI), REG(EDX));*/
}

static void cv_dumlet_removeEventListener()
{
	//void dumlet_removeEventListener(
	//	const dumlet_object_id _target_id,
	//	const dumlet_engine_event _event_type,
	//	const dumlet_object_id _action_id
	//);
	/*vfiii = (void_func_int_int_int)(void*)ffi_ptrs[46];
	vfiii(REG(EDI), REG(ESI), REG(EDX));*/
}

static void cv_dumlet_removeEventListeners()
{
	//void dumlet_removeEventListeners(
	//	const dumlet_object_id _target_id,
	//	const dumlet_engine_event _event_type
	//);
	/*vfii = (void_func_int_int)(void*)ffi_ptrs[47];
	vfii(REG(EDI), REG(ESI));*/
}

static void cv_dumlet_engine_get_deltatime()
{
	//const float dumlet_engine_get_deltatime();
	/*ffv = (float_func_void)(void*)ffi_ptrs[48];
	SSEREG(XMM0) = ffv();*/
}

//GUI 계열의 경우 아래 함수 호출 후 객체를 자식으로 등록합니다
//GUI 시작점에는 이미지 추가 불가
static void cv_dumlet_Gui_Object()
{
	//const dumlet_uid dumlet_Gui_Object();
	/*ifv = (int_func_void)(void*)ffi_ptrs[49];
	REG(EAX) = ifv();*/
}

//객체 생성 API로 고유한 id 반환하며 해당 id로 AddChild 처리를 합니다.
static void cv_dumlet_Object_Object()
{
	//const dumlet_uid dumlet_Object_Object();
	/*ifv = (int_func_void)(void*)ffi_ptrs[50];
	REG(EAX) = ifv();*/
}

//Scene에 객체를 등록할 때 사용합니다.
static void cv_dumlet_ToolScene_AddChild()
{
	//void dumlet_ToolScene_AddChild(const char* scene_name, dumlet_uid child_id);
	/*vfsi = (void_func_str_int)(void*)ffi_ptrs[51];
	vfsi(get_string(REG(EDI)), REG(ESI));*/
}

//Scene을 시작할 때 이름으로 시작합니다..
static void cv_dumlet_ToolScene_Start()
{
	//void dumlet_ToolScene_Start(const char* scene_name);
	/*vfs = (void_func_str)(void*)ffi_ptrs[52];
	vfs(get_string(REG(EDI)));*/
}

//Object간 부모 자식 관계를 설정합니다.
static void cv_dumlet_Object_AddChild()
{
	//void dumlet_Object_AddChild(dumlet_uid parent_id, dumlet_uid child_id);
	/*vfii = (void_func_int_int)(void*)ffi_ptrs[53];
	vfii(REG(EDI), REG(ESI));*/
}

//Tool Component - Image 컴포넌트 컴포넌트 적용할 대상 객체 아이디와 이미지 경로를 지정하여 객체를 이미지 객체로 설정합니다.
static void cv_dumlet_Image()
{
	//const dumlet_uid dumlet_Image(dumlet_uid target_id, const char* image_resource_path);
	/*ifis = (int_func_int_str)(void*)ffi_ptrs[54];
	REG(EAX) = ifis(REG(EDI), get_string(REG(ESI)));*/
}


DVMFFI_API void bind_external_vm(reg_u* regs, void* mem_space, const char* text)
{
    borrowed_text = text;
	g_registers = regs;
	g_mem_space = mem_space;
}

DVMFFI_API void init_external_ffi(reg_u* regs, void* mem_space)
{
    bind_external_vm(regs, mem_space, NULL);

	/*
	* Internal ffi 함수 목록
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
	*/

	dvm_ext_func_map[32] = "dumlet_scene_create";
	ffi_converter_ptrs[32] = cv_dumlet_scene_create;

	dvm_ext_func_map[33] = "dumlet_sprite_create";
	ffi_converter_ptrs[33] = cv_dumlet_sprite_create;

	dvm_ext_func_map[34] = "dumlet_image_create";
	ffi_converter_ptrs[34] = cv_dumlet_image_create;

	dvm_ext_func_map[35] = "dumlet_text_create_ansi";
	ffi_converter_ptrs[35] = cv_dumlet_text_create_ansi;

	dvm_ext_func_map[36] = "dumlet_text_create_utf8";
	ffi_converter_ptrs[36] = cv_dumlet_text_create_utf8;

	dvm_ext_func_map[37] = "dumlet_addChild";
	ffi_converter_ptrs[37] = cv_dumlet_addChild;

	dvm_ext_func_map[38] = "dumlet_removeChild";
	ffi_converter_ptrs[38] = cv_dumlet_removeChild;

	dvm_ext_func_map[39] = "dumlet_removeChildren";
	ffi_converter_ptrs[39] = cv_dumlet_removeChildren;

	dvm_ext_func_map[40] = "dumlet_getVisible";
	ffi_converter_ptrs[40] = cv_dumlet_getVisible;

	dvm_ext_func_map[41] = "dumlet_setVisible";
	ffi_converter_ptrs[41] = cv_dumlet_setVisible;

	dvm_ext_func_map[42] = "dumlet_get";
	ffi_converter_ptrs[42] = cv_dumlet_get;

	dvm_ext_func_map[43] = "dumlet_set";
	ffi_converter_ptrs[43] = cv_dumlet_set;

	dvm_ext_func_map[44] = "dumlet_action_create";
	ffi_converter_ptrs[44] = cv_dumlet_action_create;

	dvm_ext_func_map[45] = "dumlet_addEventListener";
	ffi_converter_ptrs[45] = cv_dumlet_addEventListener;

	dvm_ext_func_map[46] = "dumlet_removeEventListener";
	ffi_converter_ptrs[46] = cv_dumlet_removeEventListener;

	dvm_ext_func_map[47] = "dumlet_removeEventListeners";
	ffi_converter_ptrs[47] = cv_dumlet_removeEventListeners;

	dvm_ext_func_map[48] = "dumlet_engine_get_deltatime";
	ffi_converter_ptrs[48] = cv_dumlet_engine_get_deltatime;

	dvm_ext_func_map[49] = "dumlet_Gui_Object";
	ffi_converter_ptrs[49] = cv_dumlet_Gui_Object;

	dvm_ext_func_map[50] = "dumlet_Object_Object";
	ffi_converter_ptrs[50] = cv_dumlet_Object_Object;

	dvm_ext_func_map[51] = "dumlet_ToolScene_AddChild";
	ffi_converter_ptrs[51] = cv_dumlet_ToolScene_AddChild;

	dvm_ext_func_map[52] = "dumlet_ToolScene_Start";
	ffi_converter_ptrs[52] = cv_dumlet_ToolScene_Start;

	dvm_ext_func_map[53] = "dumlet_Object_AddChild";
	ffi_converter_ptrs[53] = cv_dumlet_Object_AddChild;

	dvm_ext_func_map[54] = "dumlet_Image";
	ffi_converter_ptrs[54] = cv_dumlet_Image;
}


//void call_external_func(int idx)
//{
//	/*
//	정수 인자 레지스터 : EDI, ESI, EDX, ECX, R8, R9,
//	정수 반환 레지스터 : EAX
//	실수 인자 레지스터 : XMM0 ~ XMM14
//	실수 반환 레지스터 : XMM0
//	*/
//
//	int_func_void					ifv;
//	int_func_int					ifi;
//	int_func_str					ifs;
//	int_func_str_str_int_int_int	ifssiii;
//	void_func_int_int				vfii;
//	void_func_int					vfi;
//	float_func_int_int				ffii;
//	void_func_int_int_float			vfiif;
//
//	char* str;
//	switch (idx)
//	{
//	case 0: // printf
//		// str = (char*)vm->mem->mem_space + REG(EDI);
//		gprintf(vm, get_string(vm, REG(EDI)));
//		break;
//
//	case 1: // vmalloc
//		REG(EAX) = vmalloc(vm, REG(EDI), REG(ESI));
//		break;
//
//	case 2: // vmfree
//		vmfree(vm, REG(EDI));
//		break;
//
//	case 3: // const dumlet_object_id dumlet_scene_create(); 
//		ifv = (int_func_void)(void*)ffi_ptrs[3];
//		REG(EAX) = ifv();
//		break;
//
//	case 4: // const dumlet_object_id dumlet_sprite_create();
//		ifv = (int_func_void)(void*)ffi_ptrs[4];
//		REG(EAX) = ifv();
//		break;
//
//	case 5: // const dumlet_object_id dumlet_image_create(const char* _path);
//		ifs = (int_func_str)(void*)ffi_ptrs[5];
//		REG(EAX) = ifs(get_string(vm, REG(EDI)));
//		break;
//
//	case 6: // "dumlet_text_create_ansi"
//		/*
//		const dumlet_object_id dumlet_text_create_ansi(const char* _font_path,
//				const char* _utf8_str,
//				int32_t _font_size = 12,
//				uint32_t _color = 0xFFFFFFFFU,
//				dumlet_align _align = dumlet_align::middleLeft
//			);
//		*/
//		ifssiii = (int_func_str_str_int_int_int)(void*)ffi_ptrs[6];
//		REG(EAX) = ifssiii(get_string(vm, REG(EDI)), get_string(vm, REG(ESI)),
//			REG(EDX), REG(ECX), REG(R08));
//		break;
//
//	case 7: // "dumlet_text_create_utf8"
//		/*
//		const dumlet_object_id dumlet_text_create_utf8(const char* _font_path,
//				const char* _utf8_str,
//				int32_t _font_size = 12,
//				uint32_t _color = 0xFFFFFFFFU,
//				dumlet_align _align = dumlet_align::middleLeft
//			);
//		*/
//		ifssiii = (int_func_str_str_int_int_int)(void*)ffi_ptrs[7];
//		REG(EAX) = ifssiii(get_string(vm, REG(EDI)), get_string(vm, REG(ESI)),
//			REG(EDX), REG(ECX), REG(R08));
//		break;
//
//	case 8: // void dumlet_addChild(const dumlet_object_id _parent_id, const dumlet_object_id _child_id);
//		vfii = (void_func_int_int)(void*)ffi_ptrs[8];
//		vfii(REG(EDI), REG(ESI));
//		break;
//
//	case 9: // void dumlet_removeChild(const dumlet_object_id _child_id);
//		vfi = (void_func_int)(void*)ffi_ptrs[9];
//		vfi(REG(EDI));
//		break;
//
//	case 10: // void dumlet_removeChildren(const dumlet_object_id _parent_id);
//		vfi = (void_func_int)(void*)ffi_ptrs[10];
//		vfi(REG(EDI));
//		break;
//
//	case 11: // bool dumlet_getVisible(const dumlet_object_id _id);
//		ifi = (int_func_int)(void*)ffi_ptrs[11];
//		REG(EAX) = ifi(REG(EDI));
//		break;
//
//	case 12: // void dumlet_setVisible(const dumlet_object_id _id, bool _state);
//		vfii = (void_func_int_int)(void*)ffi_ptrs[12];
//		vfii(REG(EDI), REG(ESI));
//		break;
//
//	case 13: // float dumlet_get(dumlet_object_id _id, const dumlet_item_properties _prop);
//		ffii = (float_func_int_int)(void*)ffi_ptrs[13];
//		SSEREG(XMM0) = ffii(REG(EDI), REG(ESI));
//		break;
//
//	case 14: // void dumlet_set(dumlet_object_id _id, const dumlet_item_properties _prop, const float _value);
//		vfiif = (void_func_int_int_float)(void*)ffi_ptrs[14];
//		vfiif(REG(EDI), REG(ESI), SSEREG(XMM0));
//		break;
//
//	default:
//		printf("unindentified function.\n");
//		break;
//	}
//}
