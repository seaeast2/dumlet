#include <assert.h>
#include <inttypes.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAKESURE(what, x) typedef char make_sure_##what[(x)?1:-1]
#define die(...) die_(__FILE__, __VA_ARGS__)

typedef unsigned char uchar;
typedef unsigned int uint;
typedef unsigned long ulong;
typedef unsigned long long bits;

typedef struct BSet BSet;
typedef struct Ref Ref;
typedef struct Op Op;
typedef struct Ins Ins;
typedef struct Phi Phi;
typedef struct Blk Blk;
typedef struct Use Use;
typedef struct Sym Sym;
typedef struct Alias Alias;
typedef struct Tmp Tmp;
typedef struct Con Con;
typedef struct Addr Mem;
typedef struct Fn Fn;
typedef struct Typ Typ;
typedef struct Field Field;
typedef struct Dat Dat;
typedef struct Lnk Lnk;
typedef struct Target Target;

enum {
	NString = 80,
	NIns    = 1 << 20,
	NAlign  = 3,
	NField  = 32,
	NBit    = CHAR_BIT * sizeof(bits), /*64*/
};

struct Target { /* class 로 이해하면 편하다. */
	char name[16];
	char apple; /* apple cpu 여부 */
	int gpr0;   /* first general purpose reg */
	int ngpr;	/* general purpose reg count */
	int fpr0;   /* first floating point reg */
	int nfpr;   /* floating point reg count */
	bits rglob; /* globally live regs (e.g., sp, fp) */
	int nrglob; /* globally live regs count */
	int *rsave; /* caller-save */
	int nrsave[2];
	bits (*retregs)(Ref, int[2]);
	bits (*argregs)(Ref, int[2]);
	int (*memargs)(int);
	void (*abi0)(Fn *); /* 초기에 abi에 따라 할 수 있는 변환 수행 */
	void (*abi1)(Fn *);
	void (*isel)(Fn *);
	void (*emitfn)(Fn *, FILE *);
	void (*emitfin)(FILE *);
	char asloc[4];
	char assym[4];
};

#define BIT(n) ((bits)1 << (n))

enum {
	RXX = 0,
	Tmp0 = NBit, /* first non-reg temporary */
};

struct BSet { /* bit set.bits 를 연결해서 거대한 bit on / off 스위치로 사용 가능 */
	uint nt;
	bits *t;
};

struct Ref { /* Fn 안에 있는 data 저장소에 대한 참조(reference) */
	uint type:3; /* 저장소 종류 : RTmp, RCon, RInt, RType, RSlot, RCall, RMem */
	uint val:29; /* imm value or register #. register # 는 regtoa() 함수에서 확인 요망 */
};

enum {/* Ref 의 type 종류 */
	RTmp,	/* 0 : Fn.tmp 의 index. Register의 참조 */
	RCon,	/* 1 : Fn.con 의 index. 상수를 참조 */
	RInt,	/* 2 : Ref.val 에 직접 integer 값 참조 */
	RType,	/* 3 : last kind to come out of the parser */
	RSlot,	/* 4 : Stack push size. %rbp 를 기준으로 offset 설정. local value stack 참조 */
	RCall,	/* 5 : 호출 참조 */
	RMem,	/* 6 : Fn.mem 의 index */
};

#define R        (Ref){RTmp, 0}  /* 일종의 null 값으로 쓰임. */
#define UNDEF    (Ref){RCon, 0}  /* represents uninitialized data */
#define CON_Z    (Ref){RCon, 1}
#define TMP(x)   (Ref){RTmp, x}
#define CON(x)   (Ref){RCon, x}
#define SLOT(x)  (Ref){RSlot, (x)&0x1fffffff}
#define TYPE(x)  (Ref){RType, x}
#define CALL(x)  (Ref){RCall, x}
#define MEM(x)   (Ref){RMem, x}
#define INT(x)   (Ref){RInt, (x)&0x1fffffff}

static inline int req(Ref a, Ref b)
{ /* Ref Equal */
	return a.type == b.type && a.val == b.val;
}

static inline int rtype(Ref r)
{ /* Ref 의 type 조회 */
	if (req(r, R))
		return -1;
	return r.type;
}

static inline int rsval(Ref r)
{ /* Ref 의 val 얻기 */
	/* return ((int32_t)r.val << 3) >> 3; */
	return (int32_t)((int64_t)r.val << 3) >> 3;
}

enum CmpI {
	Cieq,
	Cine,
	Cisge,
	Cisgt,
	Cisle,
	Cislt,
	Ciuge,
	Ciugt,
	Ciule,
	Ciult,
	NCmpI,
};

enum CmpF {
	Cfeq,
	Cfge,
	Cfgt,
	Cfle,
	Cflt,
	Cfne,
	Cfo,
	Cfuo,
	NCmpF,
	NCmp = NCmpI + NCmpF,
};

enum O {
	Oxxx,
#define O(op, x, y) O##op,
	#include "ops.h"
	NOp,
};

/*
	Jret(wlsd) : 기본 타입 리턴
	Jret(sb,ub,sh,uh) : singed byte/half word, unsinged byte/half word 타입 리턴
	Jretc : class 타입 리턴
	Jret0 : void 리턴
	Jjmp : 무조건 점프
	Jjnz : jump if not zero
	Jjfieq : 
	Jjfine : 
*/
enum J {
	Jxxx,
#define JMPS(X)                                 \
	X(retw)   X(retl)   X(rets)   X(retd)   \
	X(retsb)  X(retub)  X(retsh)  X(retuh)  \
	X(retc)   X(ret0)   X(jmp)    X(jnz)    \
	X(jfieq)  X(jfine)  X(jfisge) X(jfisgt) \
	X(jfisle) X(jfislt) X(jfiuge) X(jfiugt) \
	X(jfiule) X(jfiult) X(jffeq)  X(jffge)  \
	X(jffgt)  X(jffle)  X(jfflt)  X(jffne)  \
	X(jffo)   X(jffuo)  X(hlt)
#define X(j) J##j,
	JMPS(X)
#undef X
	NJmp
};

enum {
	Ocmpw = Oceqw,
	Ocmpw1 = Ocultw,
	Ocmpl = Oceql,
	Ocmpl1 = Ocultl,
	Ocmps = Oceqs,
	Ocmps1 = Ocuos,
	Ocmpd = Oceqd,
	Ocmpd1 = Ocuod,
	Oalloc = Oalloc4,
	Oalloc1 = Oalloc16,
	Oflag = Oflagieq,
	Oflag1 = Oflagfuo,
	NPubOp = Onop,
	Jjf = Jjfieq,
	Jjf1 = Jjffuo,
};

#define INRANGE(x, l, u) ((unsigned)(x) - l <= u - l) /* linear in x */
#define isstore(o) INRANGE(o, Ostoreb, Ostored)
#define isload(o) INRANGE(o, Oloadsb, Oload)
#define isext(o) INRANGE(o, Oextsb, Oextuw)
#define ispar(o) INRANGE(o, Opar, Opare)
#define isarg(o) INRANGE(o, Oarg, Oargv)
#define isret(j) INRANGE(j, Jretw, Jret0)
#define isparbh(o) INRANGE(o, Oparsb, Oparuh)
#define isargbh(o) INRANGE(o, Oargsb, Oarguh)
#define isretbh(j) INRANGE(j, Jretsb, Jretuh)

enum { /* class : 명령어의 접미사를 결정하는데 주로 사용된다. */
	Kx = -1, /* "top" class (see usecheck() and clsmerge()) */
	Kw, /* 0(00) : word */
	Kl, /* 1(01) : long */
	Ks, /* 2(10) : float */
	Kd  /* 3(11) : double */
};

#define KWIDE(k) ((k)&1) /* 바로 위 enum, kw,kl,ks,kd 에서 32bit, 64bit 형을 판별 */
#define KBASE(k) ((k)>>1) /* 바로 위 enum, kw,kl,ks,kd 에서 integer, float 형을 판별 */

struct Op {
	char *name;
	short argcls[2][4];
	int canfold;
};

struct Ins { /* 명령어 */
	uint op:30;
	uint cls:2;	/*class  Kx:-1, Kw:0, Kl:1, Ks:2, Kd:3*/
	/*to, arg 의 Ref 는 register 의 번호를 저장하고 있다.*/
	Ref to;		/*dest register*/
	Ref arg[2];	/*src operand 0, 1*/
};

struct Phi { /* phi 합류 노드 */
	Ref to;
	Ref *arg;
	Blk **blk; /* phi 함수로 들어오는 bb 목록 */
	uint narg; /* phi 함수 argument 개수 */
	int cls;
	Phi *link;
};

struct Blk { /* Basic Block */
	Phi *phi;
	Ins *ins; 	/*instruction list*/
	uint nins; 	/*instrunction count*/
	struct {
		short type;
		Ref arg;
	} jmp;
	/* 	s1, s2는 현재 bb 이후에 갈 곳. jmp 는 무조건 jmp 와 조건 jmp 가 있는데 s2 는 조건 jmp 일 때 사용 */
	Blk *s1; 	/*true 이면 갈곳*/
	Blk *s2; 	/*false 이면 갈곳*/
	Blk *link; 	/*next bb. parsing 순서대로임.*/

	uint id;
	uint visit; /*방문 횟수*/

	Blk *idom; /*직접 지배자*/
	Blk *dom, *dlink;
	Blk **fron; /*이 노드의 지배 경계(dominance frontier) ??*/
	uint nfron;

	Blk **pred;
	uint npred;
	BSet in[1], out[1], gen[1];
	int nlive[2];
	int loop;
	char name[NString];
};

struct Use {
	enum {
		UXXX,
		UPhi,
		UIns,
		UJmp,
	} type;
	uint bid;
	union {
		Ins *ins;
		Phi *phi;
	} u;
};

struct Sym {
	enum {
		SGlo,
		SThr, /*Thread local storage*/
	} type;

	/*
	+-------------+ 31
	| itbl stridx |  util.c 의 itbl[idx].str[stridx]
	+-------------+ 12
	| itbl idx    |  util.c 의 itbl[idx]
	+-------------+ 0
	*/
	uint32_t id; /*하위 11bit 는 itbl index, 12bit 이후는 itbl.str 의 index*/
};

enum {
	NoAlias,
	MayAlias,
	MustAlias
};

struct Alias {
	enum {
		ABot = 0,
		ALoc = 1, /* stack local */
		ACon = 2,
		AEsc = 3, /* stack escaping */
		ASym = 4,
		AUnk = 6,
	#define astack(t) ((t) & 1)
	} type;
	int base;
	int64_t offset;
	union {
		Sym sym;
		struct {
			int sz; /* -1 if > NBit */
			bits m;
		} loc;
	} u;
	Alias *slot;
};

struct Tmp { /* 가상 레지스터, 임시 변수 */
	char name[NString];
	Ins *def; /* instruction */
	Use *use;
	uint ndef, nuse;
	uint bid; /* id of a defining block */
	uint cost;
	int slot; /* -1 for unset. size */
	short cls; /* class */
	struct {
		int r;  /* register or -1 */
		int w;  /* weight */
		bits m; /* avoid these registers */
	} hint;
	int phi;
	Alias alias;
	enum {
		WFull,
		Wsb, /* must match Oload/Oext order */
		Wub,
		Wsh,
		Wuh,
		Wsw,
		Wuw
	} width;
	int visit;
};

struct Con { /* Constant Value : 상수값. */
	enum {
		CUndef,
		CBits, 	/* 즉시 상수 값. bits 를 참조. */
		CAddr, 	/* 주소를 가진 상수. sym 을 참조. 주소를 가진 상수의 예: 부동소수점 값. .rodata 영역에 기록된다. */
	} type;
	Sym sym; 	/* 주소 있는 상수의 label */
	union {
		int64_t i;
		double d;
		float s;
	} bits;
	char flt; /* 1 to print as s, 2 to print as d */
};

typedef struct Addr Addr;

struct Addr { /* amd64 addressing */ /* 메모리 주소 */
	Con offset;
	Ref base;
	Ref index;
	int scale;
};

struct Lnk { /* Link 정보 */
	char export;
	char thread;
	char align;
	char *sec;
	char *secf;
};

struct Fn { /* 함수 정의 */
	Blk *start;
	Tmp *tmp; 	/* 무한 가상 레지스터 목록. 0~Tmp0 까지는 물리 레지스터로 예약되어 있음. */
	Con *con; 	/* 상수 목록 */
	Mem *mem; 	/* local stack 영역 */
	int ntmp; 	/* 가상 레지스터(임시변수) 개수 */
	int ncon; 	/* 상수 개수 */
	int nmem; 	/* stack 영역 개수 */
	uint nblk; 	/* bb 개수 */	
	int retty; 	/* index in typ[], -1 if no aggregate return. retty 은 typ 의 index 임 */
	Ref retr; 	/* return register */	
	Blk **rpo; 	/* rpo(reverse post order) : bb 의 그래프(cfg)를 깊이우선(dfs)으로 탐색하여, leaf 부터 높은 번호를 부여한 순서. */
	bits reg; 	/* argument register bit. argument 전달에 필요한 레지스터 bits */
	int slot; 	/* local variable storage size. 4byte aligned. */
	char vararg;
	char dynalloc; /* 동적할당?? */
	char name[NString];
	Lnk lnk; 	/* link 정보 */
};

struct Typ { /* 타입 정보 */
	char name[NString];
	char isdark;
	char isunion;
	int align;
	uint64_t size;
	uint nunion; /* Fields 의 개수 */
	struct Field {
		enum {
			FEnd,
			Fb,  /* byte */
			Fh,  /* half word */
			Fw,  /* word */
			Fl,  /* long */
			Fs,  /* float */
			Fd,  /* double */
			FPad,/* padding */
			FTyp,/* aggregate type */
		} type;
		uint len; /* or index in typ[] for FTyp */
	} (*fields)[NField+1];
};

struct Dat {
	enum {
		DStart,
		DEnd,
		DB,
		DH,
		DW,
		DL,
		DZ
	} type;
	char *name;
	Lnk *lnk;
	union {
		int64_t num;
		double fltd;
		float flts;
		char *str;
		struct {
			char *name;
			int64_t off;
		} ref;
	} u;
	char isref;
	char isstr;
};

/* main.c */
extern Target T;
extern char debug['Z'+1];

/* util.c */
typedef enum {
	PHeap, /* free() necessary */
	PFn, /* discarded after processing the function */
} Pool;

extern Typ *typ;
extern Ins insb[NIns], *curi;
uint32_t hash(char *);
//void die_(char*, char*, ...) __attribute__((noreturn));
void die_(char *, char *, ...);
void *emalloc(size_t);
void *alloc(size_t);
void freeall(void);
void *vnew(ulong, size_t, Pool);
void vfree(void *);
void vgrow(void *, ulong);
void strf(char[NString], char *, ...);
uint32_t intern(char *);
char *str(uint32_t);
int argcls(Ins *, int);
int isreg(Ref);
int iscmp(int, int *, int *);
void emit(int, int, Ref, Ref, Ref);
void emiti(Ins);
void idup(Ins **, Ins *, ulong);
Ins *icpy(Ins *, Ins *, ulong);
int cmpop(int);
int cmpneg(int);
int clsmerge(short *, short);
int phicls(int, Tmp *);
Ref newtmp(char *, int, Fn *);
void chuse(Ref, int, Fn *);
int symeq(Sym, Sym);
Ref newcon(Con *, Fn *);
Ref getcon(int64_t, Fn *);
int addcon(Con *, Con *);
void salloc(Ref, Ref, Fn *);
void dumpts(BSet *, Tmp *, FILE *);

void bsinit(BSet *, uint);
void bszero(BSet *);
uint bscount(BSet *);
void bsset(BSet *, uint);
void bsclr(BSet *, uint);
void bscopy(BSet *, BSet *);
void bsunion(BSet *, BSet *);
void bsinter(BSet *, BSet *);
void bsdiff(BSet *, BSet *);
int bsequal(BSet *, BSet *);
int bsiter(BSet *, int *);

static inline int
bshas(BSet *bs, uint elt)
{
	assert(elt < bs->nt * NBit);
	return (bs->t[elt/NBit] & BIT(elt%NBit)) != 0;
}

/* parse.c */
extern Op optab[NOp];
/* void parse(FILE*, char*, void(Dat*), void(Fn*)); */
/* void parse(FILE* f, char* path, void data(Dat*), void func(Fn*)); */
void parse(FILE* f, char* path, void dbgfile(char*), void data(Dat*), void func(Fn*));
void printfn(Fn *, FILE *);
void printref(Ref, Fn *, FILE *);
/* void err(char*, ...) __attribute__((noreturn)); */
void err(char*, ...);

/* abi.c */
void elimsb(Fn *);

/* cfg.c */
Blk *newblk(void);
void edgedel(Blk *, Blk **);
void fillpreds(Fn *);
void fillrpo(Fn *);
void filldom(Fn *);
int sdom(Blk *, Blk *);
int dom(Blk *, Blk *);
void fillfron(Fn *);
void loopiter(Fn *, void (*)(Blk *, Blk *));
void fillloop(Fn *);
void simpljmp(Fn *);

/* mem.c */
void promote(Fn *);
void coalesce(Fn *);

/* alias.c */
void fillalias(Fn *);
void getalias(Alias *, Ref, Fn *);
int alias(Ref, int, int, Ref, int, int *, Fn *);
int escapes(Ref, Fn *);

/* load.c */
int loadsz(Ins *);
int storesz(Ins *);
void loadopt(Fn *);

/* ssa.c */
void filluse(Fn *);
void fillpreds(Fn *);
void fillrpo(Fn *);
void ssa(Fn *);
void ssacheck(Fn *);

/* copy.c */
void copy(Fn *);

/* fold.c */
void fold(Fn *);

/* simpl.c */
void simpl(Fn *);

/* live.c */
void liveon(BSet *, Blk *, Blk *);
void filllive(Fn *);

/* spill.c */
void fillcost(Fn *);
void spill(Fn *);

/* rega.c */
void rega(Fn *);

/* emit.c */
void emitfnlnk(char *, Lnk *, FILE *);
void emitdat(Dat *, FILE *);
void emitdbgfile(char *, FILE *);
void emitdbgloc(uint, uint, FILE *);
int stashbits(void *, int);
void elf_emitfnfin(char *, FILE *);
void elf_emitfin(FILE *);
void macho_emitfin(FILE *);
