#include "all.h"

/* eliminate sub-word abi op
 * variants for targets that
 * treat char/short/... as
 * words with arbitrary high
 * bits
 * 
 * 어떤 target 은 word 이하의 크기는 모두 word 로 간주하여 처리한다.
 * 따라서 movsh, movsb 같은 byte, half word 크기의 데이터 크기를 처리하는
 * 명령어들의 크기 지정자를 떼어버리는 작업을 한다.
 * 위의 movsh, movsb => mov 로 변경 하는 작업임.
 */
void
elimsb(Fn *fn)
{
	Blk *b;
	Ins *i;

	for (b=fn->start; b; b=b->link) {
		for (i=b->ins; i<&b->ins[b->nins]; i++) { // instruction 순회
			if (isargbh(i->op))
				i->op = Oarg;
			if (isparbh(i->op))
				i->op = Opar;
		}
		if (isretbh(b->jmp.type)) // return type 이 byte, half word 일 경우 word 형으로 변경
			b->jmp.type = Jretw;
	}
}
