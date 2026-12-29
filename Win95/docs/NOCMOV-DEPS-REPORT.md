# No-CMOV i686 dependency rebuild — report (2026-12-27)

Trigger: Win95 #UD/GPF at `0f 44 c2` (cmovz) in LADYBIRD.EXE on a CPU without CMOV
(Pentium/486-class).  The Ladybird code itself was already built with `-march=pentium`
(0 cmov in `liblagom-*.a`); these i686 deps were still `-march=i686` / default.

## Flags added to all three rebuilds

    -march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 -mno-ms-bitfields

## What was rebuilt and installed into /workspace/deps-i686

| lib | cmov before | cmov after | notes |
|---|---:|---:|---|
| libavcodec.a | 14306 | 0 | FFmpeg 7.1.1 |
| libavformat.a | 859 | 0 | |
| libavutil.a | 641 | 0 | |
| libswresample.a | 54 | 0 | |
| libcrypto.a | 1588 | 0 | OpenSSL 3.6.5 |
| libssl.a | 479 | 0 | |
| libsicuuc.a (+libicuuc.a symlink) | 1515 | 0 | ICU 78.3 |
| libsicuin.a (+libicui18n.a symlink) | 2382 | 0 | |
| libsicutu.a (+libicutu.a symlink) | 171 | 0 | |
| libsicutest.a | 22 | 0 | built by the ICU target build |
| libsicudt.a | 0 | 0 | data lib (see below) |

### OpenSSL 3.6.5

Re-ran Configure in `/workspace/build-i686/openssl` with the same option list (from
`configdata.pm`, `mingw`, `no-asm`, `no-shared`, `no-tests`, ... ) plus env
`CFLAGS='-march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 -mno-ms-bitfields'`,
`make clean`, `make -j4`, `make install_sw`.  `configdata.pm` CFLAGS = those flags; the
target's `-m32 -Wall -O3 -fomit-frame-pointer` are unchanged (`CNF_CFLAGS=-m32`).
`libcrypto.pc`/`libssl.pc`/`openssl.pc` regenerated unchanged.

### FFmpeg 7.1.1

Wiped `/workspace/build-i686/ffmpeg` (kept the `src -> 3rdparty/ffmpeg-7.1.1` symlink) and
re-ran the exact previous configure line with `--cpu=i686` -> `--cpu=pentium` (needs
`PKG_CONFIG_PATH=/workspace/deps-i686/lib/pkgconfig:/workspace/deps-i686/share/pkgconfig`).
`--cpu=pentium` appends `-march=pentium` and disables i686/mmx; `config.h` now has
`HAVE_I686 0`, `HAVE_FAST_CMOV 0`, `HAVE_MMX 0`.  The old `-march=i686` suffix
(from `--cpu=i686`) is gone from `ffbuild/config.mak` CFLAGS.
`make -j3 && make install` -> only avcodec/avformat/avutil/swresample (avfilter/swscale/
avdevice stay disabled and uninstalled; stale copies remain only in win95-metadata-backup).

### ICU 78.3

Wiped `/workspace/build-i686/icu-target` and re-ran the same configure with
`CC=i686-w64-mingw32-gcc-posix CXX=i686-w64-mingw32-g++-posix` (as before; the previous
config.log showed the posix compilers) and
`CFLAGS=CXXFLAGS='-march=pentium -mno-mmx -mno-sse -mno-sse2 -mfpmath=387 -mno-ms-bitfields -O2'`.
(-O2 must be passed explicitly: ICU only adds -O2 when CFLAGS is empty.)  The `mh-mingw`
static-lib patch in the source (STATIC_PREFIX_WHEN_USED in ICULIBS_*) is untouched and still
produces libsicu*.a / -lsicu*.  `gmake -j2 && gmake install`.

ICU install quirk (same as the 02:13 fix): `make install` installs `stubdata`'s 728-byte
libsicudt.a over `deps-i686/lib/libsicudt.a` and the real 33 MB data lib to
`deps-i686/bin/libsicudt.a`, and `deps-i686/lib/libsicutest.a` comes from
tools/ctestfw anyway.  Restored the working layout: copied the 33 MB libsicudt.a back to
`deps-i686/lib/libsicudt.a` (md5 670f9a59..., identical to the old data lib) and the 728 B
stub to `deps-i686/lib/libsicudt.stub.a`.

ICU global symbol sets are identical to the old build (nm --defined-only -g diff empty);
the only undefined-symbol change is `memset` no longer being imported in libsicu* (GCC
inlines rep stos for -march=pentium).

## Audit

    for f in /workspace/deps-i686/lib/*.a; do objdump -d $f | grep -cE '\bcmov'; done

=> **all 66 archives in /workspace/deps-i686/lib: TOTAL 0 cmov**.  `port/audit-no-sse.sh` on
all rebuilt archives: 0 SIMD instructions.  Metadata (pkgconfig/cmake) diff vs
win95-metadata-backup unchanged (except the pre-existing skia.pc -lfreetype edit).

Smoke links (i686-w64-mingw32-gcc-posix -march=pentium): openssl 3.6.5 (`-lssl -lcrypto
-lws2_32 -lgdi32 -lcrypt32`), ICU (`-lsicuuc -lsicudt`), FFmpeg (`-lavcodec -lswresample
-lavutil -latomic`) all link.

Not covered here (separate agent): GCC runtime (libgcc / libstdc++ / libwinpthread) and the
liblagom / app objects.
