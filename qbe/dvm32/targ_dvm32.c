#include "all_dvm32.h"

Dvm32Op dvm32_op[NOp] = {
#define O(op, t, x) [O##op] =
#define X(nm, zf, lf) { nm, zf, lf, },
	#include "../ops.h"
};

static int
dvm32_memargs(int op)
{
	return dvm32_op[op].nmem;
}

#define DVM32_COMMON \
	.gpr0 = EAX, \
	.ngpr = NGPR, \
	.fpr0 = XMM0, \
	.nfpr = NFPR, \
	.rglob = BIT(EBP) | BIT(ESP), \
	.nrglob = 2, \
	.rsave = dvm32_rsave, \
	.nrsave = {NGPS, NFPS}, \
	.retregs = dvm32_retregs, \
	.argregs = dvm32_argregs, \
	.memargs = dvm32_memargs, \
	.abi0 = elimsb, \
	.abi1 = dvm32_abi, \
	.isel = dvm32_isel, \
	.emitfn = dvm32_emitfn, \

Target T_dvm32 = {
	.name = "dvm32",
	.emitfin = elf_emitfin,
	.asloc = ".L",
	DVM32_COMMON
};

