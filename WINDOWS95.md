# Ladybirb — Ladybird for Windows 95

**Ladybird** (the last all-C++ snapshot before the Rust migration, upstream commit
[`ebda8fcf`](https://github.com/LadybirdBrowser/ladybird/commit/ebda8fcf119f57c0393c9064513742ddeded374d),
2026-02-19) ported to **Windows 95 OSR2** (4.00.950 B, build 4.00.1111).

It runs on a real 64 MB Pentium 133 ThinkPad and in QEMU, with a native Win32/GDI UI, the full
LibWeb engine, JavaScript, Web Workers, HTTPS and (with the MSR IPv6 driver) IPv6.

The upstream history is not included in this repository: the first commit is the snapshot tree
of `ebda8fcf`, the 27 commits on top of it are the Windows 95 port. See
[`Win95/docs/STATE-win95.md`](Win95/docs/STATE-win95.md) for the detailed state report.

## Status: alpha (2026-12-27, "build 12")

Works on Windows 95 OSR2:

- Win32/GDI browser UI: tabs, address bar, toolbar (Back/Forward/Reload/Home/New Tab/Go), menus,
  scrolling, 8-bit palette displays
- layout + CSS, images (PNG / JPEG / GIF / WebP / AVIF / SVG via the ImageDecoder process),
  text via FreeType/HarfBuzz/Skia (a FreeType font manager replaces DirectWrite), Canvas2D
- JavaScript (LibJS), Web Workers, `about:settings`, `about:processes`
- HTTP and HTTPS (TLS 1.3 + HTTP/2 through OpenSSL + libcurl; the CA bundle is compiled in)
- IPv6, when the "NT IPv6 for Windows 95" (`TCPIP6`) driver is installed
- one shared engine DLL + 16 KB launcher: the browser, WebContent, RequestServer, ImageDecoder
  and WebWorker all run from `LADYBIRB.DLL` (each process re-launches `LADYBIRB.EXE` with
  `--win95-role=<name>`)

Known limitations (alpha):

- no audio output; `<video>` crashes
- no WebGL
- JXL / TIFF / ICO / animated GIF hang the ImageDecoder
- no CJK fonts bundled — non-Latin text is tofu unless the fonts are installed
- site isolation disabled on Windows 95 (single WebContent process)
- `about:settings` widgets partly missing; `Intl.DateTimeFormat` crashes
- HTTPS: if CryptoAPI cannot seed OpenSSL's RNG (happens on some Windows 95 machines) a
  deterministic fallback RNG is used — this port does not try to be security-hardened

## Running

Release `v0.1-alpha`: download `ladybirb-win95-alpha.zip` (about 43 MB), unzip with folder
names enabled, and run `RUN.BAT` (or `LADYBIRB.EXE`). Keep `SHARE\LAGOM` next to `LADYBIRB.EXE`.

    LADYBIRB.EXE                       # about:blank
    LADYBIRB.EXE https://example.com   # open a URL
    LADYBIRB.EXE --certificate=FILE    # custom CA bundle

Requirements: Windows 95 OSR2 (4.00.950 B / build 4.00.1111); i586 / Pentium-class CPU with
**no CMOV/SSE required**; 32 MB RAM comfortable (16 MB works, 8 MB slow, 4 MB no); ~150 MB disk;
640x480, 8-bit colour or better.

The package needs no DLLs beyond what Windows 95 OSR2 ships (kernel32, user32, gdi32, comdlg32,
ole32, advapi32, shell32, winmm, msvcrt40) — no msvcrt.dll, no MinGW or VC runtime.

## What the port does (brief)

- Builds with GCC 16 `i686-w64-mingw32` + CMake, i586 code generation (`-march=pentium -mno-mmx
  -mno-sse -mno-sse2`); all dependencies rebuilt SSE-free (Skia, ANGLE, ICU (trimmed 33 MB → 3.9 MB),
  OpenSSL, FFmpeg, HarfBuzz, ...).
- Replaces the platform layer: `UI/Win32/` is a new Win32/GDI UI/application/view implementation
  (no Qt), a FreeType-backed Skia font manager instead of DirectWrite, etc.
- Runtime: a small Win95 CRT/link layer (MSVCRT40 import library, WinSock 1.1 shim over ws2_32,
  static no-CMOV GCC runtime, `relink-win95.py`) turns the CMake build products into
  `LADYBIRB.DLL` + `LADYBIRB.EXE`.
- Windows 95 details handled along the way: `pthread_create` on Win95 needs a non-NULL
  `lpThreadId`; .exe images are charged per process, so the engine lives in a shared DLL; the
  GUI process trims its working set and keeps no spare WebContent process at 64 MB.

## Repository layout

| Path | What |
|---|---|
| `UI/Win32/` | the Win32/GDI UI port (browser window, tab strip, menus, loader, multicall) |
| `Win95/docs/` | port reports: state, memory, crash analyses, per-feature validation |
| `Win95/win95crt/` | Win95 runtime shims + link scripts |
| `Win95/` | toolchain file, cross files, dependency patches, ICU trim tool, helper scripts |
| rest | Ladybird upstream snapshot (`ebda8fcf`) |

## License

Ladybird is BSD-2-Clause licensed (see [`LICENSE`](LICENSE)).
