#!/usr/bin/env bash
# Build reVC as an installed PS5 title folder (eboot.bin + sce_sys), launched
# from the home screen through ShadowMountPlus. Unlike the elfldr payload, a
# title gets GPU memory, which OpenGL needs.
#
#   PS5_PAYLOAD_SDK      pacbrew bundle (SDK + SDL2/OpenAL/mpg123), default ~/ps5-payload-sdk
#   PS5_NATIVE_APP       checkout of BlackBearRevived/ps5-native-app-boilerplate after `make deps`
#   PS5_OPENGL_SDK       extracted ps5-opengl-sdk-<version> release directory
#   LLVM_CONFIG          llvm-config of LLVM 18
#
# Output: build-ps5-title/app/dist/PPSA97300 (no game data: install.ps1 moves
# your Vice City files from /data/reVC into the installed folder).
set -euo pipefail
cd "$(dirname "$0")/../.."
root=$PWD
export PS5_PAYLOAD_SDK="${PS5_PAYLOAD_SDK:-$HOME/ps5-payload-sdk}"
: "${PS5_NATIVE_APP:?set PS5_NATIVE_APP to the native-app boilerplate checkout}"
: "${PS5_OPENGL_SDK:?set PS5_OPENGL_SDK to the extracted ps5-opengl SDK}"
: "${LLVM_CONFIG:?set LLVM_CONFIG to the llvm-config of LLVM 18}"
gl="$PS5_OPENGL_SDK/sdk"
test -f "$gl/include/EGL/egl.h"
test -x "$PS5_NATIVE_APP/.deps/native/ps5-payload-sdk/bin/prospero-lld"

# 1. reVC and librw as static libraries, librw drawing through the SDK's EGL.
if ! git -C vendor/librw apply --reverse --check "$root/scripts/ps5/librw-ps5-egl.patch" 2>/dev/null; then
    git -C vendor/librw apply "$root/scripts/ps5/librw-ps5-egl.patch"
fi
"$PS5_PAYLOAD_SDK/bin/prospero-cmake" -S . -B build-ps5-title -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE:-Release}" -DCMAKE_VERBOSE_MAKEFILE=OFF \
    -DREVC_PS5_TITLE=ON -DPS5_OPENGL_PREFIX="$gl"
cmake --build build-ps5-title -j"$(getconf _NPROCESSORS_ONLN)"
revc_lib=$(find build-ps5-title/src -name 'libreVC.a' | head -1)
librw_lib=$(find build-ps5-title/vendor -name 'librw.a' -o -name 'liblibrw.a' | head -1)
echo "reVC: $revc_lib  librw: $librw_lib"
test -s "$revc_lib"
test -s "$librw_lib"

# 2. A staging copy of the boilerplate holding only reVC's glue sources.
stage="$root/build-ps5-title/app"
rm -rf "$stage"
mkdir -p "$stage/.deps" "$stage/src" "$stage/vendor"
cp "$PS5_NATIVE_APP/Makefile" "$stage/"
for d in assets runtime sce_sys tooling tools; do
    mkdir -p "$stage/$d"
    cp -a "$PS5_NATIVE_APP/$d/." "$stage/$d/"
done
cp -a "$PS5_NATIVE_APP/.deps/native" "$stage/.deps/native"
sdk="$stage/.deps/native/ps5-payload-sdk"
# The SDK's AGC import stubs (the GPU command interface the GL runtime uses)
cp "$gl/lib/libSceAgc.so" "$gl/lib/libSceAgcDriver.so" "$sdk/target/lib/"

cp "$PS5_OPENGL_SDK/native-app/app_heap.c" "$stage/src/app_heap.c"
cp scripts/ps5/title/revc_title.c scripts/ps5/title/revc_locale.c scripts/ps5/title/revc_sysstubs.c scripts/ps5/title/revc_cwd.c scripts/ps5/title/revc_libcextra.c scripts/ps5/title/revc_fastcalls.c "$stage/src/"
cp scripts/ps5/title/param.json "$stage/sce_sys/param.json"
cp "$stage/tooling/native/ps5-pie.ld" "$stage/tooling/native/ps5-pie-base.ld"
cp scripts/ps5/title/ps5-pie.ld "$stage/tooling/native/ps5-pie.ld"

# libc++/libunwind name pthread as a dependent library: let lld search the
# SDK's import stubs. Give the libc heap 256 MiB like the Quake II port
# (malloc itself is served by app_heap.c).
grep -Fq '"$sdk_root/bin/prospero-lld" -T' "$stage/tools/build.sh"
sed -i 's@"\$sdk_root/bin/prospero-lld" -T@"\$sdk_root/bin/prospero-lld" -L"\$sdk_root/target/lib" -T@' "$stage/tools/build.sh"
heap_default='write_u64(result.data, result.heap_size, std::numeric_limits<std::uint64_t>::max());'
grep -Fq "$heap_default" "$stage/tooling/native/sce_module_writer.cpp"
sed -i "s/$heap_default/write_u64(result.data, result.heap_size, 0x10000000ULL);/" \
    "$stage/tooling/native/sce_module_writer.cpp"

# 3. Everything reVC links against, as one group so the order doesn't matter.
hb="$PS5_PAYLOAD_SDK/target/user/homebrew/lib"
crt="$(clang-18 --print-resource-dir)/lib/linux/libclang_rt.builtins-x86_64.a"
{
    printf 'SEARCH_DIR("%s")\n' "$sdk/target/lib"
    printf 'EXTERN(ps5_agc_gate2_run)\n'
    printf 'GROUP (\n'
    for a in "$root/$revc_lib" "$root/$librw_lib" \
             "$hb/libopenal.a" "$hb/libmpg123.a" "$hb/libSDL2.a" "$hb/libiconv.a" "$hb/libcharset.a" \
             "$gl/lib/libPS5OpenGL.a" \
             "$PS5_PAYLOAD_SDK/target/lib/libunwind.a" \
             "$PS5_PAYLOAD_SDK/target/lib/libc++abi.a" \
             "$PS5_PAYLOAD_SDK/target/lib/libc++.a" \
             "$crt"; do
        test -s "$a" || { echo "missing $a" >&2; exit 2; }
        printf '  "%s"\n' "$a"
    done
    printf ')\n'
} > "$stage/vendor/librevc_group.a"

cat > "$stage/.env" <<EOF
APP_STATIC_ARCHIVES=vendor/librevc_group.a
APP_WRAP_SYMBOLS=malloc calloc realloc free posix_memalign malloc_usable_size chdir getcwd realpath open fopen freopen stat lstat access opendir readdir closedir mkdir rmdir unlink remove rename clock_gettime __emutls_get_address sceAgcGetRegisterDefaults
USE_CCACHE=0
EOF

# its runtime download (libc.prx) sometimes fails its checksum: retry
for i in 1 2 3 4; do make -C "$stage" --no-print-directory app && break; [ $i = 4 ] && exit 1; sleep $((i * 15)); done
needed=$(llvm-readelf-18 -d "$stage/build/llvm-pie.elf" | grep NEEDED || true)
echo "$needed"
if echo "$needed" | grep -E 'libkernel_sys|libSceKeyboard|libSceImeDialog'; then
    echo "the title imports from a module a game can't load" >&2
    exit 3
fi
echo "Built title folder: $stage/dist/PPSA97300"
