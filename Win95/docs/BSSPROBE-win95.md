# BSSPROBE-win95 — does Windows 95 commit a program's untouched .bss at load? (2026-12-27)

Question (from the memory probe, `MEMPROBE-win95.md`): the Ladybird .bss is 17.5 MB
(FFmpeg `ff_tx_tab_*` tables, never touched unless audio/video transforms run). Windows 95
runs 4 Ladybird processes = 70 MB of such .bss. **Does Win95 charge untouched .bss against
RAM / commit at load time?** If yes, shrinking the .bss would be a big win for the 64 MB box.

## Answer: NO

On Windows 95 OSR2 (4.00.1111, QEMU `-m 64 -cpu pentium`), a process with a **16 MB
zero-initialised `.bss` that is never touched** costs exactly the same as one without it:

- **commit (GlobalMemoryStatus pagefile avail)**: unchanged (`1691840K/1691840K` → 0 used)
- **available physical memory**: unchanged within noise (−52 K = 0.05 MB)
- a bare Win95 console process costs ~870 K of physical memory with or without the 16 MB bss
- the process-exit baseline returns to the idle value

Caveat: `MEMORYSTATUS.dwMemoryLoad` (the "memory load=NN%" field) **does** react to the
.bss: +13 percentage points per 16 MB instance (15% → 28% → 41% with two instances, back
to 15% after exit). That is a Win95 heuristic counting the image's virtual size — it is not
commit and not RAM. So in Ladybird's "`memory load=100% avail=0MB`" diagnostic, the
**avail=0MB** part is the real signal; the load% part is inflated by the .bss.
Shrinking the 17.5 MB .bss would therefore **not** free any of the ~274 MB commit or the
physical RAM that the 64 MB machine ran out of.

## Test programs

`/workspace/win95vm/tests/bigbss.c`, built twice with the MEMMON recipe (Pentium-safe,
MSVCRT40 import lib):

    i686-w64-mingw32-gcc -Os -march=pentium -mtune=pentium -mno-mmx -mno-sse -mno-sse2 \
      -D_WIN32_WINNT=0x0400 -DWINVER=0x0400 -DBIGBSS_MB=<0|16> \
      -Wl,--major-subsystem-version,4,--minor-subsystem-version,0 \
      -Wl,--major-os-version,4,--minor-os-version,0 \
      -static -L/workspace/port/nocmov/lib -L/workspace/ladybird95/build/win95crt -o <out> \
      bigbss.c /workspace/ladybird95/src/win95crt.c /workspace/ladybird95/src/win95compat.c \
      -luser32 -lkernel32

| file | MB | .bss (PE) | sha256 |
|---|---|---|---|
| `SMALL.EXE` (`-DBIGBSS_MB=0`) | 0 | `0x000000b4` | `f1ae3be5ac3aeb44614714fb8efb06d0f9e2e4846899ce9fd780596e305da95d` |
| `BIGBSS.EXE` (`-DBIGBSS_MB=16`) | 16 | `0x010000c0` | `eacd1cf569c61d53ff2143f983156d2490c476acc4ef9e42e1b88098d10e69c4` |
| `MEMMON.EXE` | – | – | `5e7ffbbbb495b932d92d68ec1db3ca34fdb475b60af64e1cf25b78103aaf33da` |

Both: 0 CMOV/SSE/MMX (objdump), imports only KERNEL32.dll + MSVCRT40.dll.
`main()` is `Sleep(60000); return bigbss[0];` — the volatile array is only read *after*
the sleep, i.e. it is untouched while we measure.

**The prepared `tests/SMALL.EXE` / `tests/BIGBSS.EXE` did not work as shipped**: they
imported `msvcrt.dll` (→ "A required .DLL file, MSVCRT.DLL, was not found.") and contained
2 `cmov` instructions from the mingw runtime. The copies now in `tests/`, `bssprobe/SMALL.EXE`,
`bssprobe/BIGBSS.EXE` are the rebuilt ones above.

## Setup

- Disk: copy of `win95vm/memprobe/memprobe.qcow2` → `win95vm/bssprobe/bssprobe.qcow2`.
- Share: `win95vm/bssprobe/share/` (copy of memprobe share minus LADYBIRD.EXE) with
  `MEMMON.EXE`, `SMALL.EXE`, `BIGBSS.EXE` and bats:
  - `mema.bat`/`memb.bat`/`memc.bat`/`memd.bat`: `echo ===X=== > COM1` + `d:\memmon.exe > COM1`
  - `small.bat`: `d:\SMALL.EXE`; `big.bat`: `d:\BIGBSS.EXE`
- QEMU: `-m 64 -cpu pentium -vga cirrus -hda bssprobe.qcow2
  -drive file=fat:rw:...,format=raw,if=ide -display none
  -monitor unix:/tmp/qm-bss.sock,server,nowait -qmp unix:/tmp/qmp-bss.sock,server,nowait
  -serial file:/tmp/vmserial-bss.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`
- Boot: ScanDisk appeared (memprobe image was quit unclean) → cancelled with `d` + Enter;
  "Enter Network Password" → Enter; "Set Windows Password" → Esc; desktop.
- Measurements via Run dialog: `Ctrl+Esc` → `R` → `d:\<bat>` → Enter. Each bat writes one
  `GlobalMemoryStatus` line to COM1 → `/tmp/vmserial-bss.log` (`bssprobe/serial-bss.log`).
  ("load=NN%" is `MEMORYSTATUS.dwMemoryLoad`; `phys`, `pagefile`, `virtual` are
  dwAvail…/dwTotal… in K. Commit used = totalPageFile − availPageFile.)

## Raw serial log (exact)

```
===A===
[0] load=15% phys:47148K/64924K pagefile:1691840K/1691840K virtual:2088128K/2093056K
===B===
[0] load=15% phys:46276K/64924K pagefile:1691840K/1691840K virtual:2088128K/2093056K
===C===
[0] load=28% phys:46224K/64924K pagefile:1691840K/1691840K virtual:2088128K/2093056K
===D===
[0] load=15% phys:47064K/64924K pagefile:1691840K/1691840K virtual:2088128K/2093056K
===C===
[0] load=41% phys:45336K/64924K pagefile:1691840K/1691840K virtual:2088128K/2093056K
===D===
[0] load=15% phys:46996K/64924K pagefile:1691840K/1691840K virtual:2088128K/2093056K
```

(The second `===C===` is a follow-up with **two** BIGBSS instances; the second `===D===`
the baseline after both exited. The log uses the same bat four times.)

## Results

| step | state | load | avail phys | total phys | avail pagefile | total pagefile | commit used |
|---|---|---|---|---|---|---|---|
| A | idle desktop (after login) | 15% | 47,148 K | 64,924 K | 1,691,840 K | 1,691,840 K | 0 |
| B | + 1× SMALL.EXE (no big bss) | 15% | 46,276 K | 64,924 K | 1,691,840 K | 1,691,840 K | 0 |
| C | + 1× BIGBSS.EXE (16 MB untouched bss) | 28% | 46,224 K | 64,924 K | 1,691,840 K | 1,691,840 K | 0 |
| D | after exit | 15% | 47,064 K | 64,924 K | 1,691,840 K | 1,691,840 K | 0 |
| C′ | + **2×** BIGBSS.EXE | 41% | 45,336 K | 64,924 K | 1,691,840 K | 1,691,840 K | 0 |
| D′ | after exit | 15% | 46,996 K | 64,924 K | 1,691,840 K | 1,691,840 K | 0 |

Deltas:

- **B − A** (cost of a bare console process + console window): phys **−872 K**, commit **0**,
  load 0.
- **C − B** (cost of 16 MB untouched .bss): phys **−52 K** (≈0, noise; other baselines drift
  by 80–150 K between runs), commit **0**, load **+13 points**.
- **C′ − B** (two BIGBSS): phys −940 K for two (≈470 K each; same order as the 872 K of one
  SMALL — i.e. console/process overhead only), commit **0**, load **+26 points** (linear).
- **D − A** / **D′ − A**: phys within 84–152 K of the idle baseline → no leak, all freed.
- `totalPageFile` is identical (1,691,840 K) in every line; `virtual` (2,088,128 K avail of
  2,093,056 K) is identical in every line — no swap growth and no address-space change.

## Conclusion

1. Windows 95 does **not** commit a PE image's zero-fill (.bss) pages at load. They are
   demand-zero; an untouched 16 MB .bss costs **0 commit, ~0 RAM** (52 K noise).
2. `dwMemoryLoad` is inflated by the .bss (+13 points per 16 MB on a 64 MB machine) and
   reverts when the process exits — it is a heuristic, not memory usage.
3. Therefore shrinking Ladybird's 17.5 MB `.bss` (FFmpeg `ff_tx_tab_*`) would **not**
   recover the 274 MB commit / the last MBs of physical RAM at 64 MB. (It would only lower
   the misleading `memory load=NN%` in the pthread_create diagnostic; for 4 processes ×
   17.5 MB it could add ≈+55 points of load%.) That is a diagnostic cleanup, not a fix
   for the 64 MB limit.

## Files

- Report: `/workspace/port/BSSPROBE-win95.md`
- Working dir: `/workspace/win95vm/bssprobe/` — `bssprobe.qcow2`, `share/` (all bats +
  exes), `SMALL.EXE`, `BIGBSS.EXE`, `serial-bss.log`, `screens/`:
  `01-small-running.png`, `02-bigbss-running.png`, `03-small-plus-memb.png`,
  `04-two-bigbss.png`, `05-two-bigbss-plus-memc.png`
- Shared tests updated: `/workspace/win95vm/tests/SMALL.EXE`, `tests/BIGBSS.EXE`
  (rebuilt, Pentium-safe, MSVCRT40 import lib)
- QEMU was quit via monitor `quit` at the end.

