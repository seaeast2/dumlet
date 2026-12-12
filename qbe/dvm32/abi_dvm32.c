#include "all_dvm32.h"

typedef struct GClass GClass;
typedef struct GRAlloc GRAlloc;

/*
	참고 : 명령어 emit 은 역순으로 되니 헷갈리지 말것.
	Aggregate class 정보.
	크기가 16byte 이내인 struct/class를 값으로 넘길 때, 레지스터 2개에 병합하여 넘기는
	표준이 x86_64 ABI 에 있다. 그것을 위한 데이터 구조.
*/
struct GClass {
	Typ *type;
	/*
	0 : register 참조
	1 : 파라미터가 aggregate class 일 때 메모리 참조
	2 : 파라미터가 기본타입인데, 남는 레지스터가 없을 때 메모리 참조
	*/
	int inmem; /* 메모리 참조 여부 */
	int align;
	uint size;
	int cls[2]; /* class 정보, Kw, Kl, Ks, Kd */
	Ref ref[2];
};

struct GRAlloc {
	Ins i;
	GRAlloc *link;
};

/* Typ 이 struct 같은 aggregate type 일 경우 크기를 계산하여, 해당하는 class 를 AClass.cls 에 저장 */
static void
classify(GClass *a, Typ *t, uint s)
{
	Field *f;
	int *cls;
	uint n, s1; /* s1 : s의 초기값 저장 */

	for (n=0, s1=s; n<t->nunion; n++, s=s1)
		for (f=t->fields[n]; f->type!=FEnd; f++) {
			assert(s <= 16);
			cls = &a->cls[s/8]; /* s 의 크기가 8보다 작으면 0, 8 <= s < 16 이면 1 */
			switch (f->type) {
			case FEnd:
				die("unreachable");
			case FPad: /* padding */
				/* don't change anything */
				s += f->len;
				break;
			case Fs: /* float */
			case Fd: /* double */
				if (*cls == Kx)
					*cls = Kd;
				s += f->len;
				break;
			case Fb: /* byte */
			case Fh: /* half word */
			case Fw: /* word */
			case Fl: /* long */
				*cls = Kl;
				s += f->len;
				break;
			case FTyp: /* aggregate type */
				classify(a, &typ[f->len], s);
				s += typ[f->len].size;
				break;
			}
		}
}

/* 	type 을 8byte 정렬을 하여 정보를 AClass 에 넣어서 반환.
	크기가 16byte 보다 클때는 메모리에 넣어서 전달
	a : out
	t : in */
static void
typclass(GClass *a, Typ *t)
{
	uint sz, al;

	sz = t->size;
	al = 1u << t->align;

	/* the ABI requires sizes to be rounded
	 * up to the nearest multiple of 8, moreover
	 * it makes it easy load and store structures
	 * in registers
	 */
	if (al < 8)
		al = 8;
	sz = (sz + al-1) & -al;

	a->type = t;
	a->size = sz;
	a->align = t->align;

	/* size 가 16byte 보다 크면 메모리로 전달 */
	if (t->isdark || sz > 16 || sz == 0) {
		/* large or unaligned structures are
		 * required to be passed in memory
		 */
		a->inmem = 1;
		return;
	}

	a->cls[0] = Kx;
	a->cls[1] = Kx;
	a->inmem = 0;
	classify(a, t, 0);
}

static int
retr(Ref reg[2], GClass *aret)
{ /* return register 선택 */
	static int retreg[2][2] = {{EAX, EDX}, {XMM0, XMM0+1}};
	int n, k, ca, nr[2];

	nr[0] = nr[1] = 0;
	ca = 0;
	for (n=0; (uint)n*8<aret->size; n++) {
		k = KBASE(aret->cls[n]);
		reg[n] = TMP(retreg[k][nr[k]++]);
		ca += 1 << (2 * k);
	}
	return ca;
}

static void
selret(Blk *b, Fn *fn)
{
	int j, k, ca;
	Ref r, r0, reg[2];
	GClass aret;

	j = b->jmp.type;

	if (!isret(j) || j == Jret0)
		return;

	r0 = b->jmp.arg;
	b->jmp.type = Jret0;

	if (j == Jretc) { // class type 을 리턴 할 때 처리
		typclass(&aret, &typ[fn->retty]);
		if (aret.inmem) {
			assert(rtype(fn->retr) == RTmp);
			/*
			blit 명령어의 형식은 아래와 같다.
			'blit %src, %dest, w %size' # %src의 내용을 %dest로 %size만큼 복사
			아래는 blit 을 2개로 쪼개서 처리한다.

			blit0 r0, fn->retr
			blit1 INT(aret.type->size)
			%eax =l copy fn->retr
			*/
			emit(Ocopy, Kl, TMP(EAX), fn->retr, R);
			emit(Oblit1, 0, R, INT(aret.type->size), R);
			emit(Oblit0, 0, R, r0, fn->retr);
			ca = 1;
		} else {
			/*
			reg[0] =l load r0
			# aret.size > 8 이면
			r =l add r0, 8
			reg[1] =l load r
			*/
			ca = retr(reg, &aret);
			if (aret.size > 8) {
				r = newtmp("abi", Kl, fn);
				emit(Oload, Kl, reg[1], r, R);
				emit(Oadd, Kl, r, r0, getcon(8, fn));
			}
			emit(Oload, Kl, reg[0], r0, R);
		}
	} else { // 기본 타입을 리턴할 때 처리
		k = j - Jretw;
		if (KBASE(k) == 0) { // 정수형 리턴
			emit(Ocopy, k, TMP(EAX), r0, R); // %eax =k copy r0
			ca = 1;
		} else { // 실수형 리턴
			emit(Ocopy, k, TMP(XMM0), r0, R); // %xmm0 =k copy r0
			ca = 1 << 2;
		}
	}

	b->jmp.arg = CALL(ca);
}

/* argsclass() 의 목적
1. argument들의 class, size, align 등의 정보를 ac 저장.
2. 파라메터에 필요한 레지스터 개수 정보를 반환
 참고로 class 는 instruction 의 접미사를 결정하는데 필요하다.
	i0: 함수의 첫번째 명령어(보통 파라메터),
	i1 : 파라메터가 아닌 첫번째 명령어
	ac : aggregate class 정보 목록
*/
static int
argsclass(Ins *i0, Ins *i1, GClass *ac, int op, GClass *aret, Ref *env)
{
	/*
	varc : vaarg 여부
	envc : env 옵션 여부. env 는 closure environment pointer를 전달할 때 사용
	nint : 정수 레지스터 사용 개수
	nsse : 부동소수점용 SSE 레지스터 사용 개수
	*/
	int varc, envc,	nint, ni, nsse, ns, n, *pn;
	GClass *a;
	Ins *i;
	/* int 전달용 레지스터 개수 설정 */
	if (aret && aret->inmem) /* 메모리를 통해 argument 전달시 */
		nint = 5; /* hidden argument */
	else
		nint = 6; /* register를 통해 argument 전달시 */
	nsse = 8;// float 전달용 레지스터 사용 개수 설정
	varc = 0;
	envc = 0;
	for (i=i0, a=ac; i<i1; i++, a++) /* parameter instruction 순회 */
		switch (i->op - op + Oarg) { /* Opar 에서 Oarg 로 변환 하기 위한 연산. */
		case Oarg: /* integer or float type argument */
			if (KBASE(i->cls) == 0)
				pn = &nint;
			else
				pn = &nsse;
			if (*pn > 0) { /* 아직 register 가 남아 있으면 */
				--*pn;
				a->inmem = 0; /* register 로 설정 */
			} else /* register 가 바닥났으면 */
				a->inmem = 2; /* memory 로 설정 */
			a->align = 3;
			a->size = 8;
			a->cls[0] = i->cls;
			break;
		case Oargc: /* aggregate type argument */
			n = i->arg[0].val;
			typclass(a, &typ[n]);
			if (a->inmem)
				continue;
			ni = ns = 0;
			for (n=0; (uint)n*8<a->size; n++)
				if (KBASE(a->cls[n]) == 0)
					ni++;
				else
					ns++;
			if (nint >= ni && nsse >= ns) {/* parameter register 가 소모된다. */
				nint -= ni;
				nsse -= ns;
			} else
				a->inmem = 1; /* 더이상 남은 레지스터가 없으면 메모리로 넘김 */
			break;
		case Oarge: /* env type argument */
			envc = 1;
			if (op == Opar)
				*env = i->to;
			else
				*env = i->arg[0];
			break;
		case Oargv: /* vaarg argument */
			varc = 1;
			break;
		default:
			die("unreachable");
		}

	if (varc && envc)
		err("sysv abi does not support variadic env calls");
	/*
	|31 ... 13|12|11--8|7--4|3--0|
	            ^     ^    ^
				varc nsse nint
	*/
	return ((varc|envc) << 12) | ((6-nint) << 4) | ((8-nsse) << 8);
}

/* caller save register */
int dvm32_rsave[] = {
	EDI, ESI, EDX, ECX, R8, R9, R10, R11, EAX,
	XMM0, XMM1, XMM2, XMM3, XMM4, XMM5, XMM6, XMM7,
	XMM8, XMM9, XMM10, XMM11, XMM12, XMM13, XMM14, -1
};
/* callee save register */
int dvm32_rclob[] = {EBX, R12, R13, R14, R15, -1}; // 10, 11, 12, 13, 14, -1

MAKESURE(dvm_arrays_ok,
	sizeof dvm32_rsave == (NGPS+NFPS+1) * sizeof(int) &&
	sizeof dvm32_rclob == (NCLR+1) * sizeof(int)
);

/* layout of call's second argument (RCall)
 *
 *  29     12    8    4  3  0
 *  |0...00|x|xxxx|xxxx|xx|xx|                  range
 *          |    |    |  |  ` gp regs returned (0..2)
 *          |    |    |  ` sse regs returned   (0..2)
 *          |    |    ` gp regs passed         (0..6)
 *          |    ` sse regs passed             (0..8)
 *          ` 1 if rax is used to pass data    (0..1)
 */

bits
dvm32_retregs(Ref r, int p[2])
{/* return register 목록 bits 를 반환 */
	bits b;
	int ni, nf;

	assert(rtype(r) == RCall);
	b = 0;
	ni = r.val & 3;
	nf = (r.val >> 2) & 3;
	if (ni >= 1)
		b |= BIT(EAX);
	if (ni >= 2)
		b |= BIT(EDX);
	if (nf >= 1)
		b |= BIT(XMM0);
	if (nf >= 2)
		b |= BIT(XMM1);
	if (p) {
		p[0] = ni;
		p[1] = nf;
	}
	return b;
}

bits
dvm32_argregs(Ref r, int p[2])
{ /* argument 에 사용될 register 목록을 bit on/off 결과를 리턴 */
	bits b;
	int j, ni, nf, ra;
	/*
	 r.val 의 값
	|29 ... 13|12|11--8|7--4|3--0|
	            ^     ^    ^
				varc nsse nint
	*/
	assert(rtype(r) == RCall);
	b = 0;
	ni = (r.val >> 4) & 15; /* int register 사용 개수 */
	nf = (r.val >> 8) & 15; /* float register 사용 개수 */
	ra = (r.val >> 12) & 1; /* varg/env 설정 여부 */
	for (j=0; j<ni; j++)
		b |= BIT(dvm32_rsave[j]);/* caller save register 사용 셋팅 */
	for (j=0; j<nf; j++)
		b |= BIT(XMM0+j); /* float register 사용 셋팅 */
	if (p) { /* 레지스터 사용 개수를 외부로 전달 */
		p[0] = ni + ra;
		p[1] = nf;
	}
	return b | (ra ? BIT(EAX) : 0); /* varg/env 설정 셋팅 */
}

static Ref
rarg(int ty, int *ni, int *ns)
{ /* return register 할당 */
	if (KBASE(ty) == 0) /* type 이 정수형 일 때 */
		return TMP(dvm32_rsave[(*ni)++]);
	else /* 부동소수점형 일때 */
		return TMP(XMM0 + (*ns)++);
}

static void
selcall(Fn *fn, Ins *i0, Ins *i1, GRAlloc **rap)
{
	Ins *i;
	GClass *ac, *a, aret;
	int ca, ni, ns, al;
	uint stk, off;
	Ref r, r1, r2, reg[2], env;
	GRAlloc *ra;

	env = R;
	ac = alloc((i1-i0) * sizeof ac[0]);

	if (!req(i1->arg[1], R)) {
		assert(rtype(i1->arg[1]) == RType);
		typclass(&aret, &typ[i1->arg[1].val]);
		ca = argsclass(i0, i1, ac, Oarg, &aret, &env);
	} else
		ca = argsclass(i0, i1, ac, Oarg, 0, &env);

	for (stk=0, a=&ac[i1-i0]; a>ac;)
		if ((--a)->inmem) {
			if (a->align > 4)
				err("dvm32 abi requires alignments of 16 or less");
			stk += a->size;
			if (a->align == 4)
				stk += stk & 15;
		}
	stk += stk & 15;
	if (stk) {
		r = getcon(-(int64_t)stk, fn);
		emit(Osalloc, Kl, R, r, R);
	}

	if (!req(i1->arg[1], R)) {/* return 이 void 가 아닐 때 */
		if (aret.inmem) {
			/* get the return location from eax
			 * it saves one callee-save reg */
			r1 = newtmp("abi", Kl, fn);
			emit(Ocopy, Kl, i1->to, TMP(EAX), R);
			ca += 1;
		} else {
			/* todo, may read out of bounds.
			 * gcc did this up until 5.2, but
			 * this should still be fixed.
			 */
			if (aret.size > 8) {
				r = newtmp("abi", Kl, fn);
				aret.ref[1] = newtmp("abi", aret.cls[1], fn);
				emit(Ostorel, 0, R, aret.ref[1], r);
				emit(Oadd, Kl, r, i1->to, getcon(8, fn));
			}
			aret.ref[0] = newtmp("abi", aret.cls[0], fn);
			emit(Ostorel, 0, R, aret.ref[0], i1->to);
			ca += retr(reg, &aret);
			if (aret.size > 8)
				emit(Ocopy, aret.cls[1], aret.ref[1], reg[1], R);
			emit(Ocopy, aret.cls[0], aret.ref[0], reg[0], R);
			r1 = i1->to;
		}
		/* allocate return pad */
		ra = alloc(sizeof *ra);
		/* specific to NAlign == 3 */
		al = aret.align >= 2 ? aret.align - 2 : 0;
		ra->i = (Ins){Oalloc+al, Kl, r1, {getcon(aret.size, fn)}};
		ra->link = (*rap);
		*rap = ra;
	} else { /* return 이 void 일 때 */
		ra = 0;
		if (KBASE(i1->cls) == 0) {
			emit(Ocopy, i1->cls, i1->to, TMP(EAX), R);
			ca += 1;
		} else {
			emit(Ocopy, i1->cls, i1->to, TMP(XMM0), R);
			ca += 1 << 2;
		}
	}

	emit(Ocall, i1->cls, R, i1->arg[0], CALL(ca));

	if (!req(R, env))
		emit(Ocopy, Kl, TMP(EAX), env, R);
	else if ((ca >> 12) & 1) /* vararg call */
		emit(Ocopy, Kw, TMP(EAX), getcon((ca >> 8) & 15, fn), R);

	ni = ns = 0;
	if (ra && aret.inmem)
		emit(Ocopy, Kl, rarg(Kl, &ni, &ns), ra->i.to, R); /* pass hidden argument */

	for (i=i0, a=ac; i<i1; i++, a++) {
		if (i->op >= Oarge || a->inmem)
			continue;
		r1 = rarg(a->cls[0], &ni, &ns);
		if (i->op == Oargc) {
			if (a->size > 8) {
				r2 = rarg(a->cls[1], &ni, &ns);
				r = newtmp("abi", Kl, fn);
				emit(Oload, a->cls[1], r2, r, R);
				emit(Oadd, Kl, r, i->arg[1], getcon(8, fn));
			}
			emit(Oload, a->cls[0], r1, i->arg[1], R);
		} else
			emit(Ocopy, i->cls, r1, i->arg[0], R);
	}

	if (!stk)
		return;

	r = newtmp("abi", Kl, fn);
	for (i=i0, a=ac, off=0; i<i1; i++, a++) {
		if (i->op >= Oarge || !a->inmem)
			continue;
		r1 = newtmp("abi", Kl, fn);
		if (i->op == Oargc) {
			if (a->align == 4)
				off += off & 15;
			emit(Oblit1, 0, R, INT(a->type->size), R);
			emit(Oblit0, 0, R, i->arg[1], r1);
		} else
			emit(Ostorel, 0, R, i->arg[0], r1);
		emit(Oadd, Kl, r1, r, getcon(off, fn));
		off += a->size;
	}
	emit(Osalloc, Kl, r, getcon(stk, fn), R);
}

/*
목적 : 파라메터 처리. 파라미터 전달 레지스터를 확정하고, 파라미터의 로컬 변수를 할당한다.
	fn : 함수
	i0 : 함수의 첫번째 명령어(보통 파라메터), 
	i1 : 파라메터가 아닌 첫번째 명령어

	참고 : 아래 명령어 emit 은 역방향으로 되어 있다. 가장 아래에 나오는 명령어가 처음 명령어이다.
		   Fn 의 명령어는 첫머리에 파라메터 명령어가 위치한다.
*/
static int
selpar(Fn *fn, Ins *i0, Ins *i1)
{
	GClass *ac, *a, aret;
	Ins *i;
	int ni, ns, s, al, fa; /* fa : 파라미터 전달에 사용될 레지스터 개수 */
	Ref r, env;

	env = R; /* 임시 레지스터로 초기화 */
	ac = alloc((i1-i0) * sizeof ac[0]); /* 파라메터 개수만큼 GClass 할당 */
	curi = &insb[NIns]; /* 임시 명령어 보관소의 마지막 위치를 현재 명령어로 설정. */
	ni = ns = 0;

	/* 파라메터 전달에 사용될 레지스터 개수 확정 */
	if (fn->retty >= 0) { /* return type 이 복합 타입일 경우 */
		typclass(&aret, &typ[fn->retty]);/* return type의 aggregate class 정보 취득 */
		/*
		 argsclass() 의 결과
		|31 ... 13|12|11--8|7--4|3--0|
		            ^     ^    ^
		  		    varc  nsse nint
		*/
		fa = argsclass(i0, i1, ac, Opar, &aret, &env);
	} else /* return type 이 기본타입일 경우 */
		fa = argsclass(i0, i1, ac, Opar, 0, &env);
	fn->reg = dvm32_argregs(CALL(fa), 0); /* 파라미터 전달에 사용될 레지스터 할당 */
	/* 레지스터 전달 파라미터 처리 */
	for (i=i0, a=ac; i<i1; i++, a++) {
		if (i->op != Oparc || a->inmem)
			continue; /* parameter 가 아니거나 메모리 전달 방식이면 넘어감 */
		/*
		아래 코드는 역방향으로 emit 된다.
			i->to	=l alloc a->size
			storel a->ref[0], i->to
		
			# a->size > 8 인경우 아래 emit
			r		=l add i->to, $8
			tmp		=l storel a->ref[1], r
		*/
		if (a->size > 8) { /* parameter 크기가 8byte 보다 크면, aggregate class 이므로 8byte 레지스터 추가 할당 */
			r = newtmp("abi", Kl, fn);
			a->ref[1] = newtmp("abi", Kl, fn);
			emit(Ostorel, 0, R, a->ref[1], r); /* tmp = storel a->ref[1], r */
			emit(Oadd, Kl, r, i->to, getcon(8, fn)); /* r = add i->to, $8 */
		}
		a->ref[0] = newtmp("abi", Kl, fn);
		emit(Ostorel, 0, R, a->ref[0], i->to);/* storel a->ref[0], i->to */
		/* specific to NAlign == 3 */
		al = a->align >= 2 ? a->align - 2 : 0;
		emit(Oalloc+al, Kl, i->to, getcon(a->size, fn), R); /* i->to =l alloc a->size */
	}

	if (fn->retty >= 0 && aret.inmem) { /* return type 이 aggregate type 이면, return register의 내용을 r에 백업해서 비워 놓음 */
		r = newtmp("abi", Kl, fn);
		emit(Ocopy, Kl, r, rarg(Kl, &ni, &ns), R); /* r =l copy save_reg */
		fn->retr = r;
	}

	for (i=i0, a=ac, s=4; i<i1; i++, a++) {/* 메모리 전달 파라미터 처리 */
		switch (a->inmem) {
		case 1: /* aggregate class 인데 남는 레지스터가 없어서 메모리로 전달 할 때 */
			if (a->align > 4)
				err("sysv abi requires alignments of 16 or less");
			if (a->align == 4)
				s = (s+3) & -4;
			fn->tmp[i->to.val].slot = -s;
			s += a->size / 4;
			continue;
		case 2: /* 기본 타입인데 남는 레지스터가 없어서 메모리로 전달 할 때 */
			emit(Oload, i->cls, i->to, SLOT(-s), R); /* i->to =k load SLOT(-s) */
			s += 2;
			continue;
		}
		if (i->op == Opare)
			continue;
		r = rarg(a->cls[0], &ni, &ns);
		if (i->op == Oparc) {
			emit(Ocopy, a->cls[0], a->ref[0], r, R); /* a->ref[0] =k copy reg */
			if (a->size > 8) {
				r = rarg(a->cls[1], &ni, &ns);
				emit(Ocopy, a->cls[1], a->ref[1], r, R); /* a->ref[1] =k copy reg */
			}
		} else
			emit(Ocopy, i->cls, i->to, r, R); /* i->to =k copy reg */
	}
	/* closure environment 옵션 파라미터가 있는 경우 eax 의 값을 env 에 복사해 놓음. */
	if (!req(R, env))
		emit(Ocopy, Kl, env, TMP(EAX), R); // env =l copy %eax

	return fa | (s*4)<<12;
}

static Blk *
split(Fn *fn, Blk *b)
{
	Blk *bn;

	++fn->nblk;
	bn = newblk();
	bn->nins = &insb[NIns] - curi;
	idup(&bn->ins, curi, bn->nins);
	curi = &insb[NIns];
	bn->visit = ++b->visit;
	strf(bn->name, "%s.%d", b->name, b->visit);
	bn->loop = b->loop;
	bn->link = b->link;
	b->link = bn;
	return bn;
}

static void
chpred(Blk *b, Blk *bp, Blk *bp1)
{
	Phi *p;
	uint a;

	for (p=b->phi; p; p=p->link) {
		for (a=0; p->blk[a]!=bp; a++)
			assert(a+1<p->narg);
		p->blk[a] = bp1;
	}
}

static void
selvaarg(Fn *fn, Blk *b, Ins *i)
{
	Ref loc, lreg, lstk, nr, r0, r1, c4, c8, c16, c, ap;
	Blk *b0, *bstk, *breg;
	int isint;

	c4 = getcon(4, fn);
	c8 = getcon(8, fn);
	c16 = getcon(16, fn);
	ap = i->arg[0];
	isint = KBASE(i->cls) == 0;

	/* @b [...]
	       r0 =l add ap, (0 or 4)
	       nr =l loadsw r0
	       r1 =w cultw nr, (48 or 176)
	       jnz r1, @breg, @bstk
	   @breg
	       r0 =l add ap, 16
	       r1 =l loadl r0
	       lreg =l add r1, nr
	       r0 =w add nr, (8 or 16)
	       r1 =l add ap, (0 or 4)
	       storew r0, r1
	   @bstk
	       r0 =l add ap, 8
	       lstk =l loadl r0
	       r1 =l add lstk, 8
	       storel r1, r0
	   @b0
	       %loc =l phi @breg %lreg, @bstk %lstk
	       i->to =(i->cls) load %loc
	*/

	loc = newtmp("abi", Kl, fn);
	emit(Oload, i->cls, i->to, loc, R);
	b0 = split(fn, b);
	b0->jmp = b->jmp;
	b0->s1 = b->s1;
	b0->s2 = b->s2;
	if (b->s1)
		chpred(b->s1, b, b0);
	if (b->s2 && b->s2 != b->s1)
		chpred(b->s2, b, b0);
	/* 아래 코드는 역순으로 되어 있다. */
	lreg = newtmp("abi", Kl, fn);
	nr = newtmp("abi", Kl, fn);
	r0 = newtmp("abi", Kw, fn);
	r1 = newtmp("abi", Kl, fn);
	emit(Ostorew, Kw, R, r0, r1);
	emit(Oadd, Kl, r1, ap, isint ? CON_Z : c4);
	emit(Oadd, Kw, r0, nr, isint ? c8 : c16);
	r0 = newtmp("abi", Kl, fn);
	r1 = newtmp("abi", Kl, fn);
	emit(Oadd, Kl, lreg, r1, nr);
	emit(Oload, Kl, r1, r0, R);
	emit(Oadd, Kl, r0, ap, c16);
	breg = split(fn, b);
	breg->jmp.type = Jjmp;
	breg->s1 = b0;

	lstk = newtmp("abi", Kl, fn);
	r0 = newtmp("abi", Kl, fn);
	r1 = newtmp("abi", Kl, fn);
	emit(Ostorel, Kw, R, r1, r0);
	emit(Oadd, Kl, r1, lstk, c8);
	emit(Oload, Kl, lstk, r0, R);
	emit(Oadd, Kl, r0, ap, c8);
	bstk = split(fn, b);
	bstk->jmp.type = Jjmp;
	bstk->s1 = b0;

	b0->phi = alloc(sizeof *b0->phi);
	*b0->phi = (Phi){
		.cls = Kl, .to = loc,
		.narg = 2,
		.blk = vnew(2, sizeof b0->phi->blk[0], PFn),
		.arg = vnew(2, sizeof b0->phi->arg[0], PFn),
	};
	b0->phi->blk[0] = bstk;
	b0->phi->blk[1] = breg;
	b0->phi->arg[0] = lstk;
	b0->phi->arg[1] = lreg;
	r0 = newtmp("abi", Kl, fn);
	r1 = newtmp("abi", Kw, fn);
	b->jmp.type = Jjnz;
	b->jmp.arg = r1;
	b->s1 = breg;
	b->s2 = bstk;
	c = getcon(isint ? 48 : 176, fn);
	emit(Ocmpw+Ciult, Kw, r1, nr, c);
	emit(Oloadsw, Kl, nr, r0, R);
	emit(Oadd, Kl, r0, ap, isint ? CON_Z : c4);
}

static void
selvastart(Fn *fn, int fa, Ref ap)
{
	Ref r0, r1;
	int gp, fp, sp;

	gp = ((fa >> 4) & 15) * 8;
	fp = 48 + ((fa >> 8) & 15) * 16;
	sp = fa >> 12;
	r0 = newtmp("abi", Kl, fn);
	r1 = newtmp("abi", Kl, fn);
	emit(Ostorel, Kw, R, r1, r0);
	emit(Oadd, Kl, r1, TMP(EBP), getcon(-176, fn));
	emit(Oadd, Kl, r0, ap, getcon(16, fn));
	r0 = newtmp("abi", Kl, fn);
	r1 = newtmp("abi", Kl, fn);
	emit(Ostorel, Kw, R, r1, r0);
	emit(Oadd, Kl, r1, TMP(EBP), getcon(sp, fn));
	emit(Oadd, Kl, r0, ap, getcon(8, fn));
	r0 = newtmp("abi", Kl, fn);
	emit(Ostorew, Kw, R, getcon(fp, fn), r0);
	emit(Oadd, Kl, r0, ap, getcon(4, fn));
	emit(Ostorew, Kw, R, getcon(gp, fn), ap);
}

void
dvm32_abi(Fn *fn)
{
	Blk *b;
	Ins *i, *i0, *ip;
	GRAlloc *ral;
	int n, fa;

	for (b=fn->start; b; b=b->link)
		b->visit = 0; /* bb의 방문 횟수 초기화 */

	/* lower parameters */
	for (b=fn->start, i=b->ins; i<&b->ins[b->nins]; i++) /* 파라메터 처리를 위해 파라메터 관련 명령어가 끝나는 위치 검색 */
		if (!ispar(i->op))
			break;
	fa = selpar(fn, b->ins, i); /* 파라미터 emit */
	/* 파라미터 처리 명령어가 추가된 만큼 insb 확장 */
	n = b->nins - (i - b->ins) + (&insb[NIns] - curi);
	i0 = alloc(n * sizeof(Ins));
	ip = icpy(ip = i0, curi, &insb[NIns] - curi);
	ip = icpy(ip, i, &b->ins[b->nins] - i);
	b->nins = n;
	b->ins = i0;

	/* lower calls, returns, and vararg instructions */
	ral = 0;
	b = fn->start;
	do {
		if (!(b = b->link))
			b = fn->start; /* do it last */
		if (b->visit)
			continue;
		curi = &insb[NIns];
		selret(b, fn);
		for (i=&b->ins[b->nins]; i!=b->ins;)
			switch ((--i)->op) {
			default:
				emiti(*i);
				break;
			case Ocall:
				for (i0=i; i0>b->ins; i0--)
					if (!isarg((i0-1)->op))
						break;
				selcall(fn, i0, i, &ral);
				i = i0;
				break;
			case Ovastart:
				selvastart(fn, fa, i->arg[0]);
				break;
			case Ovaarg:
				selvaarg(fn, b, i);
				break;
			case Oarg:
			case Oargc:
				die("unreachable");
			}
		if (b == fn->start)
			for (; ral; ral=ral->link)
				emiti(ral->i);
		b->nins = &insb[NIns] - curi;
		idup(&b->ins, curi, b->nins);
	} while (b != fn->start);

	if (debug['A']) {
		fprintf(stderr, "\n> After ABI lowering:\n");
		printfn(fn, stderr);
	}
}
