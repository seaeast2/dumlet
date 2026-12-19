/* Vector and pool utilities adapted from QBE. See LICENSE.qbe.txt. */
#include "dvm.h"


typedef struct Bitset Bitset;
typedef struct Vec Vec;
typedef struct Bucket Bucket;

struct Vec {
	ulong mag;
	Pool pool;
	size_t esz;
	ulong cap;
	union {
		long long ll;
		long double ld;
		void* ptr;
	} align[];
};

struct Bucket {
	uint nstr;
	char** str;
};

enum {
	VMin = 2,
	VMag = 0xcabba9e,
	NPtr = 256,
	IBits = 12,
	IMask = (1 << IBits) - 1, // 4095, 1111 1111 1111
};

/*
pool에 할당된 크기 256개를 넘어가면
old pool 을 새로운 256개 pool 의 첫번째
위치에 넣고, 그 뒤로 새롭게 할당해 나간다.
+---+---+---+---+---+
| 0 | 1 | 2 |...|255|
+---+---+---+---+---+
|old|new|new|new|...|
+---+---+---+---+---+
*/
static void* ptr[NPtr];// 최초의 memory pool.
static void** pool = ptr;
static int nptr = 1;

uint32_t
dvm_hash(const char* s) {
	uint32_t h;

	for (h = 0; *s; ++s)
		h = *s + 17 * h;
	return h;
}

void dvm_die_(char* file, char* s, ...) {
	va_list ap;

	fprintf(stderr, "%s: dying: ", file);
	va_start(ap, s);
	vfprintf(stderr, s, ap);
	va_end(ap);
	fputc('\n', stderr);
#ifdef DVM_EMBEDDED
    dvm_trap(s);
#else
    abort();
#endif
}

// size n 만큼의 메모리 블록 1개를 생성
void* dvm_emalloc(size_t n) {
	void* p;

	p = calloc(1, n);
	if (!p)
		die("emalloc, out of memory");
	return p;
}

void* dvm_alloc(size_t n) {
	void** pp;

	if (n == 0)
		return 0;
	if (nptr >= NPtr) { // NPtr == 256
		/*
		pool에 할당된 크기 256개를 넘어가면
		old pool 을 새로운 256개 pool 의 첫번째
		위치에 넣고, 그 뒤로 새롭게 할당해 나간다.
		+---+---+---+---+---+
		| 0 | 1 | 2 |...|255|
		+---+---+---+---+---+
		|old|new|new|new|...|
		+---+---+---+---+---+
		*/
		pp = dvm_emalloc(NPtr * sizeof(void*));
		pp[0] = pool;
		pool = pp;
		nptr = 1;
	}
	return pool[nptr++] = dvm_emalloc(n);
}

// memory pool 전체 해제
void dvm_freeall() {
	void** pp;

	for (;;) {
		for (pp = &pool[1]; pp < &pool[nptr]; pp++)
			free(*pp);
		pp = pool[0];
		if (!pp)
			break;
		free(pool);
		pool = pp;
		nptr = NPtr;
	}
	nptr = 1;
}

/*
* 메모리 할당 정보 Vec 을 가진 메모리 블록을 할당
* len : 할당 길이
* esz : unit size
* ex) 1byte 문자열을 할당한다고 하면
*  vnew(strlen("hello"), 1, PFn);
*/
void* dvm_vnew(ulong len, size_t esz, Pool pool) {
	void* (*f)(size_t);
	ulong cap;
	Vec* v;

	/*
	* vnew() 를 통해 다음과 같은 형식으로
	* 메모리가 할당된다.
	+---+-----------+
	|Vec| cap * esz |
	+---+-----------+
		^ 여기 위치를 반환
	*/

	// cap : len 보다 큰 최소의 2승수 값
	for (cap = VMin; cap < len; cap *= 2)
		;
	f = pool == PHeap ? dvm_emalloc : dvm_alloc;
	v = f(cap * esz + sizeof(Vec));
	v->mag = VMag;
	v->cap = cap; // 2 <= cap <= 2^n
	v->esz = esz;
	v->pool = pool;
	return v + 1;
}

void dvm_vfree(void* p) {
	Vec* v;

	v = (Vec*)p - 1;
	assert(v->mag == VMag);
	if (v->pool == PHeap) {
		v->mag = 0;
		free(v);
	}
}

// vnew 로 할당한 객체를 len 만큼 확장. realloc 과 비슷
void dvm_vgrow(void* vp, ulong len) {
	Vec* v;
	void* v1;

	v = *(Vec**)vp - 1;
	assert(v + 1 && v->mag == VMag);
	if (v->cap >= len)
		return;
	v1 = dvm_vnew(len, v->esz, v->pool);
	memcpy(v1, v + 1, v->cap * v->esz);
	dvm_vfree(v + 1);
	*(Vec**)vp = v1;
}

void
dvm_strf(char str[NString], char* s, ...) {
	va_list ap;

	va_start(ap, s);
	vsnprintf(str, NString, s, ap);
	va_end(ap);
}

/* 환형큐(circular queue) 구현 ============================== */
void cque_init(cqueue* cq) {
	memset(cq->items, 0, sizeof(cq->items));
	cq->front = -1;
	cq->rear = -1;
}

int cque_is_full(cqueue* cq) {
	return (cq->front == (cq->rear + 1) % CQUEUE_SIZE);
}

int cque_is_empty(cqueue* cq) {
	return (cq->front == -1);
}

void cque_enqueue(cqueue* cq, int element) {
	if (cque_is_full(cq)) {
		if (verbose)
			printf("\n Queue is full!!");
	}
	else {
		if (cq->front == -1) 
			cq->front = 0;
		cq->rear = (cq->rear + 1) % CQUEUE_SIZE;
		cq->items[cq->rear] = element;
		if (verbose)
			printf("\n Inserted -> %d", element);
	}
}

int cque_dequeue(cqueue* cq) {
	int element;
	if (cque_is_empty(cq)) {
		if (verbose)
			printf("\n Queue is empty !!");
		return (-1);
	}
	else {
		element = cq->items[cq->front];
		if (cq->front == cq->rear) {
			cq->front = -1;
			cq->rear = -1;
		}
		else {
			cq->front = (cq->front + 1) % CQUEUE_SIZE;
		}
		if (verbose)
			printf("\n Deleted element -> %d \n", element);
		return (element);
	}
}

void cque_display(cqueue* cq) {
	int i;
	if (cque_is_empty(cq))
		printf(" \n Empty Queue\n");
	else {
		printf("\n Front -> %d ", cq->front);
		printf("\n Items -> ");
		for (i = cq->front; i != cq->rear; i = (i + 1) % CQUEUE_SIZE) {
			printf("%d ", cq->items[i]);
		}
		printf("%d ", cq->items[i]);
		printf("\n Rear -> %d \n", cq->rear);
	}
}


/* 꽉찬 배열 (dense array) 구현 ============================== */
void darray_init(darray* da) {
	memset(da->items, 0, sizeof(da->items));
	da->size = 0;
}

int darray_empty(darray* da) {
	return (da->size == 0);
}

void darray_push_back(darray* da, int element) {
	da->items[da->size++] = element;
	if (da->size > DENSE_ARRAY - 1)
		assert(0 && "dense array is full!");
}

void darray_remove(darray* da, int element) {
	for (int i = 0; i < da->size; i++)
	{
		if (da->items[i] == element) {
			da->items[i] = 0;
			da->items[i] = da->items[da->size-1];
			da->size--;
			break;
		}
	}
}

/* 단순 스택 인터페이스 ============================ */
void istack_init(istack* is) {
	is->top = -1;
}

int istack_is_empty(istack* is) {
	return is->top == -1;
}

int istack_is_full(istack* is) {
	return is->top == INT_STACK - 1;
}

void istack_push(istack* is, int value) {
	if (istack_is_full(is)) {
		printf("stack overflow\n");
		return;
	}
	is->items[++is->top] = value;
}

void istack_pop(istack* is)
{
	if (!istack_is_empty(is))
		--is->top;
}

int istack_top(istack* is) {
	if (istack_is_empty(is)) {
		printf("stack is empty.");
#ifdef DVM_EMBEDDED
        dvm_trap("empty stack");
#else
        exit(1);
#endif
	}
	return is->items[is->top];
}

/* 텍스트 조작 함수들 ============================== */

// TODO : 특수 문자는 허용하도록 수정 요망.
// ex ) " : 삭제, \" : 허용
void dvm_replace_char(char* str, char f, char t) {
	char* start = str;
	char* end = start + strlen(str) - 1;

	while (*start) {
		if (*start == f)
			*start = t;
		start++;
	}
}

// "hello" 처럼 양 끝단의 " 마크를 삭제하고 hello 로 변경
void dvm_trim_double_quote(char* str) {
	int length = strlen(str);
	if (length == 0)
		return;

	memmove(str, str + 1, length);
	str[length - 2] = '\0'; // 새로운 끝 문자 설정
}

void dvm_convert_strnr_to_nr(char* str) {
	char buf[512];
	memset(buf, 0, sizeof buf);
	char* buf_start = buf;
	char* start = str;
	while (*start) {
		if (*start == '\\' && *(start + 1) == 'n') {
			start++;
			*start = '\n';
		}
		else if (*start == '\\' && *(start + 1) == 'r') {
			start++;
			*start = '\r';
		}

		*buf_start = *start;
		start++;
		buf_start++;
	}

	strcpy(str, buf);
}

char* dvm_trim(char* str) {
	char* start = str;
	char* end = start + strlen(str) - 1;

	while (*start && *start == ' ')
		start++;

	while (end > start && *end == ' ')
		end--;

	*(end + 1) = '\0';

	return start;
}


