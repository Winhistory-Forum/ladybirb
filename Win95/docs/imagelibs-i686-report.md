# Image codec libs for i686-w64-mingw32 (Win95) — report

All installed into `/workspace/deps-i686`; sources in `/workspace/3rdparty`; build dirs
`/workspace/build-i686/<name>`; all built with `port/toolchain-i686-win95.cmake` and `-j2`.

| lib | version | source dir | notes |
|---|---|---|---|
| libpng | 1.6.54 | `libpng-1.6.54` | + APNG patch (`libpng-1.6.54-apng.patch.gz`, SourceForge libpng-apng; `PNG_APNG_SUPPORTED`, `PNG_READ_APNG_SUPPORTED`, `PNG_WRITE_APNG_SUPPORTED` defined in png.h; `png_get_acTL` etc. in libpng16.a). PNG_SHARED=OFF, PNG_TESTS/TOOLS=OFF |
| libjpeg-turbo | 3.1.3 | `libjpeg-turbo-3.1.3` | WITH_SIMD=OFF (no nasm), ENABLE_SHARED=OFF, TURBOJPEG/JAVA/TOOLS/TESTS=OFF. JCS_EXTENSIONS present (JCS_EXT_BGRX used by JPEGLoader) |
| libwebp | 1.6.0 | `libwebp-1.6.0` | WEBP_ENABLE_SIMD=OFF, BUILD_SHARED_LIBS=OFF. Builds libwebp, libwebpdecoder, libwebpdemux, libwebpmux, libsharpyuv |
| dav1d | 1.5.2 | `dav1d-1.5.2` | meson (`~/.local/bin/meson` 1.13.1, cross file `port/meson-cross-i686-win95.txt`), `-Denable_asm=false -Denable_tools=false -Denable_tests=false`, static |
| libavif | 1.3.0 | `libavif-1.3.0` | `-DAVIF_CODEC_DAV1D=SYSTEM` (value must be SYSTEM not ON), all other codecs OFF, BUILD_SHARED_LIBS=OFF; static archive `libavif.a` (merged avif+internal) |
| tiff | — | — | **not needed**: Ladybird has its own TIFF decoder (`Libraries/LibGfx/ImageFormats/TIFFLoader.cpp`); no `find_package(TIFF)` / no vcpkg tiff port |

No source patches were needed for Win95 (`_WIN32_WINNT=0x0400`): everything compiled clean.
Only helper files written (not library sources):

- `/workspace/deps-i686/lib/cmake/dav1d/dav1d-config.cmake` (+ `dav1dConfig.cmake`): dav1d installs only`dav1d.pc`,
  but libavif 1.3.0 wants `find_package(dav1d)` + target `dav1d::dav1d`. Hand-written config imports
  `deps-i686/lib/libdav1d.a`.
- `/workspace/deps-i686/lib/cmake/libavif/libavif-config.cmake`: libavif only installs its CMake export
  when `BUILD_SHARED_LIBS` or `VCPKG_TARGET_TRIPLET` is set (we build static), so this hand-written
  config provides the `avif` imported target (include dir, libavif.a, links dav1d::dav1d).

## Package names as Ladybird (`Libraries/LibGfx/CMakeLists.txt`) finds them

| CMake call in LibGfx | mechanism | resolved by | targets provided |
|---|---|---|---|
| `find_package(JPEG REQUIRED)` | CMake built-in module FindJPEG | `deps-i686/include/jpeglib.h`, `lib/libjpeg.a` (libjpeg.pc also present) | `JPEG::JPEG` |
| `find_package(PNG REQUIRED)` | CMake built-in module FindPNG | `deps-i686/include/png.h`, `lib/libpng16.a` (+ libpng.a); libpng.pc/libpng16.pc | `PNG::PNG` |
| `find_package(LIBAVIF REQUIRED)` | config mode | `lib/cmake/libavif/libavif-config.cmake` (+ pkg-config `libavif.pc` has `Requires.private: dav1d`) | `avif` |
| `find_package(WebP REQUIRED)` | **Ladybird's own** `Meta/CMake/FindWebP.cmake` (module mode beats WebPConfig.cmake) | `include/webp/*.h`, `lib/libwebp*.a`; `libwebp.pc` etc. Also WebPConfig.cmake in share/WebP/cmake | `WebP::webp`, `WebP::webpdecoder`, `WebP::webpdemux`, `WebP::libwebpmux` |
| (`pkg_check_modules(Jxl ... libjxl)`, `libwoff2dec`, `harfbuzz`) | not my scope | libwoff2dec.pc already present (other agent) | |

Verified with a test project using the toolchain: configure + compile + link produces a PE32
MS Windows 4.00 exe calling into png (APNG macros pass LibGfx's exact preprocessor check), jpeg,
webp decode/demux/mux, libavif+dav1d (214 dav1d syms pulled in). Used Ladybird's FindWebP module too.

## Notes / gotchas for the parent

1. **sharpyuv**: static `libwebp.a` has undefined `SharpYUV*` symbols from its *encoder* objects.
   LibGfx only uses the decode/demux/mux APIs, and a trial link of exactly those APIs with
   `-lwebpdemux -lwebpmux -lwebpdecoder -lwebp` (what Ladybird's FindWebP gives) succeeds.
   If anything ever calls a libwebp *encoder* API, Ladybird's FindWebP will also need
   `deps-i686/lib/libsharpyuv.a` (the auto-generated WebPConfig.cmake already links `WebP::sharpyuv`,
   but Ladybird uses its own FindWebP module).
2. **WebPConfig.cmake** from libwebp lists `Threads::Threads;shlwapi;ole32;windowscodecs` in its
   INTERFACE_LINK_LIBRARIES for WebP::webp / webpdecoder (because MinGW has wincodec.h). Nothing in
   the library references windowscodecs, so no import gets generated; but Ladybird doesn't use that
   config anyway (FindWebP.cmake wins).
3. **zlib import lib**: `deps-i686/lib` currently has `libz.dll.a` + `libzs.a` but no `libz.a`.
   CMake's FindZLIB (pulled in by FindPNG) picks `libz.dll.a` → every exe linking PNG::PNG
   imports `libz.dll` (observed in the test exe). Whoever owns zlib should install a static
   `libz.a` and drop/rename `libz.dll.a`, otherwise the final Ladybird exe depends on a zlib DLL.
4. Imports of the test exe: KERNEL32.dll, msvcrt.dll, libz.dll (the last one only via zlib as
   above; none from the image libs). The KERNEL32 imports include Win10-era functions coming from
   the posix-threaded MinGW runtime (already a known item in STATUS.md), not from these C libs.
5. dav1d emit a benign `-D_WIN32_WINNT` redefinition warning (config.h vs cross file c_args); harmless.
6. libpng installs `include/libpng16/{png.h,pngconf.h,pnglibconf.h}` + copies in `include/`;
   `libpng.pc` Cflags also adds `-I.../include/libpng16`. APNG patch defines the macros in png.h
   (pnglibconf.h has no APNG entry — that's how the 1.6.54 patch works), which satisfies LibGfx.
