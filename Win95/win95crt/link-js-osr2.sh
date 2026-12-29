#!/usr/bin/env bash
# Re-link Ladybird's js.exe from the existing build-win95 objects as a
# Windows 95 OSR2 (MSVCRT40) build, without touching /workspace/build-win95.
# Usage: link-js-osr2.sh [output.exe]
#
# NOTE: the objects in build-win95 were compiled with -march=pentium4 -msse2;
# they cannot run on Windows 95 (SSE raises #UD there).  This script only proves
# the link layer (static runtime + MSVCRT40 + Win95 shims + import audit).
set -euo pipefail
OUT=${1:-/tmp/js_osr2.exe}
CRT=/workspace/port/win95crt
B=/workspace/build-win95
CXX=/usr/bin/i686-w64-mingw32-g++-posix

cd "$CRT"
./build.sh

cd "$B"
$CXX -fuse-ld=lld -static -static-libgcc -static-libstdc++ -L"$CRT" \
  Lagom/Utilities/CMakeFiles/js.dir/js.cpp.obj \
  "$CRT/win95crt.o" "$CRT/win95compat.o" "$CRT/wsock32shim.o" \
  -o "$OUT" \
  -Wl,--start-group \
  -lcrypt32 -ladvapi32 \
  lib/liblagom-ak.a lib/liblagom-core.a lib/liblagom-crypto.a lib/liblagom-js.a lib/liblagom-unicode.a \
  lib/liblagom-main.a lib/liblagom-textcodec.a lib/liblagom-gc.a lib/liblagom-crypto.a \
  /workspace/deps-i686/lib/libtommath.a /workspace/deps-i686/lib/libcrypto.a \
  lib/liblagom-core.a lib/liblagom-url.a lib/liblagom-textcodec.a -lntdll \
  /workspace/deps-i686/lib/libsimdjson.a lib/liblagom-filesystem.a lib/liblagom-coreminimal.a \
  lib/liblagom-regex.a lib/liblagom-unicode.a \
  /workspace/deps-i686/lib/libicui18n.a /workspace/deps-i686/lib/libicuuc.a /workspace/deps-i686/lib/libicudata.a \
  lib/liblagom-syntax.a -latomic lib/liblagom-ak.a \
  -lcrypt32 -ladvapi32 \
  /workspace/deps-i686/lib/libsimdutf.a /workspace/deps-i686/lib/libmman.a \
  -lmsvcrtfb -lstdc++ -lmingwex -lmingw32 -lgcc -lgcc_eh -lmsvcrt -lpthread \
  -Wl,--end-group \
  -lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lcrypt32

echo "built $OUT"
