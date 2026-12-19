#include "dvm.h"
#include <limits.h>

// keyword map
static const char* kwmap[Ntok];
static unsigned char lexh[1 << (32 - M)]; // 512
static FILE* inf;
static char* inpath;
static char* source;
static int source_pos;
static int thead;
static int lnum; // line number
static tok_val tokval;
tok_val* cur_tok = &tokval;



static void err(char* s, ...)
{
	va_list ap;

	va_start(ap, s);
	fprintf(stderr, "dvm:%s:%d: ", inpath, lnum);
	vfprintf(stderr, s, ap);
	fprintf(stderr, "\n");
	va_end(ap);
#ifdef DVM_EMBEDDED
    dvm_trap(s);
#else
    exit(1);
#endif
}

#ifdef DVM_EMBEDDED
static int source_end;
#endif
static char ggetc() {
#ifdef DVM_EMBEDDED
    if (source_pos < 0 || source_pos > source_end) dvm_trap("truncated program");
#endif
	assert(source);
	return source[source_pos++];
}

static void unggetc() {
	--source_pos;
}


static int64_t getint()
{
	uint64_t n;
	int c, m;

	n = 0;
	c = ggetc();
	
	// 부호가 있는지 확인
	m = (c == '-'); 
	if (m || c == '+')
		c = ggetc();
	
	do {
		n = 10 * n + (c - '0');
		c = ggetc();
	} while ('0' <= c && c <= '9');

	unggetc();
	if (m) // 음수 기호가 있으면 숫자를 음수로 변환
		n = 1 + ~n;
	return *(int64_t*)&n;
}

static int lex()
{
	static char tok[NString];
	int c, i, esc;
	int t;

Start:
	do
		c = ggetc();
	while (isblank(c));

	t = Txxx;
	tokval.chr = c;
	switch (c) {
	case '\0':
	case EOF:
		return Teof;
	case ',':
		return Tcomma;
	case '(':
		return Tlparen;
	case ')':
		return Trparen;
	case '+':
		return Tplus;
	case '-':
		return Tminus;
	case '%': // register start
		t = Treg;
		//c = ggetc();
		goto Alpha;
	case '@': // type?
		t = Ttype;
		//c = ggetc();
		goto Alpha;
	case '$': // constant
		t = Tconst;
		c = ggetc();
		goto Number;
	case '#': // # : one line comment
		while ((c = ggetc()) != '\n' && c != EOF)
			;
		goto NewLine;
	case '/':
		if ((c = ggetc()) == '*') {
			int run = 1;
			while (run) {
				if ((c = ggetc()) == '*')
					if ((c = ggetc()) == '/')
						run = 0;
				else if (c == EOF)
					run = 0;
			}
		}
		goto Start;
	case '\n':
		NewLine:
		lnum++;
		return Tnl;
	}

	Number:
	if (isdigit(c) || c == '-' || c == '+') {
		unggetc();
		tokval.num = getint();
		if (t != Txxx)
			return t;
		return Tnum;
	}

	if (c == '"') { // 문자열 처리
		t = Tstr;
	Quoted:
		tokval.str = dvm_vnew(2, 1, PFn); // 2byte 할당
		tokval.str[0] = c;
		esc = 0; // escape
		for (i = 1;; i++) {
			c = ggetc();
			if (c == EOF)
				err("unterminated string");
			dvm_vgrow(&tokval.str, i + 2);
			tokval.str[i] = c;
			if (c == '"' && !esc) {
				tokval.str[i + 1] = 0;
				return t;
			}
			esc = (c == '\\' && !esc);
		}
	}
Alpha:
	// a-zA-Z, ., _ 가 아닌 문자가 들어오면 오류
	if (!isalpha(c) && c != '.' && c != '_' && c != '%' && c != '@')
		err("invalid character %c (%d)", c, c);

	i = 0;
	do {
		if (i >= NString - 1)
			err("identifier too long");
		tok[i++] = c;
		c = ggetc();
	} while (isalpha(c) || c == '$' || c == '.' || c == '_' || c == ':' || isdigit(c));

	tok[i] = 0;
	unggetc();
	tokval.str = tok;
	if (t != Txxx) { 
		/*앞서서 token type 이 정해 
		진게 있으면 그대로 리턴*/
		return t;
	}

	// label
	if (tok[i - 1] == ':') {
		tok[i - 1] = 0; // : 삭제
		return Tlbl;
	}

	// section
	if (!strcmp(".text", tok) ||
		!strcmp(".globl", tok) ||
		!strcmp(".type", tok) ||
		!strcmp(".size", tok) ||
		!strcmp(".data", tok) ||
		!strcmp(".section", tok))
		return Tsec;

	// directive
	if (!strcmp(".byte", tok) ||
		!strcmp(".int", tok) ||
		!strcmp(".quad", tok) ||
		!strcmp(".ascii", tok) || 
		!strcmp(".balign", tok) ||
		!strcmp(".p2align", tok) ||
		!strcmp(".rodata", tok) ||
		!strcmp(".end", tok) )
		return Tdir;

	// debug .file .loc
	if (!strcmp(".file", tok) ||
		!strcmp(".loc", tok))
		return Tdbg;

	t = lexh[dvm_hash(tok) * K >> M];

	// instruction
	if (t > Txxx && t < NInst + 1 &&
		strcmp(kwmap[t], tok) == 0)
		return Tinst;

	if (t == Txxx || strcmp(kwmap[t], tok) != 0) {
		// identifier
		return Tiden;
	}

	err("unknown keyword %s", tok);
	return Txxx;
}

void dvm_lex_init(char* src, char* path)
{
	static int done;
	int i;
	long h;

	source = src;
#ifdef DVM_EMBEDDED
    source_end = strlen(src);
#endif
	inpath = path;
	source_pos = 0;
	thead = Txxx;
	lnum = 0;

	/* Older lexers reject '!' before resolving unknown FFI names to
	 * address zero. Keep unmarked programs valid for the original ABI. */
	if (source[0] == '!') {
		static const char marker[] = "!arc_v2\n";
		if (strncmp(source, marker, sizeof(marker) - 1))
			err("unsupported DVM bytecode version");
		source_pos = sizeof(marker) - 1;
		++lnum;
	}

	if (done)
		return;
	for (i = 0; i < NInst; ++i)
		if (dvm_opcode_map[i])
			kwmap[i + 1] = dvm_opcode_map[i];
	for (i = 0; i < NReg; ++i)
		if (dvm_register_map[i])
			kwmap[i + NInst + 1] = dvm_register_map[i];

	assert(Ntok <= UCHAR_MAX);
	for (i = 0; i < Ntok; ++i)
		if (kwmap[i]) { // 값이 있으면
			h = dvm_hash(kwmap[i]) * K >> M;
			assert(lexh[h] == Txxx);
			lexh[h] = i;
		}
	done = 1;
}

// 현재 토큰 확인
int dvm_lex_peek()
{
	if (thead == Txxx)
		thead = lex();
	return thead;
}

// 다음토큰 얻기
int dvm_lex_next()
{
	int t;

	t = dvm_lex_peek();
	thead = Txxx;
	return t;
}

// new line 까지 토큰 먹음
int dvm_lex_nextnl()
{
	int t;

	while ((t = dvm_lex_next()) == Tnl)
		;
	return t;
}

// next() 후에 peek() 으로 새로운 token 을 꺼내고 싶지 않을 때
void dvm_lex_set_thaed(int t) // reverse peek
{
	thead = t;
}

// token consume 없이 앞 token 반환
int dvm_lex_lookahead()
{
	int last_source_pos = source_pos;
	tok_val last_tokval = tokval;
	int last_thead = thead;
	int last_lnum = lnum; // line number

	int t = dvm_lex_next();

	source_pos = last_source_pos;
	tokval = last_tokval;
	thead = last_thead;
	lnum = last_lnum;

	return t;
}

void dvm_lex_expect(int t)
{
	static char* ttoa[] = {
		[Tlbl] = "label",
		[Tcomma] = ",",
		[Tnl] = "newline",
		[Tlparen] = "(",
		[Trparen] = ")",
		[Teof] = 0,
	};
	char buf[128], * s1, * s2;
	int t1;

	t1 = dvm_lex_next();
	if (t == t1)
		return;
	s1 = ttoa[t] ? ttoa[t] : "??";
	s2 = ttoa[t1] ? ttoa[t1] : "??";
	sprintf(buf, "%s expected, got %s instead", s1, s2);
	err(buf);
}

void dvm_lex_test()
{
	gtoken token = dvm_lex_next();
	for (; token != Txxx; token = dvm_lex_next())
	{
		switch (token) {
		case Teof:
			printf("type : %i, tokens : eof \n", token);
			break;
		case Tcomma:
			printf("type : %i, tokens : , \n", token);
			break;
		case Tlparen:
			printf("type : %i, tokens : ( \n", token);
			break;
		case Trparen:
			printf("type : %i, tokens : ) \n", token);
			break;
		case Tplus:
			printf("type : %i, tokens : + \n", token);
			break;
		case Tminus:
			printf("type : %i, tokens : - \n", token);
			break;
		case Tnl:
			break;
		case Tconst:
			printf("type : %i, tokens : $%lld \n", token, (long long)cur_tok->num);
			break;
		case Tnum: 
			printf("type : %i, tokens : %lld \n", token, (long long)cur_tok->num);
			break;
		default:
			printf("type : %i, tokens : %s \n", token, cur_tok->str);
			break;
		}
	}
}
