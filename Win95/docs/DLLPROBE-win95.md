# DLLPROBE-win95 — does Windows 95 charge commit per process for DLL code the way it does for EXE code? (2026-12-27)

Follow-up to MEMPROF-win95.md (each LADYBIRD.EXE process is charged ~50 MB commit by the loader
at CreateProcess time; a synthetic 64 MB-`.text` EXE, BIGTEXT.EXE, was charged 5.7 MB per process).
Question: **is a loaded DLL charged the same, more, or ~0?** i.e. would splitting the 144 MB
LADYBIRD.EXE into a small EXE + big shared DLL(s) avoid paying that charge in every process?

## Setup

- VM: `win95net.qcow2` copy → `win95vm/dllprobe/dll.qcow2`, 64 MB, `-cpu pentium`, cirrus, IDE
  vvfat share at D: (`win95vm/dllprobe/share/`), serial → `/tmp/vmserial-dll.log`.
  QEMU: `-m 64 -cpu pentium -vga cirrus -hda …/dll.qcow2 -drive file=fat:rw:…/dllprobe/share,format=raw,if=ide -serial file:/tmp/vmserial-dll.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`.
- Probes (same win95crt recipe as the MEMMON/probe builds, 0 CMOV):
  - `MEMMON.EXE` — prints `[0] load=…% phys:availK/totalK pagefile:availK/totalK virtual:…`
    (`commit used` below = `dwTotalPageFile − dwAvailPageFile`).
  - `SMALL.EXE` — tiny exe that just `Sleep(60000)` (baseline for a bare sleeping process).
  - `DLLHOST.EXE` — `LoadLibraryA("D:\\BIGTEXT.DLL")`, `Sleep(60000)`, `FreeLibrary`, exit (52 KB, no output).
  - `DLLHOST2.EXE` — same, but prints `LoadLibraryA(path) -> h=… err=…` to stdout (redirected to COM1)
    and the sleep can be overridden by argv[2].
- **BIGTEXT.DLL** (the supplied one, kept as `dllprobe/orig/BIGTEXT.DLL`): 67,193,129 B,
  `.text` 0x04001430 (64 MB + 5 KB), **imports KERNEL32.dll + msvcrt.dll**. Stock Win95 has no
  `msvcrt.dll`, and indeed `LoadLibraryA(D:\BIGTEXT_OLD.DLL) -> h=00000000 err=1157`
  (ERROR_DLL_NOT_FOUND; silent, no dialog).
  → rebuilt as `BIGTEXT_SAFE.DLL` (copied to share/`BIGTEXT.DLL`, 67,113,949 B): same 64 MB
  `.text` padding (`.space 67108864, 0x90`), entry `DllMainEntry` = `mov eax,1; ret 12`,
  `.text` 0x0400000c, ImageBase 0x68000000, **no imports, no relocations, exports DllMainEntry/_pad_big**.
  Loads successfully: `LoadLibraryA(D:\BIGTEXT.DLL) -> h=68000000 err=126` (h == ImageBase).

## Readings (commit used = total pagefile − avail pagefile; total = 1,691,904 K)

Session 2 (fresh boot; `memmon.exe 20` run via Start→Run as a visible console, read off the screen
because a second concurrent `> COM1` redirect hits a DOS write fault — see notes):

| state | pagefile avail/total (K) | commit used (K) | delta | load% | source |
|---|---:|---:|---:|---:|---|
| idle desktop (baseline) | 1691904 / 1691904 | 0 | – | 15 | `mem.bat` → COM1 |
| 1× `DLLHOST2` + `BIGTEXT.DLL` loaded | 1685176 / 1691904 | **6,728** | **+6,728 K = 6.57 MB** | 66 | screenshot 33 |
| after that host exited | 1691904 / 1691904 | 0 | 0 | 15 | screenshot 35 |
| 1× `DLLHOST2` + DLL (repeat) | 1685164 / 1691904 | **6,740** | **+6,740 K = 6.58 MB** | 66 | screenshot 36 |
| 2× `DLLHOST2` (same DLL) | 1684308 / 1691904 | **7,596** | **+856 K = 0.84 MB for the 2nd process** | 67 | screenshot 37 |
| after aborting the stuck 2nd host | 1691904 / 1691904 | 0 | 0 | 16 | screenshot 40 |
| `BIGTEXT_OLD.DLL` (msvcrt import) | – | – | LoadLibrary fails, err 1157 | | COM1 log |

Session 1 (first boot, same DLL, `mem.bat` redirected to COM1 all the time — the redirect worked
while the first `DLLHOST` had not yet written anything):

| state | pagefile avail/total (K) | commit used (K) | delta |
|---|---:|---:|---:|
| idle desktop (baseline) | 1691904 / 1691904 | 0 | – |
| `SMALL.EXE` sleeping (60 s) | 1691904 / 1691904 | 0 | **0** |
| 1× `DLLHOST` + `BIGTEXT.DLL` | 1685296 / 1691904 | **6,608** | **+6,608 K = 6.45 MB** |
| 2× `DLLHOST` (same DLL) | 1684436 / 1691904 | **7,468** | **+860 K = 0.84 MB for the 2nd process** |
| after host 1 exited (host 2 still alive) | 1685272 / 1691904 | **6,632** | back to ~6.5 MB |
| after both exited | 1691904 / 1691904 | 0 | 0 |

The 2nd `DLLHOST`'s `> COM1` write faulted (DOS prompt) in the 2-host step, but it had already
returned from `LoadLibraryA` and the commit went up by 856 K (taskbar showed 2× DLLHOST windows,
load 67%), so the DLL was loaded in the second process. Aborting the prompt terminated the process
and the commit returned to 0.

## Comparison with the EXE numbers from MEMPROF-win95.md

| image | what | file | charge |
|---|---|---|---:|
| `BIGTEXT.EXE` | 64 MB `.text` exe, 0 imports needed beyond CRT | 67 MB | **5,876 K = 5.7 MB per process** (LPROBE, suspended) |
| `G_big.EXE` | 150 MB `.rdata` exe | 157 MB | 5,940 K = 5.8 MB per process |
| `A_rodata`/`B_data`/`C_bss`/`D_section` | 32 MB each | 34 MB / 52 KB | 0 |
| `BIGTEXT.DLL` | 64 MB `.text` DLL, first process | 67 MB | **6,608–6,740 K = 6.45–6.58 MB (once)** |
| same DLL, 2nd process | | | **856–860 K = 0.84 MB** |
| `LADYBIRD.EXE` | 158 MB image (real browser) | 144 MB | 50–55 MB **per process** (LPROBE/kill test) |

## Conclusion

**Yes, Win95 treats DLL image pages as shared and EXE image pages as per-process.**

1. The first process that loads the 64 MB-`.text` DLL is charged ~6.5 MB commit — about the same as
   the 64 MB-`.text` EXE (5.7 MB), so a DLL's first load is *not* free.
2. But the charge happens **once system-wide**: a second process loading the same DLL adds only
   **~0.84 MB**, and the ~6.5 MB stays charged while any process maps it (6,632 K with one of two
   hosts left) and is released when the last one unloads (0 K).
3. An EXE is different: every process that maps it pays its charge (BIGTEXT.EXE 5.7 MB *per
   process*; LADYBIRD.EXE 50–55 MB *per process*).

For the 64 MB machine: with 4 Ladybird processes the loader charge is 4 × ~50 MB = ~200 MB today.
If the bulk of the image (the 83 MB `.text` and the large read-only data) lived in one or more DLLs
loaded by all four processes, Win95 would charge the DLL's loader charge **once** (order of the
first-load number, e.g. like the ~6.5 MB / 64 MB ratio, plus the real image's own overhead) instead
of four times; the remaining per-process cost would be only the small exe plus a ~0.8 MB-per-process
DLL-mapping overhead rather than ~50 MB. This is exactly the lever for the "small exe + DLLs" idea.

Caveats:
- The ~0.84 MB per additional process is measured with a trivial DLL+host; the real split needs its
  own measurement (and whether LADYBIRD's 50 MB charge decomposes the same way as the synthetic
  64 MB `.text` — MEMPROF showed ~half of the 50 MB tied to `.text` VirtualSize).
- Loader commit is only part of the 220 MB: heaps were 15.6 MB for 4 processes; DLLs also mean
  PIC/import-table work (each DLL needs its own relocs/GOT if old-style), and the 4 processes must
  still communicate (they already do).
- The measured commit includes only `GlobalMemoryStatus` pagefile accounting; other limits (GDI/USER
  heaps, address space) are separate.

## Notes / gotchas for future probes

- A second concurrent DOS `> COM1` redirect (e.g. another `*.bat` writing to COM1 while a previous
  batch's program still has COM1 open) can fail with `Write fault error writing device COM1.
  Abort, Retry, Ignore, Fail?`. Workaround: run `d:\memmon.exe 20` via Start→Run without
  redirection and read the line from a screenshot (it stays up 10 s), or only have one COM1 writer.
- The supplied `BIGTEXT.DLL` imports `msvcrt.dll` (absent on Win95) → rebuild any probe DLL with
  `-nostdlib` or the win95crt recipe (MSVCRT40), as done here.
- QEMU's vvfat share is snapshotted at start: restart QEMU to pick up new files in the share.
- Boot takes ~70 s (BIOS + ScanDisk after a hard quit + password dialogs): Enter at “Enter Network
  Password”, Esc at “Set Windows Password”.

## Files

- This report: `/workspace/port/DLLPROBE-win95.md`
- VM + share: `/workspace/win95vm/dllprobe/` (`dll.qcow2`, `share/`, `orig/`, `serial-session1.txt`,
  `serial-session2.log`, `readings-session2.txt`, `dllhost2.c`, `dllexp.s`, `BIGTEXT_SAFE.DLL`)
- Screenshots: `/workspace/port/screenshots-win95/dllprobe-*.png` (33 = 1 host, 36 = 1 host repeat,
  37 = 2 hosts, 35/40 = baseline 0, 41 = old DLL test, 11/12 = DLLHOST windows, 03 = ScanDisk)
