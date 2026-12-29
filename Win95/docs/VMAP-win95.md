# VMAP-win95 — where does the ~220 MB commit of the running Ladybird really live? (2026-12-27)

**Answer: it is dominated by the single shared 144 MB `LADYBIRD.EXE` image, not by heaps and not by
four separate copies of the exe.** Each of the four `LADYBIRD.EXE` processes has the whole image
committed in its address space (158,576 K = `SizeOfImage` 0x09ADC000, including 17.9 MB `.bss`), but the
image is shared: three redundant copies (435,036 K) are *not* in the global commit. Of the
**225,336 K (220.1 MB)** that GlobalMemoryStatus reports at `about:blank`, roughly
**145 MB is the shared image counted once**, **~54 MB is per-process copy-on-write image data**
(4 x 13.6 MB of dirtied `.data`/`.rodata`/`.bss`), **~23 MB is real heap/stack private**, and ~3 MB is
the rest of the desktop. Real heap growth is what moves the total: `about:settings` adds 11.4 MB, all of
it in the WebContent process, and the global commit rises by exactly that (+11.6 MB).

## Setup

- VM: copy of `win95net.qcow2` -> `/workspace/win95vm/vmap/vmap.qcow2`; QEMU `-m 64 -cpu pentium
  -vga cirrus -hda vmap.qcow2 -drive file=fat:rw:/workspace/win95vm/vmap/share,format=raw,if=ide
  -display none -monitor unix:/tmp/qm-vmap.sock,server,nowait -qmp unix:/tmp/qmp-vmap.sock,server,nowait
  -serial file:/tmp/vmserial-vmap.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`
- Share (D:), `/workspace/win95vm/vmap/share/`: `/workspace/dist/ladybird-win95-alpha.zip` extracted in
  place -> `D:\ladybird-win95-alpha\LADYBIRD.EXE` (build 4, sha256 `c33bb6dba599ddd4986dec1d1ffd902253502869a795be8734b25f5b2ec69b16`),
  plus `VMAP.EXE`, `VMAP2.EXE`, `MEMMON.EXE`, `vmap.bat` (`d:\vmap.exe > COM1`), `vmap2.bat`
  (`d:\vmap2.exe > COM1`), `lady.bat` (`d:\ladybird-win95-alpha\LADYBIRD.EXE %* about:blank`).
  Launch via Start -> Run (`Ctrl+Esc`, `R`).
- Probes:
  - `VMAP.EXE` (the probe from the task brief, 87,392 B, 0 cmov/xmm): prints the `MEM` line and one
    line per process: committed bytes by `MEMORY_BASIC_INFORMATION.Type` (private/image/mapped) +
    reserve. **It stops at 0x80000000** (below-2 GB user area only).
  - `VMAP2.EXE` (new, written for this task: `/workspace/win95vm/vmap/vmap2.c`, 89,430 B, built with
    the MEMMON recipe `-march=pentium -mno-mmx -mno-sse -mno-sse2`, 0 cmov/xmm): scans the whole
    4 GB address space, splits each LADYBIRD process into the image range `[0x400000, 0x400000 +
    SizeOfImage)` (**inimage**) and everything else (**outimage**), prints the biggest regions in each
    bucket (base+size, protect, type) and the raw Type/Protect histograms.
- Two boots:
  - **Run 1** (VMAP.EXE): boot (ScanDisk fixed the known `C:\LADY\...\LADYBI~2.DB` damage, Skip Undo),
    `d:\vmap.bat` at the desktop, `d:\lady.bat`, `d:\vmap.bat` after `about:blank`, `Ctrl+L`
    `about:settings`, `d:\vmap.bat` again. Then a clean shutdown was attempted: it hung at
    "Please wait while your computer shuts down." (after End Task on LADYBIRD) -> monitor `quit`.
  - **Run 2** (VMAP2.EXE added to the share): boot was clean (no ScanDisk, disk was flushed by the
    shutdown), `d:\lady.bat`, `d:\vmap2.bat` at `about:blank`, `Ctrl+L` `about:settings`,
    `d:\vmap2.bat` again, monitor `quit`.
- NB: the after-`vmap` quirk still applies — after a `.bat` console closes the browser loses focus;
  one `Alt+Tab` brings it back before `Ctrl+L`.

## Raw VMAP.EXE output (run 1, below 2 GB)

### baseline: Win95 desktop before Ladybird

```
MEM load=15% phys:47108K/64924K pagefile:1691904K/1691904K
pid=4291810171 name=C:\WINDOWS\SYSTEM\KERNEL32.DLL commit: private=44K image=0K mapped=0K reserve=4436K
pid=4294966275 name=C:\WINDOWS\SYSTEM\MSGSRV32.EXE commit: private=68K image=0K mapped=0K reserve=1020K
pid=4294962335 name=C:\WINDOWS\SYSTEM\MPREXE.EXE commit: private=488K image=0K mapped=0K reserve=4760K
pid=4290785787 name=C:\WINDOWS\EXPLORER.EXE commit: private=1276K image=0K mapped=0K reserve=3524K
pid=4290802275 name=C:\WINDOWS\SYSTEM\SYSTRAY.EXE commit: private=884K image=0K mapped=0K reserve=2316K
pid=4290800967 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12K image=0K mapped=0K reserve=1076K
pid=4290792699 name=D:\VMAP.EXE commit: private=544K image=0K mapped=0K reserve=4448K
```

### after `about:blank` (4 LADYBIRD.EXE processes)

```
MEM load=100% phys:4416K/64924K pagefile:1466568K/1691904K
pid=4291810171 name=C:\WINDOWS\SYSTEM\KERNEL32.DLL commit: private=44K image=0K mapped=0K reserve=4436K
pid=4294966275 name=C:\WINDOWS\SYSTEM\MSGSRV32.EXE commit: private=68K image=0K mapped=0K reserve=1020K
pid=4294962335 name=C:\WINDOWS\SYSTEM\MPREXE.EXE commit: private=464K image=0K mapped=0K reserve=2480K
pid=4290785787 name=C:\WINDOWS\EXPLORER.EXE commit: private=1276K image=0K mapped=0K reserve=3524K
pid=4290802275 name=C:\WINDOWS\SYSTEM\SYSTRAY.EXE commit: private=884K image=0K mapped=0K reserve=2316K
pid=4290786487 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12K image=0K mapped=0K reserve=1076K
pid=4290792699 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=161784K image=0K mapped=0K reserve=5064K
pid=4290827467 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=161804K image=0K mapped=0K reserve=5044K
pid=4290838195 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=161544K image=0K mapped=0K reserve=5304K
pid=4290844167 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=171936K image=0K mapped=0K reserve=27936K
pid=4290849335 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12K image=0K mapped=0K reserve=1076K
pid=4290848063 name=D:\VMAP.EXE commit: private=544K image=0K mapped=0K reserve=4448K
```

### after `about:settings`

```
MEM load=100% phys:0K/64924K pagefile:1454988K/1691904K
pid=4291810171 name=C:\WINDOWS\SYSTEM\KERNEL32.DLL commit: private=44K image=0K mapped=0K reserve=4436K
pid=4294966275 name=C:\WINDOWS\SYSTEM\MSGSRV32.EXE commit: private=68K image=0K mapped=0K reserve=1020K
pid=4294962335 name=C:\WINDOWS\SYSTEM\MPREXE.EXE commit: private=464K image=0K mapped=0K reserve=2480K
pid=4290785787 name=C:\WINDOWS\EXPLORER.EXE commit: private=1276K image=0K mapped=0K reserve=3524K
pid=4290802275 name=C:\WINDOWS\SYSTEM\SYSTRAY.EXE commit: private=884K image=0K mapped=0K reserve=2316K
pid=4290786487 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12K image=0K mapped=0K reserve=1076K
pid=4290792699 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=161788K image=0K mapped=0K reserve=5060K
pid=4290827467 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=161804K image=0K mapped=0K reserve=5044K
pid=4290838195 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=161664K image=0K mapped=0K reserve=7360K
pid=4290844167 name=D:\LADYBIRD-WIN95-ALPHA\LADYBIRD.EXE commit: private=183352K image=0K mapped=0K reserve=37896K
pid=4290859651 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12K image=0K mapped=0K reserve=1076K
pid=4290850711 name=D:\VMAP.EXE commit: private=544K image=0K mapped=0K reserve=4448K
```

## Raw VMAP2.EXE output (run 2, whole address space + image split)

### after `about:blank`

```
MEM load=100% phys:7052K/64924K pagefile:1466496K/1691904K
pid=4291808587 name=C:\WINDOWS\SYSTEM\KERNEL32.DLL commit: private=12216K image=0K mapped=0K reserve=43392K
pid=4294959667 name=C:\WINDOWS\SYSTEM\MSGSRV32.EXE commit: private=12240K image=0K mapped=0K reserve=39976K
pid=4294963887 name=C:\WINDOWS\SYSTEM\MPREXE.EXE commit: private=12636K image=0K mapped=0K reserve=41436K
pid=4290782707 name=C:\WINDOWS\EXPLORER.EXE commit: private=13448K image=0K mapped=0K reserve=42480K
pid=4290800723 name=C:\WINDOWS\SYSTEM\SYSTRAY.EXE commit: private=13056K image=0K mapped=0K reserve=41272K
pid=4290804671 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12184K image=0K mapped=0K reserve=40032K
LADYBIRD pid=4290806959 commit=173956K [inimage=158576K outimage=15380K] sizeOfImage=158576K base=00400000 reserve: in=0K out=44020K
  types: 20000=173956K  protect: 2=115392K 4=58560K 1=4K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C55000+12K(p2) 09C54000+4K(p4) 09C58000+4K(p4)
  other: 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 83265000+816K(p4,t20000) 83331000+816K(p4,t20000) 82D74000+816K(p4,t20000) 0A330000+608K(p4,t20000) 82E7B000+580K(p4,t20000) 80003000+580K(p4,t20000)
LADYBIRD pid=4290824939 commit=173976K [inimage=158576K outimage=15400K] sizeOfImage=158576K base=00400000 reserve: in=0K out=44000K
  types: 20000=173976K  protect: 2=115392K 4=58580K 1=4K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C55000+12K(p2) 09C54000+4K(p4) 09C58000+4K(p4)
  other: 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 83265000+816K(p4,t20000) 82D74000+816K(p4,t20000) 83331000+816K(p4,t20000) 0A330000+640K(p4,t20000) 80003000+580K(p4,t20000) 82645000+580K(p4,t20000)
LADYBIRD pid=4290830859 commit=173716K [inimage=158576K outimage=15140K] sizeOfImage=158576K base=00400000 reserve: in=0K out=44260K
  types: 20000=173716K  protect: 2=115380K 4=58332K 1=4K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C54000+20K(p4) 09C53000+4K(p2)
  other: 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 82D74000+816K(p4,t20000) 83265000+816K(p4,t20000) 83331000+816K(p4,t20000) 82645000+580K(p4,t20000) 80003000+580K(p4,t20000) 82E7B000+580K(p4,t20000)
LADYBIRD pid=4290841535 commit=184104K [inimage=158576K outimage=25528K] sizeOfImage=158576K base=00400000 reserve: in=0K out=66896K
  types: 20000=184104K  protect: 2=115380K 4=68712K 1=12K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C54000+20K(p4) 09C53000+4K(p2)
  other: 0A6B0000+4096K(p4,t20000) 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 0A330000+1028K(p4,t20000) 83265000+816K(p4,t20000) 83331000+816K(p4,t20000) 82D74000+816K(p4,t20000) 82645000+580K(p4,t20000)
pid=4290852035 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12184K image=0K mapped=0K reserve=40032K
pid=4290783483 name=D:\VMAP2.EXE commit: private=12812K image=0K mapped=0K reserve=43436K
```

### after `about:settings`

```
MEM load=100% phys:0K/64924K pagefile:1454928K/1691904K
pid=4291808587 name=C:\WINDOWS\SYSTEM\KERNEL32.DLL commit: private=12232K image=0K mapped=0K reserve=43380K
pid=4294959667 name=C:\WINDOWS\SYSTEM\MSGSRV32.EXE commit: private=12256K image=0K mapped=0K reserve=39964K
pid=4294963887 name=C:\WINDOWS\SYSTEM\MPREXE.EXE commit: private=12652K image=0K mapped=0K reserve=41424K
pid=4290782707 name=C:\WINDOWS\EXPLORER.EXE commit: private=13464K image=0K mapped=0K reserve=42468K
pid=4290800723 name=C:\WINDOWS\SYSTEM\SYSTRAY.EXE commit: private=13072K image=0K mapped=0K reserve=41260K
pid=4290804671 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12200K image=0K mapped=0K reserve=40020K
LADYBIRD pid=4290806959 commit=173976K [inimage=158576K outimage=15400K] sizeOfImage=158576K base=00400000 reserve: in=0K out=44004K
  types: 20000=173976K  protect: 2=115392K 4=58580K 1=4K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C55000+12K(p2) 09C54000+4K(p4) 09C58000+4K(p4)
  other: 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 83265000+816K(p4,t20000) 83331000+816K(p4,t20000) 82D74000+816K(p4,t20000) 0A330000+612K(p4,t20000) 82E7B000+580K(p4,t20000) 80003000+580K(p4,t20000)
LADYBIRD pid=4290824939 commit=173992K [inimage=158576K outimage=15416K] sizeOfImage=158576K base=00400000 reserve: in=0K out=43988K
  types: 20000=173992K  protect: 2=115392K 4=58596K 1=4K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C55000+12K(p2) 09C54000+4K(p4) 09C58000+4K(p4)
  other: 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 83265000+816K(p4,t20000) 82D74000+816K(p4,t20000) 83331000+816K(p4,t20000) 0A330000+640K(p4,t20000) 80003000+580K(p4,t20000) 82645000+580K(p4,t20000)
LADYBIRD pid=4290830859 commit=173852K [inimage=158576K outimage=15276K] sizeOfImage=158576K base=00400000 reserve: in=0K out=46304K
  types: 20000=173852K  protect: 2=115380K 4=58464K 1=8K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C54000+20K(p4) 09C53000+4K(p2)
  other: 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 82D74000+816K(p4,t20000) 83265000+816K(p4,t20000) 83331000+816K(p4,t20000) 82645000+580K(p4,t20000) 80003000+580K(p4,t20000) 82E7B000+580K(p4,t20000)
LADYBIRD pid=4290841535 commit=195524K [inimage=158576K outimage=36948K] sizeOfImage=158576K base=00400000 reserve: in=0K out=76792K
  types: 20000=195524K  protect: 2=115380K 4=80132K 1=12K
  image: 00400000+85376K(p2) 05760000+32588K(p4) 07733000+20128K(p2) 08ADB000+17888K(p4) 09C59000+2572K(p2) 09C54000+20K(p4) 09C53000+4K(p2)
  other: 0A6B0000+4096K(p4,t20000) 0BAE0000+4096K(p4,t20000) 0D000000+2664K(p4,t20000) 82A10000+1952K(p2,t20000) 800A5000+1048K(p4,t20000) 0A330000+1028K(p4,t20000) 0D334000+816K(p4,t20000) 82D74000+816K(p4,t20000)
pid=4290858187 name=C:\WINDOWS\SYSTEM\WINOA386.MOD commit: private=12200K image=0K mapped=0K reserve=40020K
pid=4290851283 name=D:\VMAP2.EXE commit: private=12828K image=0K mapped=0K reserve=43424K
```

## Table: the four LADYBIRD.EXE processes

### Run 1 — VMAP.EXE, below-2 GB scan (the plain probe from the brief)

`about:blank` (pid / private / image / mapped / reserve, K):

| pid | private K | image K | mapped K | reserve K |
|---|---:|---:|---:|---:|
| 4290792699 | 161,784 | 0 | 0 | 5,064 |
| 4290827467 | 161,804 | 0 | 0 | 5,044 |
| 4290838195 | 161,544 | 0 | 0 | 5,304 |
| 4290844167 | 171,936 | 0 | 0 | 27,936 |
| **sum** | **657,068** | 0 | 0 | 43,348 |

`about:settings` (same pids):

| pid | private K | image K | mapped K | reserve K |
|---|---:|---:|---:|---:|
| 4290792699 | 161,788 | 0 | 0 | 5,060 |
| 4290827467 | 161,804 | 0 | 0 | 5,044 |
| 4290838195 | 161,664 | 0 | 0 | 7,360 |
| 4290844167 | 183,352 | 0 | 0 | 37,896 |
| **sum** | **668,608** | 0 | 0 | 55,360 |

`image = 0` and `mapped = 0` everywhere is a Win95 quirk, see below.

### Run 2 — VMAP2.EXE, whole address space, split around the image (about:blank)

pid / commit (= inimage + outimage) / inimage (= the exe image range) / outimage (below 2 GB) /
reserve (K):

| pid | commit K | inimage K | outimage K | outimage below 2 GB K | reserve K |
|---|---:|---:|---:|---:|---:|
| 4290806959 | 173,956 | 158,576 | 15,380 | 3,208 | 44,020 |
| 4290824939 | 173,976 | 158,576 | 15,400 | 3,228 | 44,000 |
| 4290830859 | 173,716 | 158,576 | 15,140 | 2,968 | 44,260 |
| 4290841535 | 184,104 | 158,576 | 25,528 | 13,356 | 66,896 |

After `about:settings` (same pids): commit 173,976 / 173,992 / 173,852 / **195,524**; inimage 158,576 each;
outimage 15,400 / 15,416 / 15,276 / **36,948** -> outimage below 2 GB 3,228 / 3,244 / 3,104 / **24,776**.

`outimage` in this table includes the Win95 shared system arena above 2 GB: every process (also
KERNEL32.DLL, EXPLORER.EXE, ...) has the same **12,172 K** committed at the same addresses
(`82A10000+1952K`, `800A5000+1048K`, `83265000+816K`, `83331000+816K`, `82D74000+816K`, ...); the last
column subtracts it, and then matches run 1's `private - 158,576` exactly.

## What the numbers say

1. **Win95 never reports `MEM_IMAGE`.** For every committed region of every process (KERNEL32.DLL,
   EXPLORER.EXE, ..., LADYBIRD.EXE) `mbi.Type` comes back **0x20000 = MEM_PRIVATE**; `MEM_IMAGE`
   (0x1000000) and `MEM_MAPPED` (0x40000) never appear (VMAP2 `types:` line: `20000=<total>K`).
   So VMAP's `image=0 mapped=0` does not mean "no image"; the `private` bucket contains the exe image.
2. **Every LADYBIRD process has the whole image committed: inimage = 158,576 K = `SizeOfImage`
   0x09ADC000** (file 144,041,486 B = 140,665 K; the difference is section rounding + 17,888 K
   `.bss`). The image regions (all four processes identical):
   `00400000+85376K (p2)` `.text`; `05760000+32588K (p4)` `.data`+`.rodata`;
   `07733000+20128K (p2)` `.rdata`+`.eh_frame`; `08ADB000+17888K (p4)` `.bss`;
   `09C59000+2572K (p2)` `.reloc`; `09C54000/.09C55000/.09C58000` `.idata`/`.edata`/`.tls` (~20 K).
   (Win95 commits the complete image incl. `.bss` and even `.reloc` in every process.)
3. **Real non-image private is small**: 3,208 / 3,228 / 2,968 / 13,356 K at `about:blank` (the 4th
   process is WebContent). At `about:settings` the WebContent process grows by 11.4 MB (new 4 MB
   regions at `0A6B0000`, `0BAE0000`, `0D000000`), the other three by at most 136 K.
4. **The 4 address spaces add up to 660,372 K, the global commit is only 225,336 K.** GlobalMemoryStatus
   (VMAP line `pagefile:1466568K/1691904K`): commit used = total - avail = **225,336 K = 220.1 MB**
   at `about:blank`, **236,916 K = 231.4 MB** at `about:settings`. (The figure equals physUsed +
   swapUsed: 60,508 + 164,828 = 225,336.)
5. **Duplicates = 660,372 - 225,336 = 435,036 K = 3 x 145,012 K** — the same pages present in all four
   LADYBIRD address spaces but counted once. Since the four processes only share the exe, this is the
   shared image: of the 158,576 K image, **145,012 K is shared** and **13,564 K per process is unique**
   (copy-on-write copies of writable image data, i.e. `.data`/`.rodata`/`.bss` pages that each process
   dirtied).

## Conclusion — what makes up the ~220 MB at `about:blank`

| part | K | MB | source |
|---|---:|---:|---|
| shared exe image, counted once | 145,012 | 141.6 | derived: (sum of 4 address spaces - commit) / 3 |
| per-process copy-on-write image data (4 x 13,564) | 54,256 | 53.0 | 4 x (158,576 - 145,012) |
| real private outside the image (heaps/stacks of the 4 processes) | 22,760 | 22.2 | VMAP2: 3,208 + 3,228 + 2,968 + 13,356 |
| desktop processes + probe (below 2 GB) | 3,304 | 3.2 | VMAP1: 44 + 68 + 464 + 1,276 + 884 + 12 + 12 + 544 |
| **total** | **225,332** | **220.1** | matches the 225,336 K commit (4 K rounding) |

(If the 12,172 K shared system arena above 2 GB is also counted once by GlobalMemoryStatus, the same
225,408 K splits as 149,045 shared image + 38,124 COW (4 x 9,531) + 22,760 heaps + 12,172 arena +
3,304 desktop/probe. Both readings agree on the shape: **one copy of the exe image ~145-149 MB, COW
image data ~38-54 MB, real heaps only ~23 MB**.)

- **"Each LADYBIRD process has the 144 MB exe mapped" is true (158.6 MB each, 4 x = 634 MB of address
  space) but it is NOT 4 x commit** — 3 copies are shared (435 MB not charged).
- **The 220 MB is also not "just heaps"**: real heap/stack commit is 22.8 MB at `about:blank`
  (13.4 MB of it in WebContent) and 34.4 MB at `about:settings` (24.8 MB in WebContent).
- **The dominant term is the single 144 MB image itself** (145 MB shared + ~54 MB of per-process COW
  copies of its writable sections = ~200 MB), i.e. ~90 % of the 220 MB is image-related: the cost of
  the one-binary multicall build, not of JS/WASM/GC heaps.
- Practical levers if the 64 MB box must breathe: shrink the exe image (code/rodata; `.reloc` 2.5 MB,
  `.eh_frame` 8.9 MB, `.rodata` 32 MB, `.text` 85 MB) and/or the writable sections (`.bss` 17.9 MB,
  `.rodata` 32 MB are p4); the heap growth (11.4 MB per about:settings) is comparatively small.

## Files

- This report: `/workspace/port/VMAP-win95.md`
- Probe source / binary: `/workspace/win95vm/vmap/vmap2.c`, `/workspace/win95vm/vmap/VMAP2.EXE`
- Logs: `/workspace/win95vm/vmap/logs/` — `baseline.log` (VMAP desktop), `about-blank.log`,
  `about-settings.log` (VMAP run 1), `run1-all.log` (all three concatenated),
  `run2-vmap2-about-blank.log`, `run2-vmap2-all.log` (both VMAP2 runs), raw `about-blank.log` etc.
- Screenshots: `/workspace/win95vm/vmap/screens/` — `01-desktop.png`,
  `02-about-blank-before-vmap.png`, `03-about-blank-after-vmap.png`, `04-about-settings.png`,
  `05-shutdown-hang.png`, `06-run2-about-blank-window.png`, `07-run2-about-settings-window.png`,
  `08-run2-after-vmap2-settings.png`
- VM disk: `/workspace/win95vm/vmap/vmap.qcow2`; share: `/workspace/win95vm/vmap/share/`.
  QEMU was stopped with monitor `quit` at the end.
