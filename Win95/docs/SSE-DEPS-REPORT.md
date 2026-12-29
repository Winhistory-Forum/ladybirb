# SSE-free i686 dependency rebuild — report (2026-12-26)

Task: rebuild the i686 deps that had been compiled with -march=pentium4 -msse2 so that no
MMX/SSE/SSE2/AVX instruction exists in any archive (Win95 never sets CR4.OSFXSR -> #UD).

Result: **all listed deps rebuilt; all 57 archives in /workspace/deps-i686/lib now contain
0 SIMD instructions** (scan: /workspace/port/audit-no-sse.sh — objdump regex for
%xmm/%ymm/%mm/%mxcsr plus emms/ldmxcsr/stmxcsr/fences/movnt*/prefetch*).

## Flags used (same as the updated CMake toolchain / meson cross files)

    CFLAGS="-march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 -mno-ms-bitfields \
            -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -I/workspace/port/win95-includes"
    CXXFLAGS="$CFLAGS -D_USE_MATH_DEFINES -D_GLIBCXX_USE_CXX11_ABI=0"

Per-lib extras: -DHWY_COMPILE_ONLY_SCALAR (highway + libjxl),
-DZ_NO_ADLER32_SIMD -DZ_NO_PCLMUL (zlib).
/workspace/port/meson-cross-i686-win95.{txt,ini} were updated in place to the same flags.

## Per-library

| lib | how | notes |
|---|---|---|
| simdutf | clean reconfigure (CMake, toolchain, posix g++) | i686 has no SIMD kernels anyway (all SIMDUTF_IMPLEMENTATION_* require x86-64); 0 SSE |
| simdjson | clean reconfigure; SIMDJSON_IMPLEMENTATION_FALLBACK=ON, WESTMERE/HASWELL/ICELAKE/ARM64/PPC64/LSX/LASX/RVV_VLS=OFF, AVX512_ALLOWED=OFF | only fallback implementation in archive; 0 SSE |
| zlib (1.4.0.1-motley) | reconfigure + -DZ_NO_ADLER32_SIMD -DZ_NO_PCLMUL | had CPUID-dispatched SSSE3 adler32 + PCLMUL crc32 compiled in regardless of -march; now adler32_simd_built() returns 0. Reinstall wrote libz.dll.a again -> moved to lib/unused-shared/, bin/libz.dll removed, libzs.a copied to libz.a (as before) |
| libtommath | in-place reconfigure | 0 SSE |
| libxml2 | wiped; BUILD_SHARED_LIBS=OFF (static), same LIBXML2_WITH_* options | see patches; removed stale libxml2.dll.a + bin/libxml2.dll; libxml-2.0.pc gains -DLIBXML_STATIC in Cflags (auto-generated for static build) |
| libpng | in-place; -DPNG_INTEL_SSE=OFF -DPNG_HARDWARE_OPTIMIZATIONS=OFF | previously PNG_INTEL_SSE_OPT=1 (SSE2 filter code); now PNG_INTEL_SSE_OPT=0 |
| libjpeg-turbo | in-place (WITH_SIMD=OFF as before) | 0 SSE |
| libwebp | in-place (WEBP_ENABLE_SIMD=OFF as before) | 0 SSE in webp/webpdecoder/webpdemux/webpmux/sharpyuv |
| dav1d | wiped meson setup (new cross file, enable_asm=false, static) | 0 SSE |
| libavif | in-place | 0 SSE; hand-written libavif-config.cmake untouched |
| freetype | in-place + -DZLIB_LIBRARY_RELEASE=/workspace/deps-i686/lib/libz.a (stale libz.dll.a cache) | 0 SSE |
| harfbuzz | wiped meson setup (same options, .ini cross file) | 0 SSE; restored edited harfbuzz-config.cmake from backup |
| woff2 | in-place | 0 SSE; restored edited libwoff2*.pc from backup |
| brotli | in-place | 0 SSE; restored edited libbrotli*.pc from backup |
| highway | in-place + -DHWY_COMPILE_ONLY_SCALAR | no AVX/SSE symbols or target strings remain; dispatch is scalar-only |
| libjxl | in-place + -DHWY_COMPILE_ONLY_SCALAR + zlib cache fix | all 3 archives 0 SSE; restored edited libjxl*.pc from backup |
| ffmpeg | wiped; reconfigured | see below |
| SDL3 | in-place (SDL_ASSEMBLY=OFF as before) | 0 SSE |
| curl | in-place + -DZLIB_LIBRARY_RELEASE=.../libz.a | 0 SSE |
| nghttp2 | in-place + -DLIBXML2_LIBRARY=.../libxml2.a | 0 SSE |
| libpsl | wiped meson setup (same options) | 0 SSE |
| ICU | not rebuilt — verified: autotools build, no -march/-msse flags, 0 SSE in libicu*/libsicu* | OK |

## ffmpeg specifics

Reconfigured with the previous option set plus:
--disable-inline-asm --disable-mmx --disable-mmxext --disable-sse --disable-sse2 --disable-sse3
--disable-ssse3 --disable-sse4 --disable-sse42 --disable-avx --disable-avx2 --disable-avx512
--disable-avx512icl --disable-amd3dnow --disable-amd3dnowext --disable-aesni --disable-fma3
--disable-fma4 --disable-xop
(configure appends -march=i686, which enables no MMX/SSE; HAVE_SSE etc. are all 0).
Result: libavcodec.a, libavformat.a, libavutil.a, libswresample.a -> 0 SSE.
Stale SSE-bearing leftovers of the old build (libavfilter.a, libswscale.a, libavdevice.a and their
.pc files) are NOT built by the current config; moved to
/workspace/port/win95-metadata-backup/removed-stale-ffmpeg/.

## Patches applied to 3rdparty sources

1. libxml2 2.16 dict.c — BCryptGenRandom is Vista+ (bcrypt.dll absent on Win95).
   For _WIN32_WINNT < 0x0600: don't include <bcrypt.h>, seed globalRngState from
   GetTickCount() + addresses (same style as its POSIX fallback).
2. libxml2 include/private/threads.h, threads.c — the Win32 thread layer used
   InitOnceExecuteOnce (Vista+) and forced _WIN32_WINNT up to 0x0600. Added
   LIBXML2_WIN9X_THREADS path for _WIN32_WINNT < 0x0600: keep the target version, replace the
   once-init with an InterlockedExchange-based state+spinlock (Win95 has InterlockedExchange but
   no InterlockedCompareExchange / InitOnce*).
3. ffmpeg 7.1.1 configure — the check_lib bcrypt probe now also requires _WIN32_WINNT >= 0x0600.
   (With _WIN32_WINNT=0x0400 it newly succeeded and made libavutil import
   BCryptOpenAlgorithmProvider/BCryptGenRandom/BCryptCloseAlgorithmProvider + -lbcrypt.)
   Earlier ffmpeg patches (libavutil/log.c, libavutil/wchar_filename.h) left untouched.

## Metadata / build-cache housekeeping

- Before rebuilding, deps-i686/lib/{pkgconfig,cmake} was backed up to
  /workspace/port/win95-metadata-backup/. After each reinstall the hand-edited Win95
  static-link metadata was restored from that backup:
  brotli pcs (Requires.private -> Requires), woff2 pcs (merge Requires),
  libjxl* pcs (-DJXL_STATIC_DEFINE, dropped -lstdc++), harfbuzz-config.cmake
  (freetype/icu deps + plain harfbuzz target).
  Final diff -r vs backup: pkgconfig identical except removed ffmpeg extras; cmake identical.
- Stale cached absolute paths fixed: freetype, curl, libjxl (ZLIB_LIBRARY_RELEASE -> libz.a),
  nghttp2 (LIBXML2_LIBRARY -> libxml2.a).
- build-win95 was reconfigured by the orchestrator at 22:35 and links libxml2.a.

## Win95-unsafe imports still referenced (not SSE; pre-existing, for the import audit)

- libdav1d.a: InitializeSRWLock, AcquireSRWLockExclusive, ReleaseSRWLockExclusive,
  InitializeConditionVariable, SleepConditionVariableSRW, WakeConditionVariable,
  WakeAllConditionVariable, InitOnceBeginInitialize, InitOnceComplete, GetThreadGroupAffinity
  — dav1d's src/thread.h + src/win32/thread.c emulate pthreads with Vista+ APIs on any
  _WIN32. Needs dav1d to use winpthreads (our GCC is posix-threaded) or a
  CRITICAL_SECTION/Event shim.
- libcrypto.a (OpenSSL): InitializeSRWLock, Acquire/ReleaseSRWLock{Exclusive,Shared},
  Initialize/Sleep/Wake ConditionVariable.
- libcurl.a: WSAEventSelect, WSACreateEvent, WSAEnumNetworkEvents, WSAWaitForMultipleEvents,
  WSASetEvent, WSAResetEvent, WSACloseEvent, WSAIoctl (Winsock 2; not in wsock32 1.1 exports
  and not in port/win95crt/wsock32shim.c).
- libssl.a: WSAIoctl, WSASocketA.
- ICU locale APIs (GetLocaleInfoEx etc.) are already shimmed by port/win95crt/win95compat.c.
