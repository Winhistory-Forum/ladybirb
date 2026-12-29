#!/usr/bin/env bash
# Cross-build Skia 144 for i686-w64-mingw32 (Windows 95 target) and install into
# /workspace/deps-i686 so Ladybird's Meta/CMake/skia.cmake finds it via pkg-config.
#
# Windows 95 never sets CR4.OSFXSR, so no SSE/SSE2 may be emitted: the GN build for
# skia_mingw compiles -march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 and defines
# SK_DISABLE_X86_SIMD_OPTS to compile out every x86 per-ISA (ssse3/hsw/avx/skx) opts unit.
#
# Prereqs: /workspace/3rdparty/skia checked out at ee20d565acb0 (vcpkg skia 144),
#          /workspace/port/skia-mingw.patch applied (adds skia_mingw support,
#          the DirectWrite font-manager stub, and MinGW build fixes).
#          GN at /workspace/3rdparty/skia/bin/gn (bin/fetch-gn).
set -euo pipefail

SKIA_SRC=/workspace/3rdparty/skia
SKIA_OUT=/workspace/build-i686/skia
DEST=/workspace/deps-i686

mkdir -p "$SKIA_OUT"
(cd "$SKIA_SRC" && bin/gn gen "$SKIA_OUT" --args='
target_os = "win"
target_cpu = "x86"
skia_mingw = true
cc = "i686-w64-mingw32-gcc-posix"
cxx = "i686-w64-mingw32-g++-posix"
ar = "i686-w64-mingw32-ar"
host_cc = "gcc"
host_cxx = "g++"
host_ar = "ar"
host_link = "g++"
is_official_build = true
is_component_build = false
is_debug = false
skia_enable_tools = false
skia_enable_pdf = false
skia_use_xps = false
skia_use_gl = false
skia_use_vulkan = false
skia_enable_graphite = false
skia_use_harfbuzz = false
skia_use_icu = false
skia_use_freetype = true
skia_use_system_freetype2 = true
skia_system_freetype2_include_path = "/workspace/deps-i686/include/freetype2"
skia_system_freetype2_lib = "/workspace/deps-i686/lib/libfreetype.a"
skia_enable_fontmgr_custom_directory = false
skia_enable_fontmgr_custom_embedded = false
skia_enable_fontmgr_custom_empty = true
skia_use_fontconfig = false
skia_use_expat = false
skia_use_libpng_decode = false
skia_use_libpng_encode = false
skia_use_no_png_encode = true
skia_use_libjpeg_turbo_decode = false
skia_use_libjpeg_turbo_encode = false
skia_use_no_jpeg_encode = true
skia_use_libwebp_decode = false
skia_use_libwebp_encode = false
skia_use_no_webp_encode = true
skia_use_wuffs = false
skia_use_piex = false
skia_use_dng_sdk = false
skia_use_zlib = false
skia_use_libavif = false
skia_use_libjxl_decode = false
skia_enable_fontmgr_win = false
skia_enable_fontmgr_win_gdi = false
skia_enable_skottie = false
skia_enable_svg = false
skia_use_perfetto = false
skia_disable_tracing = true
extra_cflags = [
  "-mno-ms-bitfields",
  "-D_WIN32_WINNT=0x0400",
  "-DWINVER=0x0400",
  "-D_USE_MATH_DEFINES",
  "-D_GLIBCXX_USE_CXX11_ABI=0",
  "-I/workspace/port/win95-includes",
  "-Wno-psabi",
  "-fno-strict-aliasing",
  # skia_use_system_freetype2 normally assumes dlopen() at runtime; Win95 has no dlfcn.h.
  "-DSK_FREETYPE_MINIMUM_RUNTIME_VERSION_IS_BUILD_VERSION=1",
]
')

ninja -C "$SKIA_OUT" -j2 skia

# --- install ----------------------------------------------------------------
mkdir -p "$DEST/lib" "$DEST/include/skia/modules" "$DEST/lib/pkgconfig"
install -m644 "$SKIA_OUT/libskia.a" "$SKIA_OUT/libskcms.a" "$DEST/lib/"

# Headers: include/<x> -> include/skia/<x>, modules/<m>/<x> -> include/skia/modules/<m>/<x>
(cd "$SKIA_SRC/include" && find . -name '*.h' -exec install -Dm644 {} "$DEST/include/skia/{}" \;)
(cd "$SKIA_SRC/modules" && find . -name '*.h' -exec install -Dm644 {} "$DEST/include/skia/modules/{}" \;)

cat > "$DEST/lib/pkgconfig/skia.pc" <<EOF
prefix=/workspace/deps-i686
exec_prefix=\${prefix}
libdir=\${prefix}/lib
includedir=\${prefix}/include/skia

Name: skia
Description: 2D graphic library for drawing text, geometries and images.
URL: https://skia.org/
Version: 144
Libs: -L\${libdir} -lskia -lskcms -lfreetype
Cflags: -I\${includedir}
EOF

# Public headers include "include/core/..." relative to the Skia source root; rewrite
# them to be relative to include/skia (same as Ladybird's flatpak skia-install.sh).
while IFS= read -r file; do
    sed -i -e 's|#include "include/|#include "|g' "$file"
done < <(grep -rl '#include "include/' "$DEST/include/skia")

export PKG_CONFIG_LIBDIR="$DEST/lib/pkgconfig"
export PKG_CONFIG_PATH="$PKG_CONFIG_LIBDIR"
pkg-config --modversion skia
pkg-config --cflags --libs skia
