#!/usr/bin/env bash
# Run from any directory. Build Dumlet first if your RapidJSON path is custom.
set -euo pipefail
cd "$(dirname "$0")/../.."
out=out/halo
mkdir -p "$out"
sdk="$PWD/out/async-tools/sysroot/usr"
includes=()
if [[ -d "$sdk" ]]; then
    export PATH="$sdk/bin:$PATH"
    includes+=("-I$sdk/include")
    if [[ -d "$sdk/share/vulkan/explicit_layer.d" ]]; then
        export VK_LAYER_PATH="${VK_LAYER_PATH:-$sdk/share/vulkan/explicit_layer.d}"
        export LD_LIBRARY_PATH="$sdk/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    fi
fi

make -s -j4 out/dumletc >&2
out/dumletc --backend=spirv --verify-ir -o "$out/tidal_halo.spv" samples/spirv/tidal_halo.dum >&2
"${CC:-cc}" -std=c11 -O2 -Wall -Wextra "${includes[@]}" samples/spirv/viewer.c \
    -o "$out/viewer" -l:libvulkan.so.1 -lX11
exec "$out/viewer" "$out/tidal_halo.spv" "$out/tidal_halo.layout.json" "$@"
