# MEMPROBE-win95 — how much RAM does Ladybird really use at 64 MB? (2026-12-27)

Context: the user's 64 MB Win95 box (build-2 package with `share/Lagom`) now fails with

    Threading::Thread::start: pthread_create('Renderer') failed: rc=11 GetLastError=0 memory load=100% avail=0MB
    VERIFICATION FAILED: rc == 0 at …/LibThreading/Thread.cpp:128

so we measured Win95's own `GlobalMemoryStatus` before/after launching the final build in
the 64 MB QEMU Win95 VM.

## Setup

- VM: copy of `win95net.qcow2` → `/workspace/win95vm/memprobe/memprobe.qcow2` (TCP/IP installed).
  QEMU: `-m 64 -cpu pentium -vga cirrus -hda memprobe.qcow2
  -drive file=fat:rw:/workspace/win95vm/memprobe/share,format=raw,if=ide -display none
  -monitor unix:/tmp/qm-mem.sock,server,nowait -qmp unix:/tmp/qmp-mem.sock,server,nowait
  -serial file:/tmp/vmserial-mem.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`
- Share (D:), `/workspace/win95vm/memprobe/share/`: flat extraction of the final build-2
  package → `D:\LADYBIRD.EXE` (sha256 `188b32bd3ad1a15e0091daf4d1994438796c37e5f3bcac24464f9743f5b8df0c`)
  + `D:\share\Lagom\…`, plus `MEMMON.EXE`, `mem.bat`, `lady.bat`.
  - `mem.bat`: `d:\memmon.exe > COM1` → one `GlobalMemoryStatus` line on COM1 (serial log).
  - `lady.bat`: `USERPROFILE/APPDATA/LOCALAPPDATA/HOME=C:\LADY`, then `d:\LADYBIRD.EXE %* about:blank`.
- Measurements via the Run dialog: `Ctrl+Esc` → `R` → type path → Enter. Quirk: after a
  `.bat` console window closes, the browser window is no longer the active window
  (title bar grey); one `Alt+Tab` brings it back, otherwise `Ctrl+L`/typing go nowhere.
  Boot: “Enter Network Password” Enter → “Set Windows Password” Esc → desktop.
  (The image was shut down cleanly first — Start → Shut Down — so no ScanDisk on the second boot.)
- **MEMMON.EXE had to be rebuilt**: the prepared binary (built with `-march=i586`) contained
  CMOV (`0f 49 c8` = `cmovns`, inside `_mark_section_writable` from the toolchain's i686
  libgcc) and died on `-cpu pentium`: “MEMMON executed an invalid instruction at
  0137:00403499”. Rebuilt Pentium-safe: `-march=pentium -mtune=pentium -mno-mmx -mno-sse
  -mno-sse2 -L/workspace/port/nocmov/lib -L/workspace/ladybird95/build/win95crt` (see
  `memprobe/build_memmon_nocmov.sh`) → 84,085 B, sha256
  `2b7bb1b2e4a0a0053caccded241a0b4d248a4947f295aed8da59d02ecd1beb18`, 0 cmov/xmm/mm
  instructions. Also fixed `/workspace/win95vm/tests/build_memmon.sh` and rebuilt
  `tests/MEMMON.EXE` (sha256 `5e7ffbbbb495b932d92d68ec1db3ca34fdb475b60af64e1cf25b78103aaf33da`).

## Results (QEMU -m 64, -cpu pentium)

GlobalMemoryStatus fields (K = KB as printed by MEMMON): `phys` = dwAvailPhys/dwTotalPhys,
`pagefile` = dwAvailPageFile/dwTotalPageFile (on Win9x: commit available / commit limit =
physical + swap), `virtual` = dwAvailVirtual/dwTotalVirtual, `load` = dwMemoryLoad.

| State | load | avail phys | total phys | avail pagefile | total pagefile | commit used (= total − avail) |
|---|---|---|---|---|---|---|
| Win95 desktop only (after login) | 15% | 47,112 K (46.0 MB) | 64,924 K (63.4 MB) | 1,691,904 K | 1,691,904 K | 0 |
| + Ladybird, `about:blank` window up | 100% | 2,328 K (2.3 MB) | 64,924 K | 1,411,008 K | 1,691,840 K | 280,832 K (274.2 MB) |
| + `about:settings` loaded | 100% | **0 K** | 64,924 K | 1,399,336 K | 1,691,840 K | 292,504 K (285.6 MB) |
| + `https://example.com` loaded | 100% | 400 K | 64,924 K | 1,393,204 K | 1,691,840 K | 298,636 K (291.6 MB) |
| + `Ctrl+T` new tab (bonus test) | 100% | 0 K | 64,924 K | 1,327,168 K | 1,691,840 K | 364,672 K (356.1 MB) |

Raw serial lines exactly as printed (`/workspace/win95vm/memprobe/serial-mem.log`, CRLF):

```
[0] load=15% phys:47112K/64924K pagefile:1691904K/1691904K virtual:2088128K/2093056K
[0] load=100% phys:2328K/64924K pagefile:1411008K/1691840K virtual:2088128K/2093056K
[0] load=100% phys:0K/64924K pagefile:1399336K/1691840K virtual:2088128K/2093056K
[0] load=100% phys:400K/64924K pagefile:1393204K/1691840K virtual:2088128K/2093056K
[0] load=100% phys:0K/64924K pagefile:1327168K/1691840K virtual:2088128K/2093056K
```

## Observations

1. **Bare Win95 desktop**: 17,812 K (17.4 MB) of 63.4 MB used — 46.0 MB free, load 15%.
2. **Ladybird started (about:blank)**: physical memory in use jumps 17.4 → 61.1 MB —
   Ladybird (UI + WebContent + RequestServer + ImageDecoder) takes the whole remaining
   43.7 MB of RAM and ends with only **2.3 MB free**, load 100%. Commit = 274 MB.
   (Window appears ~16–25 s after Enter; no crash, no error dialog.)
3. **about:settings loaded**: **avail phys = 0 K** — exactly the “memory load=100%
   avail=0MB” in the user's `pthread_create('Renderer')` diagnostic. The page still
   rendered (CSS etc.) in ~10–15 s.
4. **https://example.com loaded**: 400 K free; page renders (TLS via embedded CA bundle).
5. **Ctrl+T new tab (bonus)**: at 0 K free a new tab was created without error (3 tabs),
   commit rose 292 → 356 MB. I could **not** reproduce the `rc=11` Renderer-thread
   failure in this VM at 64 MB — the browser survived. The new tab's content area stayed
   blank white for 60 s; the LADYBIRD console shows only the known
   `/res/color-schemes/Default.ini` flood, no errors.
6. **Swap file**: yes, present and dynamic. Win95's `dwTotalPageFile` counts physical+swap,
   so swap = 1,691,904 − 64,924 = **1,626,980 K ≈ 1.55 GiB** (1.67 GB) (the VM disk is 2 GiB, so the
   Windows-managed `WIN386.SWP` grew to ~1.55 GiB). After Ladybird starts totalPageFile is
   1,691,840 K (64 K lower — rounding noise). Virtual address space: 2,088,128 K avail of
   2,093,056 K (the Win9x ~2 GB user area), constant throughout.
7. **What grows is page-file commit**: 0 → 274 → 286 → 292 → 356 MB. So the browser's
   real footprint is ~290 MB virtual at about:settings/https, of which ~61 MB sits in
   RAM (all of it) and the rest is paged. With 64 MB the machine runs with 0–2 MB free
   physical the whole time, so any further allocation (a new `Renderer` thread stack =
   `CreateThread`) is on the edge; rc=11 is EAGAIN from winpthreads when CreateThread
   fails under that pressure.
8. On the user's real 64 MB box (different drivers/IPv6 stack/display, possibly slightly
   less usable RAM than the VM's 63.4 MB), the same build tips over already at the first
   page — consistent with “load=100% avail=0MB”. The numbers say the 64 MB machine has
   **no headroom** with the browser running, not that the build is wrong.

## Files

- This report: `/workspace/port/MEMPROBE-win95.md`
- Raw serial log: `/workspace/win95vm/memprobe/serial-mem.log`
- Screenshots: `/workspace/win95vm/memprobe/screens/` — `01-desktop.png`,
  `02-ladybird-about-blank.png`, `03-about-settings.png`, `04-https-example-com.png`,
  `05-after-https-mem-bat.png`, `06-new-tab-ctrl-t.png`, `07-third-tab.png`,
  `08-ladybird-console-colorschemes-flood.png`
- VM disk `memprobe/memprobe.qcow2` (shut down cleanly), share `memprobe/share/`
  (`LADYBIRD.EXE`, `share/Lagom`, `MEMMON.EXE`, `mem.bat`, `lady.bat`),
  `memprobe/MEMMON-NEW.EXE`, `memprobe/build_memmon_nocmov.sh`, `memprobe/memmon.c`
- Fixed shared test tool: `/workspace/win95vm/tests/MEMMON.EXE` + `tests/build_memmon.sh`
