# Ladybird → Windows 95: port plan (v2 — port the code, don't reimplement)

Direction from the user: **no from-scratch browser**. Port Ladybird's own code to Windows 95.
The `ladybird95` prototype stays only as a feasibility spike (Win95 build/run toolchain proof).

## Base: the last all-C++ Ladybird snapshot

| | |
|---|---|
| Commit | `ebda8fcf119f57c0393c9064513742ddeded374d` (2026-02-19) |
| Worktree | `/workspace/src/ladybird-prerust` |
| Why | last snapshot before Rust entered the tree (first `.rs` commit: `6cdfbd01a6`, 2026-02-23 "LibJS: Add alternative source-to-bytecode pipeline in Rust") |
| Size | 20,298 files; 2,135 `.cpp`; **0 `.rs`** |

Why this snapshot is the port base:

- **No Rust**: current tree is 79% Rust; the 2026-02-19 tree is all C++23 (GCC 16 i686 handles it).
- **32-bit paths exist**: `LibGC/NanBoxedValue.h` has an `AK_ARCH_32_BIT` path
  (`static_assert(sizeof(void*) == sizeof(double) || sizeof(void*) == sizeof(u32))`), unlike the
  current tree's 32 GiB-region/64-bit-only GC.
- **No JIT**: this snapshot's LibJS is interpreter-only (no `Libraries/LibJS/JIT`), so no
  x86-64-only assembler backend blocks 32-bit.
- **A Windows port scaffold exists**: `LibCore/*Windows.cpp` (EventLoopImplementationWindows,
  ProcessWindows, SocketWindows, SystemWindows, ...), `AK/Windows.h` — written for Win10 x64 /
  clang-cl, to be adapted to Win95 (ANSI APIs, no IOCP, no Nt wait packets).
- Qt is the only UI port here (plus AppKit, Android) — a new Win32/GDI UI port is a UI-layer
  addition (`WebView::ViewImplementation`), not an engine rewrite.

rust9x (see `../research/rust9x.md`) exists and works for Windows 95, but it is 32-bit and
"only std": it can be the toolchain for later Rust components, not a way to compile the current
64-bit-only Rust engine as-is.

## What the port needs (tree-level changes, in order)

1. **Toolchain / CMake**: `i686-w64-mingw32-g++` (GCC 16.2) with `-std=c++23`
   `-march=i586 -mno-sse -mno-sse2 -D_WIN32_WINNT=0x0400`; a Win95 CMake toolchain file;
   stop forcing `-march=native` when cross-compiling; subsystem/OS version 4.0.
2. **AK** (39k lines C++): 32-bit and no-SSE2 fixes. First concrete hits:
   - `AK/Types.h:20`: `using f16 = _Float16;` — on i386 GCC, `_Float16` requires SSE2.
     `AK/NumericLimits.h:147-152` instantiates `NumericLimits<f16>`; LibJS `Float16Array`
     (9 files: `LibJS/Forward.h:75`, `Runtime/ArrayBuffer.h`, `Bytecode/Interpreter.cpp`, ...)
     uses f16. Fix: software float16 type/helpers, or guard Float16Array out on no-SSE2 targets.
   - Re-check `__int128` uses (`AK/IntegralMath.h`, `AK/Time.cpp`), `AK/Windows.h`
     Win10-only lookups, stack info, thread/sync primitives.
3. **LibCore platform layer → Win95**: ANSI file paths; event loop without IOCP/AFD
   (Win32 message loop + `WaitForMultipleObjects`/`select`); sockets via Winsock 1.1 (or
   WinSock 2 update); processes; time; threads. IPC: the tree uses Unix-domain sockets —
   single-process first (WebContent in-process), or named pipes/events later.
4. **Third-party dependencies at 32-bit**: Skia, ICU, HarfBuzz, libcurl/OpenSSL, etc. Need i686
   builds (vcpkg has `x64-windows` triplet only here) or replacements. This is the big unknown
   after AK.
5. **UI port**: Win32/GDI implementation of `WebView::ViewImplementation` + `WebView::Application`
   (replaces Qt for Win95); the prototype's window/toolbar/view code can seed it.
6. **Memory budget**: Win95 32-bit process ~2 GB private VA (typically 16–64 MB RAM);
   `LibGC` on 32-bit works per its design but document/DOM heaps must fit.

## First probe results (2026-12-26)

Command (snapshot tree, headers only):

    i686-w64-mingw32-g++ -std=c++23 -O1 -I/tmp/akprobe -I. \
      -I/workspace/3rdparty/simdutf/include -I/workspace/3rdparty/fast_float/include \
      -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -march=i586 -mno-sse -c AK/String.cpp

(`/tmp/akprobe/AK/Debug.h` generated from `AK/Debug.h.in`; simdutf + fast_float headers cloned.)

- With `-march=i586 -mno-sse` → **error**: `_Float16` / "SSE register return with SSE2 disabled"
  in `AK/NumericLimits.h` (see AK item above).
- Same command with `-march=pentium4 -msse2` → `AK/String.cpp` **compiles** (warnings only:
  literal-suffix, empty_bases attribute).

So: the C++23 toolchain is fine for 32-bit; the first real blocker is one small SSE2-ism (f16).

## Next steps

1. CMake cross-configure for the snapshot with an `i686-w64-mingw32` toolchain; see how far
   configure gets (dependencies, platform checks).
2. Patch f16 for no-SSE2 i386; build all of AK for i686 with `-mno-sse` (unit tests optional).
3. Survey `LibCore/*Windows.cpp` for Win10-only APIs and replace for Win95.
4. Then: LibJS (interpreter) → LibGfx (needs Skia) → LibWeb → LibWebView + new Win32 UI.
5. Run everything in the QEMU Win95 OSR2 image (`/workspace/win95vm/win95.qcow2`).

