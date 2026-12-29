# SSE-free rebuild + Win32 UI integration — report

Date: 2026-12-26
Author: /root/sse_app_rebuild

## Result

/workspace/build-win95 now builds **all** Ladybird targets with the no-SSE toolchain,
including the new Win32/GDI browser UI:

    bin/Ladybird.exe        (138 MB, target `ladybird`, UI/Win32)
    bin/WebContent.exe  bin/ImageDecoder.exe  bin/RequestServer.exe  bin/WebWorker.exe
    bin/WebDriver.exe   bin/js.exe  bin/wasm.exe  bin/xml.exe  bin/dns.exe  bin/image.exe
    lib/liblagom-*.a (33 static archives)  + share/Lagom resources

`ninja -C /workspace/build-win95` → "no work to do".

## Toolchain flags (/workspace/port/toolchain-i686-win95.cmake)

    -march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387
    (plus the existing -mno-ms-bitfields, -D_WIN32_WINNT=0x0400, -DWINVER=0x0400,
     -D_GLIBCXX_USE_CXX11_ABI=0, -I/workspace/port/win95-includes)

both C and C++.  build-win95 CMakeCache CMAKE_C_FLAGS / CMAKE_CXX_FLAGS were updated the
same way and the tree was rebuilt from scratch (2984 steps).

## Software f16 (AK)

GCC i386 refuses `_Float16` without SSE2 ("SSE register return with SSE2 disabled").
`AK/Types.h` now keeps `using f16 = _Float16` only when `__SSE2__` is available on i386
(true on x86-64/aarch64 etc., so other platforms are unchanged) and otherwise defines a
small software IEEE 754 binary16 class `f16`:

- stores the raw 16 bits (`sizeof(f16) == 2`), trivially copyable
- `f16(double|float)` = round-to-nearest-even (bit manipulation, no float instructions)
- `to_double()`, `to_float()`, explicit `operator double/float`
- `f16::from_bits(u16)`, `bits()`

Verified against native `_Float16` on the host: all 65536 bit patterns for to_double and
208k double→f16 conversions (ties, subnormals, overflow, NaN/inf, boundaries) match
bit-for-bit (test scratch: /tmp/f16chk).

Supporting changes:
- `AK/NumericLimits.h`: NumericLimits<f16> uses `f16(65504.0)` etc. + digits() = 11 (no
  `__FLT16_*` literals, which are float16-typed and unusable without SSE2).
- `Libraries/LibJS/Runtime/ArrayBuffer.h`: `raw_bytes_to_numeric` / `numeric_to_raw_bytes`
  rewritten as if-constexpr else-if chains. The old code relied on compiler type-checking
  the integral fall-through for `_Float16` (implicit float conversions); with a class f16
  the dead integral branch (assigning u16 to f16, static_asserts) no longer compiles.

## Static libxml2 / nghttp2 linkage fixes

After the deps rebuild swapped libxml2 and nghttp2 from DLL import libs to static .a:

- LibXML/LibWeb: `LIBXML_STATIC` compile definition for the two TUs that include libxml
  headers (LibXML/Parser/Parser.cpp, LibWeb/XPath/XPath.cpp) when LIBXML2_LIBRARY is a
  .a; fixes 28 `_imp__xml*` undefined refs.
- LibXML/CMakeLists.txt: link `ZLIB::ZLIB` (static libxml2 was built with zlib: gzread,
  gzclose, gzdirect, gzwrite, gzdopen) — fixes bin/xml.exe link.
- libcurl.a (deps) referenced `_imp__nghttp2_*` because curl's build lacked
  `-DNGHTTP2_STATICLIB`. Rebuilt /workspace/build-i686/curl with that flag in
  CMAKE_C_FLAGS and reinstalled (libcurl.pc unchanged, 0 __imp__ refs; still 0 SSE).

## Win32 UI port integrated

`port/ui-win32/integrate-into-snapshot.sh` applied to /workspace/src/ladybird-prerust:
- new `UI/Win32/` (15 files: Application, BrowserWindow, Tab, TabStrip, WebContentView,
  Win32Menu, StringUtils, main, Win32.h, Commands.h, CMakeLists.txt)
- UI/CMakeLists.txt: `elseif (WIN32) add_subdirectory(Win32)`

Built clean: all 8 .cpp compile with the no-SSE flags and link into bin/Ladybird.exe.
The binary dir tree also has share/Lagom/{themes,ladybird,icons,fonts} for deployment.

## SSE audit

`port/check-sse.py` over all 33 static liblagom-*.a archives and the 4 service archives: 0 XMM/YMM/MMX.
Only 5 hits total, all `pause` (F3 90):
- LibJS/Runtime/AtomicsObject.cpp.obj (4) and LibMedia/.../PlaybackStreamWasapi.cpp.obj (1)
F3 90 is REP NOP on pre-SSE2 CPUs (becomes PAUSE on P4+), harmless on Win95.

## Commits (branch win95-port)

    2258215731  win95: build SSE-free (software f16, static libxml2 linkage)
    0c2d20984b  win95: add Win32/GDI UI port (UI/Win32)

## Still open (next steps, not done here)

- Ladybird.exe and the helper exes are linked with the default MinGW runtime: they still
  import msvcrt.dll, libstdc++-6.dll, libgcc_s_dw2-1.dll, libwinpthread-1.dll,
  libssp-0.dll, ws2_32.dll, crypt32, avrt, plus Win2000+/XP kernel32 APIs
  (SRW locks, ConditionVariable, FindFirstFileExW, locale *Ex, ...), ole32 CoInitializeEx.
  port/RUNTIME-LINK-i686.md describes the static-MSVCrt40/shimmmed link; it has not
  been applied to the GUI binaries yet (js.exe was the proof of concept).
- Also still per RUNTIME-LINK-i686.md: WebContent main CoInitializeEx, WSADuplicateSocketW
  (IPC socket passing impossible on Winsock 1.1), libcurl/libssl ws2_32-only
  WSAEventSelect/WSAIoctl imports, OpenSSL/dav1d SRWLock/ConditionVariable imports.

