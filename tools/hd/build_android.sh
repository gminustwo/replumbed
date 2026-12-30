#!/bin/bash
# The HD maker (tools/hd/nsmb_hd.py) for the Android app: <out>/lib/arm64-v8a, which goes into the APK (tools/package/android.sh, NSMB_HD_ANDROID),
# and <out>/licenses. A Python of its own (python.org's for Android), numpy (its own wheel for Android) and Pillow and zstandard, which have none
# and are built here; all pinned, their SHA-256 checked.
#   ANDROID_NDK=<the NDK> PYTHON=<a Python with numpy, pillow and zstandard> tools/hd/build_android.sh <out>
# Windows: Git Bash; Linux; macOS. PYTHON: <work folder>/venv of tools/hd/build.sh has them. The sources are fetched once into build/hd-android-src.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=${1:?the folder to build into}
: "${ANDROID_NDK:?the NDK}" "${PYTHON:?a Python with numpy, pillow and zstandard}"
mkdir -p "$(dirname "$OUT")" build/hd-android-src
SRC=build/hd-android-src W=build/hd-android-work
rm -rf "$OUT" "$W" && mkdir -p "$W"/{python,numpy,pillow,zstandard,obj,modules}
fetch() {  # url sha256 file
    [ -f "$SRC/$3" ] || { curl -fsSL --proto '=https' -o "$SRC/$3.part" "$1" && mv "$SRC/$3.part" "$SRC/$3"; }
    if command -v sha256sum > /dev/null; then echo "$2 *$SRC/$3" | sha256sum -c --quiet; else echo "$2  $SRC/$3" | shasum -a 256 -c --quiet; fi
}
PY=https://files.pythonhosted.org/packages
fetch https://www.python.org/ftp/python/3.14.2/python-3.14.2-aarch64-linux-android.tar.gz d842ed92a662e41f8008ad2ec6b0cb36e5872c64f073f5abfce7f8279a1c761c python.tar.gz
fetch $PY/58/26/2a334a14fd138a70976ebc993f5c747d54ffa6db5590a4a86aca3bb44b06/numpy-2.6.0-cp314-cp314-android_24_arm64_v8a.whl e7ca67e18331d800bae6414d945db97617af1df4f6cc2de65ef550771cad80b8 numpy.whl
fetch $PY/5a/b0/cace85a1b0c9775a9f8f5d5423c8261c858760e2466c79b2dd184638b056/pillow-12.0.0.tar.gz 87d4f8125c9988bfbed67af47dd7a953e2fc7b0cc1e7800ec6d2080d490bb353 pillow.tar.gz
fetch $PY/fd/aa/3e0508d5a5dd96529cdc5a97011299056e14c6505b678fd58938792794b1/zstandard-0.25.0.tar.gz 7713e1179d162cf5c7906da876ec2ccb9c3a9dcbdffef0cc7f70c3667a205f0b zstandard.tar.gz
tar -xzf "$SRC/python.tar.gz" -C "$W/python" --exclude='*/lib/lib[cs]*' --exclude='*/lib/python3.14/test'   # (SSL and SQLite, whose links Windows can't make: not used)
"$PYTHON" -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' "$SRC/numpy.whl" "$W/numpy"
for p in pillow zstandard; do tar -xzf "$SRC/$p.tar.gz" -C "$W/$p" --strip-components 1; done

P=$W/python/prefix
CC=("$(ls "$ANDROID_NDK"/toolchains/llvm/prebuilt/*/bin/clang{,.exe} 2> /dev/null | tail -1)" --target=aarch64-linux-android29)
CFLAGS=(-O2 -fPIC -w "-I$P/include/python3.14" -ffile-prefix-map="$W"=.)
LDFLAGS=(-shared "-L$P/lib" -lpython3.14 -Wl,-z,max-page-size=16384 -s)
module() {  # name, folder of its objects, more for the linker
    local name=$1 from=$2; shift 2
    "${CC[@]}" "$from"/*.o "${LDFLAGS[@]}" "$@" -o "$W/modules/libhd.$name.so"
}
compile() {  # folder of the objects, then sources, "--", flags
    local to=$1 sources=() pids=(); shift
    while [ "$1" != -- ]; do sources+=("$1"); shift; done; shift
    mkdir -p "$to"
    for s in "${sources[@]}"; do
        "${CC[@]}" "${CFLAGS[@]}" "$@" -c "$s" -o "$to/$(basename "$s" .c).o" & pids+=($!)
        if [ ${#pids[@]} -ge "${JOBS:-8}" ]; then wait "${pids[0]}"; pids=("${pids[@]:1}"); fi
    done
    for p in "${pids[@]}"; do wait "$p"; done
}
I=$W/pillow/src
echo '#define PILLOW_VERSION "12.0.0"' > "$W/obj/version.h"               # (without JPEG and fonts, which the maker does not use)
compile "$W/obj/pillow" "$I"/{_imaging,decode,encode,display,map,outline,path}.c "$I"/libImaging/*.c -- -DHAVE_LIBZ -include "$W/obj/version.h" "-I$I/libImaging"
module PIL._imaging "$W/obj/pillow" -lz -lm
Z=$W/zstandard
compile "$W/obj/zstandard" "$Z/c-ext/backend_c.c" "$Z/zstd/zstd.c" -- -DZSTD_MULTITHREAD "-I$Z/c-ext" "-I$Z/zstd"
module zstandard.backend_c "$W/obj/zstandard"
"$PYTHON" tools/hd/android/files.py "$P" "$W/numpy" "$W/pillow" "$W/zstandard" "$W/modules" "$OUT"
"${CC[@]}" "${CFLAGS[@]}" tools/hd/android/main.c "-L$P/lib" -lpython3.14 '-Wl,-rpath,$ORIGIN' -Wl,-z,max-page-size=16384 -pie -s -o "$OUT/lib/arm64-v8a/libnsmb-hd.so"
rm -rf "$W"
du -sh "$OUT/lib/arm64-v8a"
