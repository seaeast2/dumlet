#include "dvm.h"

dvm_prog *dvm_prog_create()
{
	dvm_prog *p = calloc(1, sizeof(dvm_prog));
	if (!p)
		return 0;

	/*hash table 생성후 label hash table 에 설정*/
	p->data_htab = dvm_htab_create();
	//p->label_htab = dvm_htab_create();
	p->defines = dvm_htab_create();

	return p;
}

void dvm_prog_destroy(dvm_prog *p)
{
	//dvm_htab_destroy(p->label_htab);
	dvm_htab_destroy(p->data_htab);
	dvm_htab_destroy(p->defines);

	/* free constant table */
	if (p->const_tab) {
		for (int i = 0; i < p->num_const; i++)
			free(p->const_tab[i]);
		free(p->const_tab);
	}

	/* The parser allocates one operand array per instruction, except
	   for the synthetic halt it appends at the end of the program.
	   Register and constant pointers inside each array are borrowed. */
	if (p->operands) {
		for (int i = 0; i + 1 < p->num_instr; ++i)
			free(p->operands[i]);
		free(p->operands);
	}

	if (p->instr)
		free(p->instr);
	free(p);
}

