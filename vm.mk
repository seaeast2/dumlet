VM ?= .
DVM_SRC := $(filter-out $(VM)/dvm/dvmi.c,$(wildcard $(VM)/dvm/*.c)) $(VM)/dvm/allocator/fb_allocator.c $(VM)/dvm/allocator/x_allocator.c $(VM)/dvm/allocator/fault_linux.c $(VM)/dvm_ffi/dvm_external_ffi.c
DVM_FLAGS := -std=gnu99 -D_GNU_SOURCE -fno-strict-aliasing -I$(VM)/dvm/include -I$(VM)/dvm/allocator -I$(VM)/dvm_ffi/include
