#!/usr/bin/env bash
# Cross-build ANGLE (commit 7258) for i686-w64-mingw32 / Windows 95 (GL-over-WGL only,
# static libs) with NO SSE/SSE2 (Windows 95 never sets CR4.OSFXSR).
# Installs ANGLE.a, libEGL.a, libGLESv2.a, headers and the unofficial::angle CMake
# export into /workspace/deps-i686.
set -euo pipefail

ANGLE_SRC=/workspace/3rdparty/angle-7258
ANGLE_OUT=/workspace/build-i686/angle
DEST=/workspace/deps-i686

rm -rf "$ANGLE_OUT"
cmake -S "$ANGLE_SRC" -B "$ANGLE_OUT" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE=/workspace/port/toolchain-i686-win95.cmake \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$DEST" \
    -DCMAKE_PREFIX_PATH="$DEST" \
    -DBUILD_SHARED_LIBS=OFF \
    -DPORT=Win \
    -DANGLE_IS_32_BIT_CPU=1 \
    -DANGLE_USE_D3D11_COMPOSITOR_NATIVE_WINDOW=OFF \
    -DUSE_METAL=OFF \
    -DVCPKG_TARGET_IS_WINDOWS=ON \
    -DDEVELOPER_MODE_FATAL_WARNINGS=ON \
    -DCMAKE_CXX_STANDARD_LIBRARIES='-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32' \
    -DCMAKE_C_STANDARD_LIBRARIES='-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32'

ninja -C "$ANGLE_OUT" -j"${ANGLE_JOBS:-2}"
ninja -C "$ANGLE_OUT" install
