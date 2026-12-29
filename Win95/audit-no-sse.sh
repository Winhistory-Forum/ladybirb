#!/bin/bash
# Usage: audit-no-sse.sh <archive>...
# Reports any x86 SIMD instruction (MMX/SSE/AVX) in a MinGW static archive.
rc=0
for a in "$@"; do
  n=$(i686-w64-mingw32-objdump -d "$a" 2>/dev/null | grep -cE '%(x|y|z)?mm[0-9]|%mxcsr|\b(emms|femms|ldmxcsr|stmxcsr|sfence|lfence|mfence|movntq|movntdq|movntdqa|prefetchnta|prefetcht[0-2])\b' )
  printf '%8d  %s\n' "$n" "$a"
  [ "$n" != "0" ] && rc=1
done
exit $rc
