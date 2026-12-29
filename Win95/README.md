# Win95/ — port docs, build helpers and the runtime link layer

- `docs/` — the port's working reports; the index is `docs/STATE-win95.md`
  (V6DE-win95.md and the IPv6 notes cover the MSR IPv6 driver)
- `win95crt/` — the Win95 runtime shims (Win95-specific libc/WinSock 1.1/compat layer:
  win95crt.c, win95compat.c, win95direct.c, win95extra.c, win95sync.c, win95wide.c,
  wsock32shim.c, msvcrt40.def ...) and the link scripts (relink-win95.py,
  build-dll-win95.py, build-multicall-win95.py)
- `toolchain-i686-win95.cmake`, `meson-cross-i686-win95.{ini,txt}` — cross build files
- `icu/` — ICU data trim list + generator (33 MB → 3.9 MB)
- `patches/` — patches for third-party deps (Skia, SDL3, FreeType)
- `audit-no-sse.sh`, `check-sse.py` — scan built binaries for SSE/CMOV instructions
- `cmake-stubs/`, `win95-includes/` — CMake package stubs and include shims
- `vmctl.py` — small QEMU/Win95 VM helper

The paths inside the reports refer to the original build tree (`/workspace/port/...`).
