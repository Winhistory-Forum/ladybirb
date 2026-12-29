# BUILD4-CHECK-win95 — acceptance + memory check of build 4 (2026-12-27)

**Verdict: PASS.** Build 4 works on the 64 MB / Pentium (`-cpu pentium`) Win95 OSR2 VM
exactly like build 2 (about:blank, about:settings, https://example.com all render), and
it uses **~54 MB less page-file commit**: **274.2 MB → 220.0 MB** after about:blank
(−19.8 %), 291.6 MB → 237.0 MB after about:settings + https://example.com, and the
spare WebContent process is gone: **4 LADYBIRD.EXE processes instead of 5**.

## Build under test

- Package: `/workspace/dist/ladybird-win95-alpha.zip`, 54,213,331 B,
  sha256 `458119b0cbc45a9659a56f220fbcee671cc857b99df1212b45ad834d0a3f4d5e`
- `ladybird-win95-alpha/LADYBIRD.EXE` inside: 144,041,486 B,
  sha256 `c33bb6dba599ddd4986dec1d1ffd902253502869a795be8734b25f5b2ec69b16`
- New in build 4 vs the last accepted (build 2, exe `188b32bd…`):
  (a) `pthread_create` failure → sleep 100 ms, trim working set, retry up to 30×;
  (b) no spare WebContent process on Win95;
  (c) fuller `pthread_create` diagnostics.

## Setup

- Share (D:): `/workspace/win95vm/build4check/share/` — the zip extracted in place:
  `D:\ladybird-win95-alpha\{LADYBIRD.EXE, RUN.BAT, README.TXT, …, share\Lagom\… (62 files)}`,
  plus `MEMMON.EXE`, `MEMPROF.EXE`, `mem.bat` (`d:\memmon.exe > COM1`),
  `prof.bat` (`d:\memprof.exe > COM1`) in the share root.
- VM: copy of `win95net.qcow2` → `/workspace/win95vm/build4check/check.qcow2`.
  QEMU: `-m 64 -cpu pentium -vga cirrus -hda check.qcow2
  -drive file=fat:rw:/workspace/win95vm/build4check/share,format=raw,if=ide -display none
  -monitor unix:/tmp/qm-b4.sock,server,nowait -qmp unix:/tmp/qmp-b4.sock,server,nowait
  -serial file:/tmp/vmserial-b4.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`
- Boot: ScanDisk (dirty image) fixed one damaged `C:\LADY\LADYBIRD\LADYBIRD\LADYBI~2.DB`;
  in the "Create Undo Disk" dialog the **S** key = Skip Undo; "There is no disk in drive A"
  → OK; then "Enter Network Password" Enter, "Set Windows Password" Esc → desktop.
- Launch: Run dialog (`Ctrl+Esc` → R) → `d:\ladybird-win95-alpha\ladybird.exe about:blank`.
  Console first lines (screenshot `b4-launch-console-first-lines.png`):

      Unable to set console mode
      52.479 … Core::System::open: 'D:\LADYBIRD-WIN95-ALPHA/Ladybird/Settings.json' (flags 80) failed: No such file or directory
      Unable to set console mode

  (normal first-run read; config dir is next to the exe because the exe was started
  directly, not via RUN.BAT). No "Resource root … does not exist", no "Failed to load
  content filters". Browser window `about:blank - Ladybird` came up ~21 s after Enter.

## Memory numbers (GlobalMemoryStatus via MEMMON.EXE → COM1)

| State | load | avail phys | total phys | avail pagefile | total pagefile | commit used |
|---|---|---|---|---|---|---|
| desktop after login (build 4) | 15% | 47,100 K | 64,924 K | 1,691,904 K | 1,691,904 K | 0 |
| + about:blank up (build 4) | 100% | 4,532 K | 64,924 K | 1,466,640 K | 1,691,904 K | **225,264 K (220.0 MB)** |
| + about:settings, https://example.com (build 4) | 100% | 216 K | 64,924 K | 1,449,184 K | 1,691,904 K | **242,720 K (237.0 MB)** |

Build 2, same VM/RAM (MEMPROBE-win95.md) for comparison:

| State | load | avail phys | commit used |
|---|---|---|---|
| desktop | 15% | 47,112 K | 0 |
| + about:blank | 100% | 2,328 K | 280,832 K (274.2 MB) |
| + about:settings | 100% | 0 K | 292,504 K (285.6 MB) |
| + https://example.com | 100% | 400 K | 298,636 K (291.6 MB) |

**Delta after about:blank: −55,568 K = −54.3 MB commit (−19.8 %), +2,204 K more free
physical RAM (2.3 → 4.5 MB). Delta after settings+https: −55,916 K = −54.6 MB.** The
per-process heap sum went 21,706 K → 15,595 K (the 6,110 K-heap process is gone).

Raw serial lines (exact, `/workspace/win95vm/build4check/serial-b4.log`):

```
[0] load=15% phys:47100K/64924K pagefile:1691904K/1691904K virtual:2088128K/2093056K
[0] load=100% phys:4532K/64924K pagefile:1466640K/1691904K virtual:2088128K/2093056K
MEM load=100% phys:3816K/64924K pagefile:1466472K/1691904K
[0] load=100% phys:216K/64924K pagefile:1449184K/1691904K virtual:2088128K/2093056K
```

## MEMPROF.EXE — processes after about:blank (4 LADYBIRD.EXE, not 5)

```
pid=4290785799 heap=1379K blocks=1996 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE
pid=4290826979 heap=2038K blocks=4388 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE
pid=4290837135 heap=2047K blocks=2056 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE
pid=4290844123 heap=10131K blocks=29693 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE
```

(The other lines are the usual KERNEL32/MSGSRV32/MPREXE/EXPLORER/SYSTRAY/WINOA386/MEMPROF —
full output in the serial log.) Build 2's MEMPROF (memprof serial, same 64 MB VM) showed a
5th LADYBIRD line `heap=6110K blocks=10663` — the spare WebContent — which is now absent.
Heaps of the remaining four match build 2 (1380/2038/2047/10131 K).

## Rendering checks (all as in build 2)

- **about:settings** (screenshot `b4-about-settings.png`): title `Settings - Ladybird`,
  tab `Settings`, heading "Ladybird Settings", "General" card, "New Tab Page URL" =
  `about:newtab`, "Default Zoom Level" dropdown — same known pre-existing JS-population
  gap as build 2 (dropdown empty, no logo); CSS + scrollbar drawn → theme/CSS loaded.
- **https://example.com** (screenshot `b4-https-example-com.png`): title `Example Domain -
  Ladybird`, SVG logo, body text, links; pixel-identical to the accepted
  `nocmov-https-example-com.png` (HTTPS via embedded CA bundle, no `--certificate`).
- **Console** (screenshot `b4-console-colorschemes.png`): the known harmless
  `Core::System::open: '/res/color-schemes/Default.ini' … No such file or directory` flood
  after navigation (same as build 2); no errors, no VERIFICATION FAILED / UD2 crash.
- No crash / GPF dialog during the whole session (~2 min after launch).

## Files

- This report: `/workspace/port/BUILD4-CHECK-win95.md`
- Screenshots: `/workspace/port/screenshots-win95/b4-*.png` —
  `b4-desktop-after-boot.png`, `b4-launch-console.png`,
  `b4-launch-console-first-lines.png` (2× crop), `b4-about-blank.png`,
  `b4-about-settings.png`, `b4-https-example-com.png`, `b4-console-colorschemes.png`
- Serial log: `/workspace/win95vm/build4check/serial-b4.log`; VM disk
  `/workspace/win95vm/build4check/check.qcow2`; share `/workspace/win95vm/build4check/share/`
- QEMU was stopped with monitor `quit` at the end; the VM disk is left as-is for reuse.

