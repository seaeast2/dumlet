#include "../all.h"

typedef struct Dvm32Op Dvm32Op;

enum Dvm32Reg {
	EAX = RXX + 1, // 1 /* caller-save */ 
	ECX,
	EDX,
	ESI,
	EDI,
	R8,
	R9,
	R10,
	R11,

	EBX, /* callee-save */ 
	R12,
	R13,
	R14,
	R15,

	EBP, /* globally live */
	ESP,

	XMM0, /* sse */
	XMM1,
	XMM2,
	XMM3,
	XMM4,
	XMM5,
	XMM6,
	XMM7,
	XMM8,
	XMM9,
	XMM10,
	XMM11,
	XMM12,
	XMM13,
	XMM14,
	XMM15,

	NFPR = XMM14 - XMM0 + 1, /* reserve XMM15 */
	NGPR = ESP - EAX + 1,
	NGPS = R11 - EAX + 1,
	NFPS = NFPR,
	NCLR = R15 - EBX + 1,
};
MAKESURE(reg_not_tmp, XMM15 < (int)Tmp0);

struct Dvm32Op {
	char nmem;
	char zflag;
	char lflag;
};

/* targ_dvm32.c */
extern Dvm32Op dvm32_op[];

/* abi_dvm32.c (abi) */
extern int dvm32_rsave[];
extern int dvm32_rclob[];
bits dvm32_retregs(Ref, int[2]);
bits dvm32_argregs(Ref, int[2]);
void dvm32_abi(Fn *);

/* isel_dvm32.c */
void dvm32_isel(Fn *);

/* emit_dvm32.c */
void dvm32_emitfn(Fn *, FILE *);
