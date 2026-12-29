#!/usr/bin/env bash
# Regenerate the Windows 95 OSR2 link-layer support files in this directory:
#   libmsvcrt.a   - import library for the Win95 OSR2 MSVCRT40.DLL, generated from
#                   MinGW's msvcrt40.def.in (with its crt-aliases.def.in aliases
#                   preprocessed in) plus _beginthreadex.
#   libmsvcrtfb.a - the C99/UCRT-era fallback implementations that MinGW normally
#                   bundles inside libmsvcrt.a (trunc, strnlen, mbrtowc, rand_s, ...).
#   *.o           - the C shims (win95crt.c, win95compat.c, wsock32shim.c).
set -euo pipefail
cd "$(dirname "$0")"

CC=${CC:-i686-w64-mingw32-gcc}
CFLAGS="-O2 -march=pentium -mno-sse -mno-sse2 -mno-mmx -mno-ms-bitfields -fno-strict-aliasing -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -Wno-attributes"

# 1. MSVCRT40 import library (aliases resolved by the C preprocessor).
$CC -E -P -x c -D__i386__ msvcrt40.def -I. > msvcrt40.pp.def
i686-w64-mingw32-dlltool -d msvcrt40.pp.def -l libmsvcrt.a

# 2. Extract MinGW's libmsvcrt fallback objects (they live in the system
#    libmsvcrt.a but are dropped when we replace it with the MSVCRT40 one).
SYSLIB=$($CC -print-file-name=libmsvcrt.a)
rm -rf fb && mkdir fb && (cd fb && i686-w64-mingw32-ar x "$SYSLIB" $(i686-w64-mingw32-ar t "$SYSLIB" | grep -E '^lib32_libmsvcrt_(common|extra)_a-'))
rm -f libmsvcrtfb.a && i686-w64-mingw32-ar rcs libmsvcrtfb.a fb/*.o && rm -rf fb

# 3. Shims (C, not C++: GCC only honours asm labels on variables in C).
$CC -c $CFLAGS win95crt.c -o win95crt.o
$CC -c $CFLAGS win95compat.c -o win95compat.o
$CC -c $CFLAGS win95sync.c -o win95sync.o
$CC -c $CFLAGS win95extra.c -o win95extra.o
$CC -c $CFLAGS win95direct.c -o win95direct.o
$CC -c $CFLAGS win95wide.c -o win95wide.o
$CC -c $CFLAGS wsock32shim.c -o wsock32shim.o

echo "win95crt: built libmsvcrt.a libmsvcrtfb.a win95crt.o win95compat.o win95sync.o win95extra.o win95direct.o win95wide.o wsock32shim.o"
