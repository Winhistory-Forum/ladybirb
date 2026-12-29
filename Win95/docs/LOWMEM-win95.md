# LOWMEM-win95 — can low free physical RAM reproduce `pthread_create('Renderer') rc=11`?

**Date:** 2026-12-27 · **VM:** `/workspace/win95vm/lowmem/lowmem.qcow2` (copy of `win95net.qcow2`, Win95 OSR2 4.00.950 C, 64 MB, `-cpu pentium`)
**Build under test:** build 4, `LADYBIRD.EXE` sha256 `c33bb6dba599ddd4986dec1d1ffd902253502869a795be8734b25f5b2ec69b16` (from `dist/ladybird-win95-alpha.zip`, package with `share/Lagom`).

## Verdict

**Negative result: free physical RAM alone does NOT reproduce the rc=11 failure in this VM.**
Ladybird (about:blank, Renderer thread, WebContent process) kept working at **0 K free physical RAM**,
with **up to 36 MB of RAM hogs** running, with **1.65 GB and with 380 MB page files**, and with up to
**4 tabs**. No `Threading::Thread::start: pthread_create('Renderer') failed` line ever appeared and the
browser never crashed at startup in any trial.

The closest reproduction of the user's reported GlobalMemoryStatus numbers — **avail phys ≈ 0–3 MB,
page file free ≈ 150–165 MB of 380 MB** (user: `avail phys=1MB page file free=164MB/380MB`) — was
Trial C, and Renderer startup there still succeeded (about:blank up in ~18 s).

## Probe

* `HOG.EXE` (`/workspace/win95vm/tests/hog.c`, built by `build_hog.sh`, same recipe as MEMMON):
  `HOG.EXE <MB>` → `VirtualAlloc(MEM_COMMIT|MEM_RESERVE, MB)` with 4 KB page touching, then re-touches
  every page every 200 ms for 300 s so the pages stay resident. 0 cmov/xmm, imports KERNEL32+MSVCRT40.
* `MEMMON.EXE` (already existed): 1 line of `[n] load=..% phys:avail/total pagefile:avail/total virtual:avail/total`.
* `memwatch.bat`: `d:\memmon.exe 240 > COM1` → a 0.5 s sampling timeline of GlobalMemoryStatus in the serial log.
* `hog.bat`: `d:\hog.exe %1`; `lady.bat`: sets HOME/APPDATA/LOCALAPPDATA/USERPROFILE=C:\LADY and runs
  `d:\ladybird-win95-alpha\LADYBIRD.EXE %* about:blank`.
* `DUMPINI.EXE` / `SETINI.EXE` — read/write SYSTEM.INI (used to inspect settings; the swap size was finally
  changed through Control Panel → System → Performance → Virtual Memory, see Trial C).

## Trials

| # | Page file | Hog before Ladybird | phys free before Ladybird (mem.bat) | lowest phys / pagefile free seen during startup | Result |
|---|---|---|---|---|---|
| A | 1652 MB (Win95 default, Windows-managed) | `hog.bat 4` | 42 132 K (41.1 MB) after 47 100 K baseline | 1 104 K after about:blank; pagefile 1 427 MB free | **works** — about:blank in ~15 s |
| B | 1652 MB | `hog.bat 8` | 38 012 K (37.1 MB) | 800 K phys; pagefile 1 423 MB free | **works** — about:blank in ~20 s |
| B+ | 1652 MB | + `hog.bat 4` (12 MB total) | 80 K phys | 80 K phys | **works** — Ctrl+T, 2nd tab about:blank |
| B++ | 1652 MB | + `hog.bat 8` (20 MB total) | 0 K phys | 0 K phys; pagefile 1 281 MB free | **works** — 3rd tab about:blank |
| B+++ | 1652 MB | + `hog.bat 16` (36 MB total) | 0 K phys | 0 K phys; pagefile 1 263 MB free | **works** — New Tab (UI answered after ~10 s), 4th tab about:blank |
| C | **380 MB** (set via Control Panel → System → Performance → Virtual Memory → 380 min / 380 max, reboot) | `hog.bat 8` | 38 016 K (37.1 MB) | **0 K phys** (sample 34), pagefile **152 160 K (148.6 MB) free**; steady 2 832 K phys / 155 000 K (151.4 MB) pagefile free | **works** — about:blank in ~18 s |
| C+ | 380 MB | + `hog.bat 8` (16 MB total) | 0 K phys, pagefile 145 828 K (142.4 MB) free | same | **desktop UI stops responding** (clicks / Alt+Tab / Ctrl+T ignored for 60+ s); Ctrl+Alt+Del still opens Close Program; serial sampling still runs; **no rc=11, no crash** |

Baseline desktop free phys was **47 100 K** in all trials (`load=15%`), same as BUILD4-CHECK.
No trial ever printed a `pthread_create` line on the LADYBIRD console; all "about:blank" pages rendered
(the white content area) and the browser window title was `about:blank - Ladybird`.

### Exact `mem.bat` lines

Trial A (1.65 GB page file):
```
[0] load=15%  phys:47100K/64924K pagefile:1691904K/1691904K virtual:2088128K/2093056K   # desktop
[0] load=19%  phys:42132K/64924K pagefile:1691904K/1691904K                          # after hog 4
[0] load=100% phys:1104K/64924K  pagefile:1461672K/1691840K                          # after about:blank
```
Trial B (1.65 GB page file, `memwatch` timeline during launch):
```
[0] load=15%  phys:47100K/64924K pagefile:1691872K/1691872K   # desktop
[0] load=22%  phys:38012K/64924K pagefile:1691872K/1691872K   # after hog 8
[10]..[36]  phys 36800K -> 26548K at [18] -> 2228K at [35] -> 812K at [36] (steady ~800K; pagefile free 1457696K = 1423 MB)
```
Trial C (380 MB page file, `memwatch` timeline during launch, full log in `win95vm/lowmem/serial-trialC-pagefile380-hog8.log`):
```
[0] load=15%  phys:47092K/64924K pagefile:389120K/389120K    # desktop after reboot
[0] load=22%  phys:38016K/64924K pagefile:389120K/389120K    # after hog 8
[10] load=100% phys:36644K/64924K pagefile:322928K/389120K   # Ladybird launch
[15] phys:29328K pagefile:270920K
[18] phys:25148K pagefile:168012K
[24] phys:15720K pagefile:164300K
[32] phys:3548K  pagefile:155208K
[34] phys:0K     pagefile:152160K   <-- lowest
[35] phys:2832K  pagefile:155000K   # about:blank up
...  steady phys 2784K, pagefile 154964K/389120K
```

## How the page file was matched to the user's machine (Trial C)

* `DUMPINI.EXE` showed SYSTEM.INI `[386Enh]` has no `PagingFile`/`MinPagingFileSize` entries and no
  `Session Manager\Memory Management` registry key on this Win95; `WIN386.SWP` is 0 bytes (dynamic).
* Set through the GUI: `rundll32 shell32.dll,Control_RunDLL sysdm.cpl` → **Performance** tab →
  **Virtual Memory…** → *Let me specify my own virtual memory settings* → Minimum **380**, Maximum **380**
  → OK → Yes → Close → *restart now* (soft reboot, no ScanDisk). Screenshots `lowmem-C0..C2`.
* After reboot `mem.bat` reports `pagefile:389120K/389120K` (380 MB), i.e. the same `dwTotalPageFile` the
  user's crash line showed (`380MB`).

## Other observations

* **File → Exit crash (Trial A, low memory):** closing the only window through *File → Exit* produced
  "LADYBIRD caused an invalid page fault in module KERNEL32.DLL at 0137:bff9a5d0" (EAX=00011f00
  CS=0137 EIP=bff9a5d0 EFLAGS=00010212 EBX=0a20ff68 ESP=0a00fec8 EBP=0a0164 …; bytes `53 8b 15 7c c2 fb bf`).
  The illegal-operation dialog could not be dismissed by click / Enter / Esc (machine then appeared frozen)
  and QEMU had to be quit. Not investigated further; may be a shutdown-path bug (or low-memory).
  Screenshots `lowmem-A3/A4`.
* **380 MB page file + 0 K phys + 16 MB hog:** the system still runs (kernel: Ctrl+Alt+Del opens Close Program;
  a serial-writing console still appends samples) but Explorer / window activation does not respond within a
  minute. This is *system thrash*, not the rc=11 failure.
* With the 1.65 GB page file, the same or more pressure (36 MB hog, 0 K phys, 4 tabs) stays usable, just slow
  (a New Tab click took ~10 s to show, typing into the address bar was lost twice and had to be retyped).
* The user's `avail virtual=1861MB` is from inside the WebContent LADYBIRD.EXE process (GlobalMemoryStatus
  in Thread::start); our `mem.bat` numbers (2088128 K) come from tiny MEMMON.EXE, so they are not comparable.
  (LADYBIRD.EXE SizeOfImage = 0x09adc000 = 162.6 MB; SizeOfStackReserve = 0x200000 = 2 MB.)

## Conclusion / hypotheses for the orchestrator

1. Free physical RAM is **not** sufficient to reproduce the user's rc=11: the Win95 VMM pages around it
   (page file free ~150 MB of 380 was enough in our VM).
2. Remaining differences between the user's ThinkPad and this VM that could matter:
   * **Win95 4.00.950 B (German) vs 4.00.950 C (English OSR2.5)** — KERNEL32/MSVCRT40 thread code differences;
   * the process's address-space layout / loaded DLLs (their `avail virtual=1861MB` vs ours unknown);
   * number of threads/events already in use (winpthreads does `CreateEvent` per thread and
     `calloc`s a `_pthread_v`; `pthread_create` returns EAGAIN for any of: calloc/register fail,
     `CreateEvent` failing 5×, `_beginthreadex`/`CreateThread` failing);
   * their page file being on a small/fragmented C: (Windows-managed swap growth).
3. Cheap robustness steps worth doing regardless:
   * the build-4 retry loop only waits 30 × 100 ms = 3 s; a thrashing Win95 can stay at load=100% for
     much longer — retry for longer (e.g. up to 30 s) and log each failure's errno;
   * cut the 2 MB default stack reserve for pthreads (e.g. `pthread_attr_setstacksize(…, 256–512 KB)` or
     link with a smaller `--stack`) — reduces VA+commit demand for every thread (11+ threads per process);
   * add GlobalMemoryStatus + `GetLastError` logging on the *first* failure (before the retry loop overwrites
     GetLastError) to identify which of the three EAGAIN paths fires on the user's box;
   * don't VERIFY-crash: if the Renderer thread cannot be created after retries, report a fatal
     out-of-memory page/error instead of UD2 (the user can then tell us which call failed).

## Files

* This report: `/workspace/port/LOWMEM-win95.md`
* Screenshots: `/workspace/port/screenshots-win95/lowmem-*.png` (A1–A4, B1–B8, C0–C6)
* Serial log Trial C: `/workspace/win95vm/lowmem/serial-trialC-pagefile380-hog8.log`
* VM / share: `/workspace/win95vm/lowmem/` (`lowmem.qcow2`, `share/` with `hog.bat`, `mem.bat`, `memwatch.bat`,
  `lady.bat`, `dumpini.bat`, `setini.bat`, `ladybird-win95-alpha/`)
* Probes: `/workspace/win95vm/tests/hog.c`, `build_hog.sh`, `dumpini.c`, `setini.c`, `build_ini.sh`, `HOG.EXE`,
  `DUMPINI.EXE`, `SETINI.EXE`

(Note: serial logs for Trials A and B were overwritten when QEMU restarted for Trial C; the numbers quoted
above are from the live `cat` output during those runs.)
