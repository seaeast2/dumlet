/* Included by dvm_memory.c. No host pointers or table entries are stored in
 * guest objects. The word at -8 is a one-based index in this VM only. */
typedef struct {
    char kind;
    char* name;
    int parent, count;
    int* interfaces;
} runtime_type;

struct dvm_types {
    int count;
    runtime_type* rows;
    unsigned char* seen;
    int* pending;
};

static void reflection_error(const char* reason)
{
    fprintf(stderr, "DVM reflection error: %s\n", reason);
#ifdef DVM_EMBEDDED
    dvm_trap(reason);
#else
    exit(73);
#endif
}

static void* type_storage(size_t count, size_t size)
{
    void* p = calloc(count, size);
    if (!p) reflection_error("type table allocation failed");
    return p;
}

static void destroy_types(struct dvm_types* table)
{
    if (!table) return;
    for (int i = 1; i <= table->count; ++i) {
        free(table->rows[i].interfaces);
        free(table->rows[i].name);
    }
    free(table->rows);
    free(table->seen);
    free(table->pending);
    free(table);
}

static int type_number(const char** cursor, const char* end, char separator)
{
    const char* p = *cursor;
    if (p == end || *p < '0' || *p > '9') reflection_error("expected unsigned integer");
    int value = 0;
    while (p < end && *p >= '0' && *p <= '9') {
        int digit = *p++ - '0';
        if (value > (INT32_MAX - digit) / 10) reflection_error("integer overflow");
        value = 10 * value + digit;
    }
    if (p == end || *p != separator) reflection_error("invalid separator");
    *cursor = p + 1;
    return value;
}

/* .reflection version count byteLength LF
 * id kind parent interfaceCount [interfaceId ...] name LF
 * The compiler emits all dependencies first. Requiring backward edges also
 * rejects cycles without recursing on untrusted input. */
void dvm_load_types(dvm_mem* m, char* source, int* length)
{
    // Preserve the ABI marker for the normal lexer.
    const char arc[] = "!arc_v2\n";
    if (!strncmp(source, arc, sizeof(arc) - 1)) source += sizeof(arc) - 1;
    const char prefix[] = ".reflection ";
    if (strncmp(source, prefix, sizeof(prefix) - 1)) return;
    const char* p = source + sizeof(prefix) - 1;
    const char* end = source + strlen(source);
    if (m->types || type_number(&p, end, ' ') != 1) reflection_error("unsupported type table version");
    int count = type_number(&p, end, ' ');
    int bytes = type_number(&p, end, '\n');
    if (!count || count > 65535 || bytes > end - p || count > bytes / 10)
        reflection_error("invalid type table length");
    const char* limit = p + bytes;
    struct dvm_types* table = m->types = type_storage(1, sizeof(*table));
    table->count = count;
    table->rows = type_storage(count + 1, sizeof(runtime_type));
    table->seen = type_storage(count + 1, 1);
    table->pending = type_storage(count + 1, sizeof(int));
    for (int i = 1; i <= count; ++i) {
        runtime_type* row = &table->rows[i];
        if (type_number(&p, limit, ' ') != i) reflection_error("invalid or duplicate type ID");
        if (limit - p < 2 || !strchr("opcia", *p) || p[1] != ' ') reflection_error("invalid type kind");
        row->kind = *p;
        p += 2;
        row->parent = type_number(&p, limit, ' ');
        if (row->kind == 'o' || row->kind == 'p') {
            if (row->parent) reflection_error("unexpected parent");
        } else if (!row->parent || row->parent >= i ||
                   !strchr("oc", table->rows[row->parent].kind)) {
            reflection_error("invalid or cyclic parent");
        }
        row->count = type_number(&p, limit, ' ');
        if (row->count > count || (row->count && !strchr("ci", row->kind)))
            reflection_error("invalid interface count");
        if (row->count) row->interfaces = type_storage(row->count, sizeof(int));
        for (int j = 0; j < row->count; ++j) {
            int id = type_number(&p, limit, ' ');
            if (!id || id >= i || table->rows[id].kind != 'i')
                reflection_error("invalid or cyclic interface");
            row->interfaces[j] = id;
        }
        const char* newline = memchr(p, '\n', limit - p);
        if (!newline || newline == p || dvm_utf8_count(p, newline - p) < 0)
            reflection_error("invalid type name");
        row->name = type_storage(newline - p + 1, 1);
        memcpy(row->name, p, newline - p);
        p = newline + 1;
    }
    if (p != limit || p == end || !strncmp(p, prefix, sizeof(prefix) - 1))
        reflection_error("invalid type table length");
    *length -= (int)(p - source);
    memmove(source, p, end - p + 1);
}

static runtime_type* lookup_type(dvm_mem* m, int id)
{
    if (!m->types || id <= 0 || id > m->types->count) reflection_error("unknown type ID");
    return &m->types->rows[id];
}

static int32_t* type_slot(dvm_mem* m, int addr)
{
    arc_block* block = live_block(m, addr);
    return (int32_t*)((char*)m->mem_space + block->offset - 2 * ADDR_SIZE);
}

void dvm_set_type(dvm_mem* m, int addr, int id)
{
    char kind = lookup_type(m, id)->kind;
    if (kind != 'c' && kind != 'a') reflection_error("invalid allocation type");
    *type_slot(m, addr) = id;
}

int dvm_actual_type(dvm_mem* m, int addr, int site)
{
    if (!addr) {
        fprintf(stderr, "%s: ", dvm_string_data(m, site));
        reflection_error("GetType on null");
    }
    int id = *type_slot(m, addr);
    lookup_type(m, id);
    return id;
}

int dvm_type_name(dvm_mem* m, int id)
{
    const char* name = lookup_type(m, id)->name;
    return dvm_string_copy(m, name, strlen(name));
}

static void enqueue_type(struct dvm_types* t, int* n, int id)
{
    if (id && !t->seen[id]) {
        t->seen[id] = 1;
        t->pending[(*n)++] = id;
    }
}

int dvm_is_type(dvm_mem* m, int addr, int target)
{
    lookup_type(m, target);
    if (!addr) return 0;
    int id = dvm_actual_type(m, addr, 0);
    if (id == target) return 1;
    if (id < target) return 0;
    struct dvm_types* t = m->types;
    int n = 0;
    enqueue_type(t, &n, id);
    for (int i = 0; i < n && !t->seen[target]; ++i) {
        runtime_type* row = &t->rows[t->pending[i]];
        enqueue_type(t, &n, row->parent);
        for (int j = 0; j < row->count; ++j) enqueue_type(t, &n, row->interfaces[j]);
    }
    int found = t->seen[target];
    while (n) t->seen[t->pending[--n]] = 0;
    return found;
}
