#pragma once
#include "dvm.h"

/* Reserved internal FFI operations. Keep 32..54 for the engine. */
#define DVM_TEXT_OPS(X) \
    X(ds_take) X(ds_mark) X(ds_drain) X(ds_hold) X(ds_retain) X(ds_release) X(ds_store) \
    X(ds_concat) X(ds_equal) X(ds_bytes) X(ds_length) X(ds_empty) X(ds_sub) X(ds_at) \
    X(ds_index) X(ds_contains) X(ds_starts) X(ds_ends) X(ds_replace) X(ds_trim) \
    X(ds_int) X(ds_bool) X(ds_float) X(ds_identity) \
    X(ds_builder) X(ds_append) X(ds_reserve) X(ds_clear) X(ds_snapshot) X(ds_dispose) \
    X(ds_box_keep) X(ds_box_drop) X(ds_error)

#define DVM_TEXT_ID(op) op,
enum dvm_text_op { DVM_TEXT_OPS(DVM_TEXT_ID) ds_count };
#undef DVM_TEXT_ID

void dvm_text_execute(dvm_mem* m, enum dvm_text_op op);
void dvm_text_literal(dvm_mem* m, int offset, int limit);
