# Ladybird → Windows 95 port: status (2026-12-26)

> **UPDATE (2026-12-27): the port works.** This file captures the mid-project status (core build
> complete). For the final state — Ladybird running in the Windows 95 OSR2 VM — see
> [`STATE-win95.md`](STATE-win95.md) and `screenshots-win95/`.


Branch: `win95-port` in `/workspace/src/ladybird-prerust` (base `ebda8fcf`, the 2026-02-19
pre-Rust snapshot), commit `ec36e208a8`.

## What builds now

i686-w64-mingw32 (GCC 16, posix-threaded) CMake cross build with `ENABLE_GUI_TARGETS=OFF`:

```
[523/523] built: AK, LibCore, LibCrypto, LibGC, LibJS, LibWasm, LibRegex, LibURL, LibUnicode,
LibHTTP, LibTLS, LibTextCodec, LibThreading, LibDatabase, LibCompress, LibDiff, LibFileSystem,
LibIDL, LibMain, LibSyntax, LibXML, ... 
bin/js.exe  bin/wasm.exe  bin/dns.exe  bin/xml.exe   (in /workspace/build-win95/bin)
```

This is the whole non-graphical engine core (including the JavaScript and WebAssembly engines)
compiled for 32-bit Windows 95 target headers.

## Not yet there (the rest of "full working Ladybird")

1. **Graphics stack** — `ENABLE_GUI_TARGETS=ON` stops at `find_package`/pkg-config for
   **Skia 144** (`Meta/CMake/skia.cmake`), then needs libpng, libjpeg-turbo, libwebp, libavif,
   harfbuzz, libjxl/hwy, fontconfig, ffmpeg, SDL3, ANGLE, ... all cross-built for i686.
   (Skia + the rest are the next wall.)
2. **Services** — WebContent, RequestServer, ImageDecoder, WebDriver, WebWorker (built when GUI
   targets are on).
3. **UI** — the snapshot has Qt (needs Win10 x64; we set ENABLE_QT=OFF) and AppKit/Android only.
   A new Win32/GDI `WebView::ViewImplementation` is required for Win95 (the `ladybird95`
   prototype has the shell pieces).
4. **Runtime** — the built `js.exe` imports `msvcrt.dll`, `libstdc++-6.dll`,
   `libgcc_s_dw2-1.dll`, `libwinpthread-1.dll`, `libssp-0.dll`. Windows 95 OSR2 has no
   msvcrt.dll and those MinGW runtime DLLs are not Win95-clean. For the final exe: static
   libgcc/libstdc++/winpthreads + the MSVCRT40 relink/shim approach used by `ladybird95`
   (`docs/IMPORT_AUDIT.md`), plus runtime testing in the QEMU Win95 VM.

## What was changed (19 files, commit ec36e208a8)

| Area | Change |
|---|---|
| `AK/Platform.h` | `AK_COMPACT_EMPTY_BASES` / `NO_UNIQUE_ADDRESS` only for clang-cl; GCC gets `[[no_unique_address]]`/nothing |
| `AK/Time.h` | don't redefine `struct timeval` when MinGW's `<time.h>` already did (`_TIMEVAL_DEFINED`) |
| `AK/StackInfo.cpp` | Win95: read TEB stack bounds (`FS:[0x04]`/`FS:[0x08]`) instead of Win8 `GetCurrentThreadStackLimits` |
| `AK/Windows.h` | `SystemApi` no longer VERIFYs Win10 APIs (Nt wait packets, ProcessPrng) — pointers optional |
| `AK/Random.cpp` | Win95 fallback PRNG when `ProcessPrng` is missing |
| `AK/DemangleWindows.cpp` | load dbghelp.dll dynamically, no import; fall back to undecorated name |
| `AK/CMakeLists.txt`, `LibJS/CMakeLists.txt` | clang-cl-only link flags (`clang_rt.builtins-x86_64`, `Bcrypt`, `delayimp`, `/DELAYLOAD`) only for MSVC-ABI compilers |
| `LibCore/EventLoopImplementationWindows.*` | **new Win95 event loop**: Winsock `select()` over notifiers, loopback socketpair wake(), MonotonicTime timers (replaces IOCP + Nt wait-completion-packet loop) |
| `LibCore/SocketWindows.cpp` | `WSAPoll` → `select()` (with the `dummy_timeval` cast from AK/Windows.h) |
| `LibCore/SystemWindows.cpp` | `_O_OBTAIN_DIR` fallback (0); `EnumWindows` callback is now a real `CALLBACK` function (stdcall) |
| `LibGC/BlockAllocator.cpp` | `DiscardVirtualMemory` → `memset` (0) on Windows |
| `LibIPC/TransportSocketWindows.cpp` | `WSAPoll` → `select()` |
| `LibJS/Runtime/PropertyKey.h` | 32-bit: tag word widened from `uintptr_t` to `u64`; symbol cast via `uintptr_t`; size assert conditional |
| `LibThreading/Thread.h` | skip the MSVC `Formatter<pthread_t>` specialization on MinGW (`pthread_t` is uintptr_t there; already formattable) |
| `LibWasm/AbstractMachine/AbstractMachine.h` | pointer↔u64 packing via `reinterpret_cast` instead of `bit_cast` (32-bit pointers) |
| `Meta/CMake/common_compile_options.cmake` | `-Werror` not added on WIN32 (GCC/MinGW warnings) |
| `Meta/Lagom/CMakeLists.txt` | for MinGW: `link_libraries(ws2_32 crypt32 advapi32)` (MSVC autolinks ws2_32 via pragma) |

## Toolchain / flags

`/workspace/port/toolchain-i686-win95.cmake`:
`i686-w64-mingw32-g++-posix` (GCC 16.2, winpthreads for std::mutex),
`-march=pentium4 -msse2 -mno-ms-bitfields -D_USE_MATH_DEFINES -D_WIN32_WINNT=0x0400
-DWINVER=0x0400 -D_GLIBCXX_USE_CXX11_ABI=0 -I/workspace/port/win95-includes`
(+ `Windows.h`, `Processthreadsapi.h` case shims in that include dir).
`CMAKE_FIND_ROOT_PATH` includes `/workspace/deps-i686` and `/workspace/lagom-tools-host`.

## i686 dependencies built (in /workspace/deps-i686, sources in /workspace/3rdparty)

simdutf, fast_float, zlib, libtommath **v1.3.0** (pinned), OpenSSL 3.6.5 (static, no-asm),
SQLite 3.55 amalgamation (with a Win95 SRWLock/GetTickCount64 shim: `port/win95_sqlite_shim.h`),
simdjson, ICU 78.3 (cross-build via host tools; mh-mingw patched for static 's' libs),
libxml2, mman-win32 (patched: no QueryWorkingSetEx), dirent (tronkko), pthread/mman stub configs
(`port/cmake-stubs`), host LagomTools in `/workspace/lagom-tools-host`.

## Reproduce

```sh
cd /workspace/src/ladybird-prerust
PKG_CONFIG_LIBDIR=/workspace/deps-i686/lib/pkgconfig \
PKG_CONFIG_PATH=/workspace/deps-i686/lib/pkgconfig \
cmake -S . -B /workspace/build-win95 -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=/workspace/port/toolchain-i686-win95.cmake \
  -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_GUI_TARGETS=OFF \
  -DENABLE_LTO_FOR_RELEASE=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF \
  -DENABLE_LAGOM_CCACHE=OFF \
  -DLagomTools_DIR=/workspace/lagom-tools-host/share/LagomTools \
  -Dpthread_DIR=/workspace/port/cmake-stubs -Dmman_DIR=/workspace/port/cmake-stubs \
  -DDIRENT_INCLUDE_DIR=/workspace/deps-i686/include \
  -DCMAKE_PREFIX_PATH='/workspace/deps-i686;/workspace/lagom-tools-host' \
  -DCMAKE_CXX_STANDARD_LIBRARIES='-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lws2_32 -lcrypt32' \
  -DCMAKE_C_STANDARD_LIBRARIES='-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lws2_32 -lcrypt32'
cmake --build /workspace/build-win95 -j 4
```

## Next steps

1. Cross-build Skia 144 (vcpkg skia port → gn/ninja, or a CMake shim) + libpng/jpeg/webp/avif/
   harfbuzz/libjxl/hwy; then enable GUI targets.
2. Build Services; write a Win32/GDI WebView UI for Win95.
3. Static runtime + MSVCRT40 link (as in ladybird95) and boot-test in `win95vm/`.


## Runtime / link layer (done — see `RUNTIME-LINK-i686.md`)

- Real Win95 OSR2 export tables extracted from the VM disk → `port/win95-exports/`
  (+ `check_pe.py` import auditor, `vmfile.py` disk reader, `/tmp/fat32.py` copied).
- `port/win95crt/`: MSVCRT40 import lib + MinGW fallbacks + shims; `link-js-osr2.sh`
  relinks build-win95's js.exe → import-clean Win95 PE (kernel32/user32/advapi32/msvcrt40
  only), loads and runs in the VM (smoke test passes: threads, condvars, SDL3, dirent).
- SDL3 patched for Win95 + dummy joystick driver (`port/sdl3-win95.patch`, rebuilt).
- **Blocker found: build uses `-march=pentium4 -msse2`; Win95 faults on any SSE/SSE2
  instruction (CR4.OSFXSR never set). Everything must be rebuilt with
  `-march=pentium -mno-sse -mno-sse2 -mno-mmx`; `AK/Types.h` `f16 = _Float16` needs
  a non-SSE fallback first (GCC i686 rejects _Float16 without -msse2).**
- No ws2_32.dll on stock OSR2 → `port/win95crt/wsock32shim.c` forwards to wsock32
  (Winsock 1.1); `WSADuplicateSocketW` is impossible → IPC socket passing needs a
  source-level replacement. `WebContent/main.cpp` `CoInitializeEx` is not exported
  by Win95 ole32.
