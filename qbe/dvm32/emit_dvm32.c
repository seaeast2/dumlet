#include "all_dvm32.h"

#define CMP(X) \
	X(Ciule,      "be") \
	X(Ciult,      "b")  \
	X(Cisle,      "le") \
	X(Cislt,      "l")  \
	X(Cisgt,      "g")  \
	X(Cisge,      "ge") \
	X(Ciugt,      "a")  \
	X(Ciuge,      "ae") \
	X(Cieq,       "z")  \
	X(Cine,       "nz") \
	X(NCmpI+Cfle, "be") \
	X(NCmpI+Cflt, "b")  \
	X(NCmpI+Cfgt, "a")  \
	X(NCmpI+Cfge, "ae") \
	X(NCmpI+Cfeq, "z")  \
	X(NCmpI+Cfne, "nz") \
	X(NCmpI+Cfo,  "np") \
	X(NCmpI+Cfuo, "p")

enum {
	/* SLong = 0,  // register 크기 64bit, dvm에서는 64bit 레지스터는 없음 */
	SWord = 0, /* register 크기 32bit */
	SShort = 1,/* register 크기 16bit */
	SByte = 2, /* register 크기 8bit */

	Ki = -1, /* matches Kw and Kl */
	Ka = -2, /* matches all classes */
};

/* Instruction format strings:
 *
 * if the format string starts with -, the instruction
 * is assumed to be 3-address and is put in 2-address
 * mode using an extra mov if necessary
 *
 * if the format string starts with +, the same as the
 * above applies, but commutativity is also assumed
 *
 * %k  is used to set the class of the instruction,
 *     it'll expand to "l", "q", "ss", "sd", depending
 *     on the instruction class
 * %0  designates the first argument
 * %1  designates the second argument
 * %=  designates the result
 *
 * if %k is not used, a prefix to 0, 1, or = must be
 * added, it can be:
 *   M - memory reference
 *   L - long  (64 bits) 삭제됨
 *   W - word  (32 bits)
 *   H - short (16 bits)
 *   B - byte  (8 bits)
 *   S - single precision float
 *   D - double precision float 삭제됨
 */
static struct {
	short op;
	short cls;
	char *asm;
} omap[] = {
	{ Oadd,    Ka, "+add%k %1, %=" },
	{ Osub,    Ka, "-sub%k %1, %=" },
	{ Oand,    Ki, "+and %1, %=" },
	{ Oor,     Ki, "+or %1, %=" },
	{ Oxor,    Ki, "+xor %1, %=" },
	{ Osar,    Ki, "-sar %B1, %=" },
	{ Oshr,    Ki, "-shr %W1, %=" },
	{ Oshl,    Ki, "-shl %W1, %=" },
	{ Omul,    Ki, "+muli %1, %=" },
	{ Omul,    Ks, "+mulf %1, %=" },
	{ Omul,    Kd, "+mulf %1, %=" },
	{ Odiv,    Ka, "-div%k %1, %=" },
	{ Ostorel, Ka, "movi %W0, %M1" },
	{ Ostorew, Ka, "movi %W0, %M1" },
	{ Ostoreh, Ka, "movi %H0, %M1" },
	{ Ostoreb, Ka, "movi %B0, %M1" },
	{ Ostores, Ka, "movf %S0, %M1" },
	{ Ostored, Ka, "movf %S0, %M1" },
	{ Oload,   Ka, "mov%k %M0, %=" },
	{ Oloadsw, Kl, "movi %M0, %W=" },
	{ Oloadsw, Kw, "movi %M0, %W=" },
	{ Oloaduw, Ki, "movi %M0, %W=" },
	{ Oloadsh, Ki, "movi %M0, %=" },
	{ Oloaduh, Ki, "movi %M0, %=" },
	{ Oloadsb, Ki, "movi %M0, %=" },
	{ Oloadub, Ki, "movi %M0, %=" },
	{ Oextsw,  Kl, "movi %W0, %L=" },
	{ Oextuw,  Kl, "movi %W0, %W=" },
	{ Oextsh,  Ki, "movi %H0, %=" },
	{ Oextuh,  Ki, "movi %H0, %=" },
	{ Oextsb,  Ki, "movi %B0, %=" },
	{ Oextub,  Ki, "movi %B0, %=" },
	/* casting operators */
	{ Oexts,   Kd, "f2d %0, %=" }, /* float => double */
	{ Otruncd, Ks, "d2f %0, %=" }, /* double => float */
	{ Ostosi,  Ki, "f2i %0, %=" }, /* float => int */
	{ Odtosi,  Ki, "d2i %0, %=" }, /* double => int */
	{ Oswtof,  Ka, "i2f %W0, %=" }, /* int => float */
	{ Osltof,  Ka, "i2f %W0, %=" }, /* long => float */
	{ Ocast,   Ki, "f2i %S0, %W=" }, /* float => int */
	{ Ocast,   Ka, "i2f %W0, %S=" }, /* int => float */

	{ Oaddr,   Ki, "lea %M0, %=" },
	{ Oswap,   Ki, "xchg%k %0, %1" },
	{ Osign,   Kl, "cqto" },
	{ Osign,   Kw, "cltd" },
	{ Oxdiv,   Ki, "div%k %0" },
	{ Oxidiv,  Ki, "idiv%k %0" },
	{ Oxcmp,   Ks, "cmpf %S0, %S1" },
	{ Oxcmp,   Kd, "cmpf %D0, %D1" },
	{ Oxcmp,   Ki, "cmpi %0, %1" },
	{ Oxtest,  Ki, "test%k %0, %1" },
	/*
	https://c9x.me/x86/html/file_module_x86_id_288.html
	flag register 설정
	Oflagiule : setbe , Set byte if below or equal (CF=1 or ZF=1).
	Oflagiult : setb  , Set byte if below (CF=1)
	Oflagisle : setle , Set byte if less or equal (ZF=1 or SF<>OF).
	Oflagislt : setl  , Set byte if less (SF<>OF).
	Oflagisgt : setg  , Set byte if greater (ZF=0 and SF=OF).
	Oflagisge : setge , Set byte if greater or equal (SF=OF).
	Oflagiugt : seta  , Set byte if above (CF=0 and ZF=0).
	Oflagiuge : setae , Set byte if above or equal (CF=0).
	Oflagieq  : setz  , Set byte if zero (ZF=1).
	Oflagine  : setnz , Set byte if not zero (ZF=0).

	Oflagfle  :	setbe , Set byte if below or equal (CF=1 or ZF=1).
	Oflagflt  :	setb  , Set byte if below (CF=1)
	Oflagfgt  :	seta  , Set byte if above (CF=0 and ZF=0).
	Oflagfge  :	setae , Set byte if above or equal (CF=0).
	Oflagfeq  :	setz  , Set byte if zero (ZF=1).
	Oflagfne  :	setnz , Set byte if not zero (ZF=0).
	Oflagfo   :	setnp , Set byte if not parity (PF=0).
	Oflagfuo  :	setp  , Set byte if parity (PF=1).

	movzb%k %B=, %=
	*/
//#define X(c, s) \
//	{ Oflag+c, Ki, "set" s " %B=\n\tmovzb%k %B=, %=" },
//	CMP(X)
//#undef X
#define X(c, s) \
	{ Oflag+c, Ki, "set" s " %W=" },
	CMP(X)
#undef X
	{ NOp, 0, 0 }
};

static char *rname[][3] = {
	[EAX] = {"eax", "ax", "al"},
	[EBX] = {"ebx", "bx", "bl"},
	[ECX] = {"ecx", "cx", "cl"},
	[EDX] = {"edx", "dx", "dl"},
	[ESI] = {"esi", "si", "sil"},
	[EDI] = {"edi", "di", "dil"},
	[EBP] = {"ebp", "bp", "bpl"},
	[ESP] = {"esp", "sp", "spl"},
	[R8 ] = {"r8" , "r8w", "r8b"},
	[R9 ] = {"r9" , "r9w", "r9b"},
	[R10] = {"r10", "r10w", "r10b"},
	[R11] = {"r11", "r11w", "r11b"},
	[R12] = {"r12", "r12w", "r12b"},
	[R13] = {"r13", "r13w", "r13b"},
	[R14] = {"r14", "r14w", "r14b"},
	[R15] = {"r15", "r15w", "r15b"},
};


static int
slot(Ref r, Fn *fn)
{ /* stack push 크기 얻기 */
	int s;

	s = rsval(r); /* Ref.val 얻기 */
	assert(s <= fn->slot);
	/* specific to NAlign == 3 */
	if (s < 0)
		return -4 * s;
	else if (fn->vararg)
		return -176 + -4 * (fn->slot - s);
	else
		return -4 * (fn->slot - s);
}

static void
emitcon(Con *con, FILE *f)
{ /* 상수 방출 */
	char *p, *l;
	char buf[128];

	switch (con->type) {
	case CAddr: /* 주소를 가진 상수, 주로 float 값들. rodata 에서 읽어오기 때문. */
		l = str(con->sym.id);
		p = l[0] == '"' ? "" : T.assym;
		if (con->sym.type == SThr) {
			if (T.apple)
				fprintf(f, "%s%s@TLVP", p, l);
			else
				fprintf(f, "%%fs:%s%s@tpoff", p, l);
		}
		else {
			if (l[0] == '"') /* " 삭제 */
			{ // #1664 float 형 값의 IR 변환
				/*
				// 기존
				movss ".Lfp0"(%rip), %xmm0 
				// ==> 변경
				movf .Lfp0, %xmm0
				*/
				strcpy(buf, l + 1);
				int len = strlen(buf);
				buf[len-1] = '\0';
				fprintf(f, "%s", buf);
			}
			else
				fprintf(f, "%s%s", p, l);
		}
		if (con->bits.i)
			fprintf(f, "%+"PRId64, con->bits.i);
		break;
	case CBits:/* 즉시값 상수 */
		fprintf(f, "%"PRId64, con->bits.i);
		break;
	default:
		die("unreachable");
	}
}

static char *
regtoa(int reg, int sz)
{/* register number 를 register name 으로 치환 */
	static char buf[6];

	assert(reg <= XMM15);
	if (reg >= XMM0) {
		sprintf(buf, "xmm%d", reg-XMM0);
		return buf;
	} else
		return rname[reg][sz];
}

static Ref
getarg(char c, Ins *i)
{ /* get instruction's operand */
	switch (c) {
	case '0':
		return i->arg[0];
	case '1':
		return i->arg[1];
	case '=':
		return i->to;
	default:
		die("invalid arg letter %c", c);
	}
}

static void emitins(Ins, Fn *, FILE *);

static void
emitcopy(Ref r1, Ref r2, int k, Fn *fn, FILE *f)
{ /* copy r2 => r1 */
	Ins icp;

	icp.op = Ocopy;
	icp.arg[0] = r2;
	icp.to = r1;
	icp.cls = k;
	emitins(icp, fn, f);
}

static void
emitf(char *s, Ins *i, Fn *fn, FILE *f)
{ /* 함수 방출 */
	static char clstoa[][3] = {"i", "i", "f", "f"}; // int, float 만 존재
	char c;
	int sz;
	Ref ref;
	Mem *m;
	Con off;

	switch (*s) { /* 추가 mov 명령어를 넣어서 3주소 명령어를 2주소로 처리 */
	case '+':
		if (req(i->arg[1], i->to)) {
			ref = i->arg[0];
			i->arg[0] = i->arg[1];
			i->arg[1] = ref;
		}
		/* fall through */
	case '-':
		assert((!req(i->arg[1], i->to) || req(i->arg[0], i->to)) &&
			"cannot convert to 2-address");
		emitcopy(i->to, i->arg[0], i->cls, fn, f);
		s++;
		break;
	}

	fputc('\t', f);
Next:
	while ((c = *s++) != '%') /* 명령어 방출 */
		if (!c) {
			fputc('\n', f);
			return;
		} else
			fputc(c, f);
	switch ((c = *s++)) { /* Operand 방출 */
	case '%':
		fputc('%', f);
		break;
	case 'k': /* class */
		fputs(clstoa[i->cls], f);/* clstoa => Kw:l, Kl:q, Ks:ss, Kd:sd, i, f 로 변경 요망 */
		break;
	case '0': /* Ins.arg[0] */
	case '1': /* Ins.arg[1] */
	case '=': /* Ins.to */
		/* sz = KWIDE(i->cls) ? SLong : SWord; */
		sz = SWord;
		s--; /* "%" 로 되돌림 */
		goto Ref_;
	case 'D': /* double */
	case 'S': /* float */
		/* sz = SLong; // does not matter for floats */
		sz = SWord;
	Ref_:/* reg, stack push, mem ref 출력 */
		c = *s++;
		ref = getarg(c, i);/* get instruction operands Ref */
		switch (rtype(ref)) {
		case RTmp: /* tmp register 출력 */
			assert(isreg(ref)); /* ref 가 register 종류를 들고 있는지 검사 */
			fprintf(f, "%%%s", regtoa(ref.val, sz)); /* register number to name */
			break;
		case RSlot: /* stack 참조 출력 */
			fprintf(f, "%d(%%ebp)", slot(ref, fn));
			break;
		case RMem:/* memory 참조 출력 */
		Mem_:
			m = &fn->mem[ref.val];
			if (rtype(m->base) == RSlot) {/* Mem.base 가 RSlot 즉 stack 이면, Mem.base.val 에 저장되어 있던 offset 값을 읽어서, Mem.offset 에 적용. 그리고 Mem.base 는 rbp register 로 변경 */
				off.type = CBits;
				off.bits.i = slot(m->base, fn);
				addcon(&m->offset, &off);
				m->base = TMP(EBP);
			}
			/* -8(%ebp, %edx, 4) 형식으로 메모리 참조 생성
			 해석 : *(ebp + (edx * 4) - 8)
			 
			 - x64 상대주소 문법				
				ex) gvar(%rip)
				는 현재 위치(%rip)에서 gvar 까지의 offset 을 계산한다.
			 */
			if (m->offset.type != CUndef)
				emitcon(&m->offset, f);
			if (!req(m->base, R)) { /* x64 상대주소 문법 출력 못하게 필터링 */
				fputc('(', f);
				if (!req(m->base, R)) // base 가 있으면 base register 출력
					fprintf(f, "%%%s", regtoa(m->base.val, SWord));
				/*else if (m->offset.type == CAddr) // offset 상수가 global 일 경우
					fprintf(f, "%%eip"); // 상대주소 문법 출력 */
				if (!req(m->index, R))
					fprintf(f, ", %%%s, %d", regtoa(m->index.val, SWord), m->scale);
				fputc(')', f);
			}
			break;
		case RCon: /* 상수 출력 */
			fputc('$', f);
			emitcon(&fn->con[ref.val], f);
			break;
		default:
			die("unreachable");
		}
		break;
	case 'L':
		/*sz = SLong;*/
		sz = SWord; /* register 크기. 64bit, rax, rbx ..., 하지만 dvm 에서는 32bit 크기로 변경 */
		goto Ref_;
	case 'W':
		sz = SWord; /* register 크기. 32bit, eax, ebx ... */
		goto Ref_;
	case 'H':
		sz = SShort;/* register 크기. 16bit, ax, bx */
		goto Ref_;
	case 'B':
		sz = SByte; /* register 크기. 8bit, al, bl */
		goto Ref_;
	case 'M':
		c = *s++;
		ref = getarg(c, i);
		switch (rtype(ref)) {
		case RMem: /* 메모리 참조 */
			goto Mem_;
		case RSlot: /* stack 참조 */
			fprintf(f, "%d(%%ebp)", slot(ref, fn));
			break;
		case RCon: /* 상수 참조 */
			off = fn->con[ref.val];
			emitcon(&off, f);
			/* glob(%rip) 표현 없애기 :  dvm 에서는 offset 으로만 주소를 표현하므로 아래 표현 불필요*/
			/*
			if (off.type == CAddr) // 주소를 가진 상수값
			if (off.sym.type != SThr || T.apple)
				fprintf(f, "(%%eip)");  // 48(%rip)	*/
			break;
		case RTmp: /* 레지스터 출력 */
			assert(isreg(ref));
			fprintf(f, "(%%%s)", regtoa(ref.val, SWord));
			break;
		default:
			die("unreachable");
		}
		break;
	default:
		die("invalid format specifier %%%c", c);
	}
	goto Next;
}

static void *negmask[4] = {
	[Ks] = (uint32_t[4]){ 0x80000000 },
	[Kd] = (uint64_t[2]){ 0x8000000000000000 },
};

static void
emitins(Ins i, Fn *fn, FILE *f)
{ /* 3 주소 모드를 위한 명령어 추가후 emit */
	Ref r;
	int64_t val;
	int o, t0;
	Ins ineg;
	Con *con; /* v1.2 에 추가 */
	char *sym; /* v1.2 에 추가 */

	switch (i.op) {
	default:
	Table:
		/* most instructions are just pulled out of
		 * the table omap[], some special cases are
		 * detailed below */
		for (o=0;; o++) {
			/* this linear search should really be a binary
			 * search */
			if (omap[o].op == NOp)
				die("no match for %s(%c)",
					optab[i.op].name, "wlsd"[i.cls]);
			if (omap[o].op == i.op) /* op, class 가 매칭 되는 경우에만 탈출 */
			if (omap[o].cls == i.cls
			|| (omap[o].cls == Ki && KBASE(i.cls) == 0)
			|| (omap[o].cls == Ka))
				break;
		}
		emitf(omap[o].asm, &i, fn, f);/* instruction 출력 */
		break;
	case Onop:
		/* just do nothing for nops, they are inserted
		 * by some passes */
		break;
	case Omul:
		/* QBE IR 은 기본적으로 3주소 형식을 사용하고 있는데,
		x64 는 'mul %eax, $3' 처럼 연산 결과가 첫번째 Operand에
		자동으로 저장되는 2주소 형식연산으로 되어 있다.
		따라서, 3주소 형식을 2주소 형식으로 바꾸는 작업을 추가한다. */
		/* here, we try to use the 3-addresss form
		 * of multiplication when possible */
		if (rtype(i.arg[1]) == RCon) {
			r = i.arg[0];
			i.arg[0] = i.arg[1];
			i.arg[1] = r;
		}
		/*if (KBASE(i.cls) == 0 // only available for ints
		&& rtype(i.arg[0]) == RCon
		&& rtype(i.arg[1]) == RTmp) {
			emitf("imul%k %0, %1, %=", &i, fn, f);
			break;
		}*/
		goto Table;
	case Osub:
		/* we have to use the negation trick to handle
		 * some 3-address subtractions */
		if (req(i.to, i.arg[1]) && !req(i.arg[0], i.to)) {
			ineg = (Ins){Oneg, i.cls, i.to, {i.to}};
			emitins(ineg, fn, f);
			emitf("add%k %0, %=", &i, fn, f);
			break;
		}
		goto Table;
	case Oneg:
		if (!req(i.to, i.arg[0]))
			emitf("mov%k %0, %=", &i, fn, f);
		if (KBASE(i.cls) == 0)
			emitf("neg %=", &i, fn, f);
		else
			fprintf(f,
				"\txorp%c %sfp%d(%%rip), %%%s\n",
				"xxsd"[i.cls],
				T.asloc,
				stashbits(negmask[i.cls], 16),
				regtoa(i.to.val, SWord)
			);
		break;
	case Orem:
		/* modi reads both operands. rem retrieves the implicit remainder. */
		emitf("modi %1, %0", &i, fn, f);
		emitf("rem %=", &i, fn, f);
		break;
	case Odiv:
		/* use xmm15 to adjust the instruction when the
		 * conversion to 2-address in emitf() would fail */
		if (req(i.to, i.arg[1])) {
			i.arg[1] = TMP(XMM0+15);
			emitf("mov%k %=, %1", &i, fn, f);
			emitf("mov%k %0, %=", &i, fn, f);
			i.arg[0] = i.to;
		}
		goto Table;
	case Ocopy:
		/* copies are used for many things; see my note
		 * to understand how to load big constants:
		 * https://c9x.me/notes/2015-09-19.html */
		 /* x64 에서 imm 이 32bit 로 처리 되기 때문에 64bit 에서 음수를 처리하기 위해서는 추가 작업을 해 주어야 한다. */
		assert(rtype(i.to) != RMem);
		if (req(i.to, R) || req(i.arg[0], R))
			break;
		if (req(i.to, i.arg[0]))
			break;
		t0 = rtype(i.arg[0]);
		if (i.cls == Kl /* class : long */
		&& t0 == RCon 	/* arg[0] : 상수 */
		&& fn->con[i.arg[0].val].type == CBits) { /* 숫자 상수 */ /* 'ex) %x =l copy 100', 숫자 상수 복사일 경우 */
			val = fn->con[i.arg[0].val].bits.i;
			if (isreg(i.to)) /* 32bit 값을 reg 에 복사 */
			if (val >= 0 && val <= UINT32_MAX) {
				emitf("movi %W0, %W=", &i, fn, f);
				break;
			}
			if (rtype(i.to) == RSlot) /* 32bit 값을 stack 에 복사 */
			if (val < INT32_MIN || val > INT32_MAX) {
				emitf("movi %0, %=", &i, fn, f); /* 상수의 하위 32bit 를 복사 */
				emitf("movi %0>>32, 4+%=", &i, fn, f); /* 상수의 상위 32bit를 4byte 아래쪽 스택에 복사 */
				break;
			}
		}
		if (isreg(i.to) /* tmp register */
		&& t0 == RCon 	/* 상수 */
		&& fn->con[i.arg[0].val].type == CAddr) { /* 주소일 경우 : 'ex) %ecx =w copy sum', 상수 주소 복사일 경우 */
			emitf("lea %M0, %=", &i, fn, f);
			break;
		}
		if (rtype(i.to) == RSlot /* stack */
		&& (t0 == RSlot || t0 == RMem)) {// memory/stack => stack 복사인 경우 : 'ex) %aa =l copy 100', 로컬 stack 메모리에 복사일 경우
			i.cls = KWIDE(i.cls) ? Kd : Ks;
			i.arg[1] = TMP(XMM0+15);
			emitf("mov%k %0, %1", &i, fn, f);
			emitf("mov%k %1, %=", &i, fn, f);
			break;
		}
		/* conveniently, the assembler knows if it
		 * should use movabsq when reading movq */
		emitf("mov%k %0, %=", &i, fn, f);
		break;
	case Oaddr: /* v1.2 에 추가 */
		if (!T.apple
		&& rtype(i.arg[0]) == RCon
		&& fn->con[i.arg[0].val].sym.type == SThr) {
			/* derive the symbol address from the TCB
			 * address at offset 0 of %fs */
			assert(isreg(i.to));
			con = &fn->con[i.arg[0].val];
			sym = str(con->sym.id);
			emitf("movq %%fs:0, %L=", &i, fn, f);
			fprintf(f, "\tleaq %s%s@tpoff",
				sym[0] == '"' ? "" : T.assym, sym);
			if (con->bits.i)
				fprintf(f, "%+"PRId64, con->bits.i);
			fprintf(f, "(%%%s), %%%s\n",
				regtoa(i.to.val, SWord),
				regtoa(i.to.val, SWord));
			break;
		}
		goto Table;
	case Ocall:
		/* calls simply have a weird syntax in AT&T
		 * assembly... */
		switch (rtype(i.arg[0])) {
		case RCon:
			fprintf(f, "\tcall ");
			emitcon(&fn->con[i.arg[0].val], f);
			fprintf(f, "\n");
			break;
		case RTmp:
			/* emitf("callq *%L0", &i, fn, f); */
			emitf("call (%W0)", &i, fn, f); /* call *%eax 형태의 출력을 call (%eax) 형태로 변경 */
			break;
		default:
			die("invalid call argument");
		}
		break;
	case Osalloc:
		/* there is no good reason why this is here
		 * maybe we should split Osalloc in 2 different
		 * instructions depending on the result
		 */
		emitf("subi %W0, %%esp", &i, fn, f);
		if (!req(i.to, R))
			emitcopy(i.to, TMP(ESP), Kl, fn, f);
		break;
	case Oswap:
		if (KBASE(i.cls) == 0)
			goto Table;
		/* for floats, there is no swap instruction
		 * so we use xmm15 as a temporary
		 */
		emitcopy(TMP(XMM0+15), i.arg[0], i.cls, fn, f);
		emitcopy(i.arg[0], i.arg[1], i.cls, fn, f);
		emitcopy(i.arg[1], TMP(XMM0+15), i.cls, fn, f);
		break;
	case Odbgloc: /* v1.2 에 추가 */
		emitdbgloc(i.arg[0].val, i.arg[1].val, f);
		break;
	}
}

static uint64_t
framesz(Fn *fn)
{ /* stack frame 의 크기를 계산 */
	uint64_t i, o, f;

	/* specific to NAlign == 3 */
	for (i=0, o=0; i<NCLR; i++) /* 0 <= i < 5 */
		o ^= 1 & (fn->reg >> dvm32_rclob[i]);
	f = fn->slot; /* local variable stack 할당 크기 */
	f = (f + 3) & -4; /* slot 크기를 4byte 정렬. */
	return 4*f + 8*o + 176*fn->vararg; /* TODO : 176 은 어디에서 왔을까? */
}

void
dvm32_emitfn(Fn *fn, FILE *f)
{ /* amd64 assembly로 함수 emit */
	static char *ctoa[] = {
	#define X(c, s) [c] = s,
		CMP(X)
	#undef X
	};
	static int id0;
	Blk *b, *s;
	Ins *i, itmp;
	int *r, c, o, n, lbl;
	uint64_t fs;

	emitfnlnk(fn->name, &fn->lnk, f); /* 외부 함수 link 정보 emit */
	fputs("\tpush %ebp\n\tmovi %esp, %ebp\n", f); /* 함수 진입시 표준 sp, bp 설정. */
	fs = framesz(fn); /* stack frame 의 크기를 계산 */
	if (fs)
		fprintf(f, "\tsubi $%"PRIu32", %%esp\n", fs); /* push stack */
	if (fn->vararg) { /* 가변 argument 처리 */
		o = -88; /* 64bit에서 -176, TODO : framesz() 에서 176 과 맞추어야 할듯.*/
		for (r=dvm32_rsave; r<&dvm32_rsave[6]; r++, o+=4)/*RDI, RSI, RDX, RCX, R8, R9 을 vararg 로 지정*/
			fprintf(f, "\tmovi %%%s, %d(%%ebp)\n", rname[*r][0], o);
		for (n=0; n<8; ++n, o+=4) /* 무조건 32bit */
			fprintf(f, "\tmovf %%xmm%d, %d(%%ebp)\n", n, o);
	}
	for (r=dvm32_rclob; r<&dvm32_rclob[NCLR]; r++) /* callee save register */
		if (fn->reg & BIT(*r)) {
			/* fn->reg 에 지정된 레지스터의 값을 stack 에 push 하는 명령어를 생성한다.
			 pushq %rbx
			 pushq %r12
			 ...*/
			itmp.arg[0] = TMP(*r); /* emitf() 가 ins.arg[0] 을 참조 하기 때문에 임시값으로 레지스터 지정 */
			emitf("push %W0", &itmp, fn, f);
			fs += 4;
		}
	
	for (lbl=0, b=fn->start; b; b=b->link) { /* function body 출력 */
		if (lbl || b->npred > 1) /* BB label 출력 */
			fprintf(f, "%sbb%d:\n", T.asloc, id0+b->id);
		for (i=b->ins; i!=&b->ins[b->nins]; i++)
			emitins(*i, fn, f); /* print bb's instructions */
		lbl = 1;
		switch (b->jmp.type) {
		case Jhlt:
			fprintf(f, "\tud2\n");
			break;
		case Jret0: /* bb 의 마지막이 return 일 경우 */
			if (fn->dynalloc)
				fprintf(f,
					"\tmovi %%ebp, %%esp\n"
					"\tsubi $%"PRIu32", %%esp\n",
					fs
				);
			for (r=&dvm32_rclob[NCLR]; r>dvm32_rclob;)
				if (fn->reg & BIT(*--r)) {
					itmp.arg[0] = TMP(*r);
					emitf("pop %W0", &itmp, fn, f);
				}
			fprintf(f,
				"\tleave\n"
				"\tret\n"
			);
			break;
		case Jjmp:
		Jmp:
			if (b->s1 != b->link)
				fprintf(f, "\tjmp %sbb%d\n",
					T.asloc, id0+b->s1->id);
			else
				lbl = 0;
			break;
		default:
			c = b->jmp.type - Jjf;
			if (0 <= c && c <= NCmp) {
				if (b->link == b->s2) {
					s = b->s1;
					b->s1 = b->s2;
					b->s2 = s;
				} else
					c = cmpneg(c);
				fprintf(f, "\tj%s %sbb%d\n", ctoa[c],
					T.asloc, id0+b->s2->id);
				goto Jmp;
			}
			die("unhandled jump %d", b->jmp.type);
		}
	}
	id0 += fn->nblk;
	if (!T.apple)
		elf_emitfnfin(fn->name, f);
}
