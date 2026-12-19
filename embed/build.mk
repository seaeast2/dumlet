# Include after vm.mk. These objects never enter the standalone player.
EMBED_FLAGS := $(DVM_FLAGS) -I$(VM)/embed -I$(VM)/dvm -DDVM_EMBEDDED -fwrapv -fPIC -fvisibility=hidden
EMBED_SRC := $(DVM_SRC) $(VM)/embed/dvm_embed.c
EMBED_HEADERS := $(wildcard $(VM)/embed/*.h $(VM)/dvm/include/*.h $(VM)/dvm/*.inc $(VM)/dvm/*.h $(VM)/dvm/allocator/*.h $(VM)/dvm_ffi/include/*.h)
