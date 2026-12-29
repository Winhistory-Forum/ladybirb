# Text/font + JPEG-XL libraries for i686 Win95 (built 2026-12-26)

Installed by subagent `textlibs_i686` into `/workspace/deps-i686`, sources in
`/workspace/3rdparty/<name>`, build dirs `/workspace/build-i686/<name>`.
Toolchain: `/workspace/port/toolchain-i686-win95.cmake`; Meson cross file:
`/workspace/port/meson-cross-i686-win95.ini` (needs_exe_wrapper=false — wine is broken in
this sandbox; no `sys_root` property because meson then forces PKG_CONFIG_SYSROOT_DIR and
prefixes our absolute .pc paths). `meson` 1.13.1 via `pip install --user meson`.

| Library | Version | Artifacts | pkg-config / CMake names |
|---|---|---|---|
| FreeType | 2.13.3 | `libfreetype.a`, `include/freetype2` | `freetype2.pc` (26.2.20, Requires zlib); `lib/cmake/freetype` → `Freetype::Freetype`, `freetype` |
| HarfBuzz | 10.2.0 | `libharfbuzz.a`, `libharfbuzz-icu.a`, `libharfbuzz-subset.a`, `include/harfbuzz` | `harfbuzz.pc`, `harfbuzz-icu.pc`, `harfbuzz-subset.pc`; CMake `lib/cmake/harfbuzz/harfbuzz-config.cmake` → `harfbuzz::harfbuzz`, `harfbuzz::icu`, `harfbuzz::subset` + patched plain **`harfbuzz`** target |
| woff2 | 1.0.2 | `libwoff2dec.a`, `libwoff2common.a`, `libwoff2enc.a`, `include/woff2` | `libwoff2dec.pc` (Requires libbrotlidec libwoff2common), `libwoff2common.pc`, `libwoff2enc.pc` |
| Brotli | 1.1.0 | `libbrotlidec.a`, `libbrotlienc.a`, `libbrotlicommon.a` | `libbrotli{dec,enc,common}.pc` |
| Highway | 1.2.0 | `libhwy.a`, `include/hwy` | `libhwy.pc` (-DHWY_STATIC_DEFINE); `lib/cmake/hwy` → `hwy::hwy` |
| libjxl | 0.11.1 | `libjxl.a`, `libjxl_cms.a`, `libjxl_threads.a`, `include/jxl` | `libjxl.pc` (Requires libhwy libbrotlienc libbrotlidec libjxl_cms; Cflags also `-DJXL_STATIC_DEFINE`), `libjxl_cms.pc`, `libjxl_threads.pc` |

Fontconfig: **not required on WIN32** (`Meta/CMake/fontconfig.cmake` only enables
`HAS_FONTCONFIG` when `NOT WIN32`); not built.

## Patches (all in 3rdparty sources or installed metadata)

- `3rdparty/woff2/include/woff2/output.h`: add `#include <cstdint>` (GCC 16 libstdc++).
- woff2 configure: `-DBROTLIDEC_LIBRARIES='.../libbrotlidec.a;.../libbrotlicommon.a'`
  and same for ENC — its `FindBrotli*.cmake` only links one lib; also
  `-DCMAKE_POLICY_VERSION_MINIMUM=3.5`, `-DCANONICAL_PREFIXES=ON` (its `-no-canonical-prefixes`
  is clang-only).
- `3rdparty/freetype/builds/windows/ftsystem.c` (2026-12-26, `/workspace/port/freetype-win95.patch`): the
  `_WIN32_WINNT <= 0x0400` `GetFileSizeEx` fallback is now a file-local static helper
  (`ft_win9x_GetFileSizeEx`) instead of a global definition. Skia now uses FreeType, which pulls
  `ftsystem.o` into every link; the global symbol collided with MinGW's kernel32 import library
  and with `win95direct.c` (`multiple definition of GetFileSizeEx@8`). See `FONTS-i686.md`.
- `3rdparty/harfbuzz/src/hb-blob.cc`: define `HB_NO_MMAP` for `WINVER < 0x0500` so the Win32
  file-mapping reader (CreateFileW / MultiByteToWideChar, absent on Win95) is compiled out.
- Static-link metadata fixes (pkg_check_modules does not pass `--static`, so
  `Requires.private`/`Cflags.private` are invisible):
  - `libbrotlidec.pc`, `libbrotlienc.pc`: `Requires.private: libbrotlicommon` → `Requires:`
  - `libwoff2dec.pc`/`libwoff2enc.pc`: merge `Requires.private: libwoff2common` into `Requires:`
  - `libjxl*.pc`: add `-DJXL_STATIC_DEFINE` / `-DJXL_CMS_STATIC_DEFINE` /
    `-DJXL_THREADS_STATIC_DEFINE` to `Cflags:`; drop `-lstdc++` from Libs (clashes with
    `-static-libstdc++`)
  - `lib/cmake/harfbuzz/harfbuzz-config.cmake`: add include root `${prefix}/include`
    (Ladybird includes `<harfbuzz/hb.h>`), add plain alias target `harfbuzz`, and attach
    deps: `PkgConfig::HARFBUZZ_FREETYPE` (freetype2) to `harfbuzz::harfbuzz` and
    `PkgConfig::HARFBUZZ_ICU_DEP` (icu-uc) to `harfbuzz::icu`.
- libjxl needs `third_party/skcms` at commit `42030a771244ba67f86b1c1c76a6493f873c5f91`
  (fetched into `3rdparty/libjxl/third_party/skcms`); highway/brotli are the separately
  installed ones (`-DJPEGXL_FORCE_SYSTEM_HWY=ON -DJPEGXL_FORCE_SYSTEM_BROTLI=ON`).
  Configured `-DBUILD_TESTING=OFF -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_JPEGLI=OFF
  -DJPEGXL_ENABLE_TRANSCODE_JPEG=OFF` etc.

## Verified

CMake probe (`pkg_check_modules(WOFF2 REQUIRED IMPORTED_TARGET libwoff2dec)`,
`pkg_check_modules(Jxl REQUIRED IMPORTED_TARGET libjxl)`,
`find_package(harfbuzz REQUIRED)` + `harfbuzz::icu`, linking `<harfbuzz/hb.h>`,
`<harfbuzz/hb-ot.h>`, `<jxl/decode.h>`, `<woff2/decode.h>`) configures, compiles and links.
Import audit: no Win95-unsafe imports from these libraries themselves (only CreateFileA,
CreateFileMappingA/MapViewOfFile, QueryPerformanceCounter, heap/critical-section APIs).

Note: `-lz` in freetype2.pc still resolves to the zlib DLL import lib `libz.dll.a`; a fully
static final link needs `libzs.a` instead (not changed here).
