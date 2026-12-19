#include "dvm.h"

//#include <stdlib.h>
//#include <string.h>

//#include "tvm_htab.h"

#define HTAB_LOAD_FACTOR 0.7

// hash table 생성
dvm_htab_ctx* dvm_htab_create()
{
	// hash table context 생성 
	dvm_htab_ctx *htab = (dvm_htab_ctx *)calloc(1, sizeof(dvm_htab_ctx));
	if (!htab)
		return 0;

	// hash table 의 bucket 생성
	htab->size = HTAB_SIZE;
	htab->nodes = (dvm_htab_node **)calloc(htab->size, sizeof(dvm_htab_node *));
	htab->num_nodes = 0;
	return htab;
}

void dvm_htab_destroy(dvm_htab_ctx *htab)
{
	dvm_htab_node *node, *next;

	for (int i = 0; i < htab->size; i++) {
		node = htab->nodes[i];
		while (node) {
			next = node->next;
			if (node->valptr)
				free(node->valptr);
			free(node->key);
			free(node);
			node = next;
		}
	}

	free(htab->nodes);
	free(htab);
}

static inline unsigned int htab_hash(const char *k, const unsigned int size)
{
	unsigned int hash = 1;
	char *c; 

	for (c = (char *)k; *c; c++)
		hash += (hash << ((unsigned char)*c & 31)) - *c;

	return hash % size;
}

static void htab_rehash(dvm_htab_ctx *orig, unsigned int size)
{
	/* Operand bases point directly into nodes via dvm_htab_find_ptr.
	 * Relink existing nodes so both resolved and forward labels stay valid.
	 */
	dvm_htab_node **buckets = calloc(size, sizeof(*buckets));
	if (!buckets)
		return;

	for (int i = 0; i < orig->size; ++i) {
		dvm_htab_node *node = orig->nodes[i];
		while (node) {
			dvm_htab_node *next = node->next;
			unsigned int bucket = htab_hash(node->key, size);
			node->next = buckets[bucket];
			buckets[bucket] = node;
			node = next;
		}
	}
	free(orig->nodes);
	orig->nodes = buckets;
	orig->size = size;
}

static dvm_htab_node *htab_add_core(dvm_htab_ctx *htab, const char *k)
{
	int hash;
	dvm_htab_node* node;
	dvm_htab_node* prev;

	/* Increase bucket count and rehash if the
	 * load factor is too high
	 */
	if ((float) ++htab->num_nodes / htab->size > HTAB_LOAD_FACTOR)
		htab_rehash(htab, htab->num_nodes * 2);

	hash = htab_hash(k, htab->size);
	node = htab->nodes[hash];
	prev = NULL;

	if (node) {
		while (node->next)
			node = node->next;

		prev = node;
	}

	/* Allocate space, and copy the key/value pair. */

	node = calloc(1, sizeof(struct dvm_htab_node));
	if (!node)
		return 0;

	node->key = (char *)calloc((strlen(k) + 1), sizeof(char));
	if (!node->key)
		return 0;

	strcpy(node->key, k);

	if (prev)
		prev->next = node;
	else
		htab->nodes[hash] = node;	/* root node */

	node->next = NULL;

	return node;
}

// htab 에 key, value 쌍을 저장.
int dvm_htab_add(dvm_htab_ctx *htab, const char *key, int value)
{
	dvm_htab_node *node = htab_add_core(htab, key);

	if (!node)
		return -1;

	node->value = value;

	return 0;
}

// hashtable 에 key, valptr 추가
int dvm_htab_add_ref(dvm_htab_ctx *htab, const char *key, const void *valptr, int len)
{
	dvm_htab_node *node = htab_add_core(htab, key);

	if (!node)
		return -1;

	node->valptr = calloc(len, sizeof(char));
	if (!node->valptr)
		return -1;

	memcpy(node->valptr, valptr, len);

	return 0;
}

static dvm_htab_node *htab_find_core(dvm_htab_ctx *htab, const char *key)
{
	int hash = htab_hash(key, htab->size);
	dvm_htab_node *node = htab->nodes[hash];

	while (node) {
		if (!strcmp(node->key, key))
			return node;

		node = node->next;
	}

	return NULL;
}

int dvm_htab_find(dvm_htab_ctx  *htab, const char *key)
{
	dvm_htab_node *node = htab_find_core(htab, key);

	if (!node)
		return -1;

	return node->value;
}

int* dvm_htab_find_ptr(dvm_htab_ctx* htab, const char* key)
{
	dvm_htab_node* node = htab_find_core(htab, key);

	if (!node)
		return 0;

	return &node->value;
}

char *dvm_htab_find_ref(dvm_htab_ctx  *htab, const char *key)
{
	dvm_htab_node *node = htab_find_core(htab, key);

	if (!node)
		return NULL;

	return node->valptr;
}
