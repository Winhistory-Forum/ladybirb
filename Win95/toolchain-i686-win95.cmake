# CMake toolchain: i686-w64-mingw32 -> Windows 95 (x86, Win32).
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_VERSION 4.0)
set(CMAKE_SYSTEM_PROCESSOR i686)

set(CMAKE_C_COMPILER i686-w64-mingw32-gcc-posix)
set(CMAKE_CXX_COMPILER i686-w64-mingw32-g++-posix)
set(CMAKE_RC_COMPILER i686-w64-mingw32-windres)

set(CMAKE_FIND_ROOT_PATH /usr/i686-w64-mingw32 /workspace/deps-i686 /workspace/lagom-tools-host)
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)

# Windows 95 target flags: Pentium / x87 codegen, NO MMX/SSE/SSE2.
# Windows 95 never sets CR4.OSFXSR, so every SSE/SSE2 instruction faults (#UD) at runtime
# regardless of the CPU. AK/Types.h falls back to a software f16 on these targets.
# (The i686 GCC runtime uses CMOV, so a Pentium Pro+ CPU is required.)
set(CMAKE_C_FLAGS_INIT "-march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 -mno-ms-bitfields -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -I/workspace/port/win95-includes")
set(CMAKE_CXX_FLAGS_INIT "-march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 -mno-ms-bitfields -D_USE_MATH_DEFINES -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -D_GLIBCXX_USE_CXX11_ABI=0 -I/workspace/port/win95-includes")
