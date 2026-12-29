# MEMPROF-win95 — which Ladybird process eats the commit, and what is the per-process ~50 MB? (2026-12-27)

Follow-up to MEMPROBE-win95.md (commit jumped 0 → 274 MB when Ladybird started at about:blank on a
64 MB Win95 VM) and BSSPROBE-win95.md (untouched .bss costs 0 commit).

Question: **where does the ~274 MB go?** Measured per process with a Toolhelp32 heap walk
(MEMPROF/MEMPROF2/MEMPROF3), with a kill-test (KILLP: TerminateProcess one helper at a time and
read GlobalMemoryStatus before/after), and with LPROBE (CreateProcess(CREATE_SUSPENDED) and read
GlobalMemoryStatus before/after — commit charged by the loader alone), plus synthetic EXEs
(32 MB in .rdata / .data / .bss / writable .rodata).

VM: copy of memprobe/memprobe.qcow2 → win95vm/memprof/memprof.qcow2 (TCP/IP, 64 MB, -cpu pentium).
Share (D:): win95vm/memprof/share/ — the distribution package (LADYBIRD.EXE + share/Lagom), probes
and .bat wrappers. Serial log via d:\<x>.bat "> COM1" → /tmp/vmserial-mprof*.log.
"commit used" below = dwTotalPageFile − dwAvailPageFile from GlobalMemoryStatus (K, /1024 = MB).

Two Ladybird executables were measured:

| sha256 | built | processes | note |
|---|---|---|---|
| 5144733a… (dist 13:17) | before commit 5ecd3e8ca8 | **5** | Browser, RequestServer, ImageDecoder, WebContent, **WebContent (spare)** |
| c33bb6db… (dist 13:23) | after 5ecd3e8ca8 "don't keep a spare WebContent process around" | **4** | spare gone |

## 1. Which LADYBIRD.EXE pid is which role

about:processes (rendered by the browser, 5144733a build) lists the PIDs as signed 32-bit:

| about:processes name | signed PID | unsigned PID | heap (about:blank) |
|---|---|---|---|
| Browser | -4154585 | 4290812711 | 1380 K |
| RequestServer | -4140881 | 4290826415 | 2038 K |
| ImageDecoder | -4130673 | 4290836623 | 2047 K |
| WebContent - Task Manager | -4124493 | 4290842803 | 10131 K |
| WebContent - (spare) | -4120393 | 4290846903 | 6110 K |

(Screenshot: win95vm/memprof/screens/mp_procs.png — the 13:17 build, i.e. before the spare was
disabled; the spare is created by Application::launch_spare_web_content_process().)

## 2. Raw MEMPROF lines

### Sample 1 — 5144733a, about:blank only (5 Ladybird processes)
MEM load=100% phys:2436K/64924K pagefile:1410868K/1691776K   → commit 280,908 K = 274.3 MB
    Browser        4290812711  heap=1380K blocks=1998
    RequestServer  4290826415  heap=2038K blocks=4385
    ImageDecoder   4290836623  heap=2047K blocks=2065
    WebContent     4290842803  heap=10131K blocks=29687
    WebContent sp. 4290846903  heap=6110K blocks=10663
    (all LADYBIRD heap total 21,706 K = 21.2 MB)

### Sample 2 — 5144733a, after Ctrl+L → about:settings (5 Ladybird processes)
MEM load=100% phys:0K/64924K pagefile:1399208K/1691776K   → commit 292,568 K = 285.7 MB
    Browser        4290812711  heap=1380K blocks=1998
    RequestServer  4290826415  heap=2038K blocks=4385
    ImageDecoder   4290836623  heap=2047K blocks=2100
    WebContent     4290842803  heap=14050K blocks=75025   (10,131 → 14,050 K; 29,687 → 75,025 blocks)
    WebContent sp. 4290846903  heap=6110K blocks=10663
    (all LADYBIRD heap total 25,625 K = 25.0 MB)

### Sample 3 — c33bb6db (spare removed), about:blank (4 Ladybird processes, MEMPROF2)
MEM load=100% phys:7052K/64924K pagefile:1466360K/1691712K   → commit 225,352 K = 220.1 MB
    Browser        4290800095  heap=1380K blocks=1998 thr=1 mods=16 modbytes=162220K
    RequestServer  4290828791  heap=2038K blocks=4368 thr=1 mods=16 modbytes=162220K
    ImageDecoder   4290830807  heap=2047K blocks=2058 thr=1 mods=16 modbytes=162220K
    WebContent     4290844955  heap=10131K blocks=29686 thr=3 mods=16 modbytes=162220K
    (all LADYBIRD heap total 15,596 K = 15.2 MB)

Note: 5 processes → 274.3 MB, 4 processes → 220.1 MB: removing the idle spare WebContent saved
**54.3 MB** of commit (its heap walk is only 6.1 MB).

## 3. Kill test — per-process commit (c33bb6db, about:blank)

KILLP.EXE pid: prints BEFORE, TerminateProcess(pid), Sleep(3 s), AFTER (GlobalMemoryStatus).
b = Browser, rs = RequestServer, id = ImageDecoder, wc = WebContent.

| step | killed | heap walk | commit BEFORE | commit AFTER | delta = that process |
|---|---|---|---|---|---|
| start | – | 15.6 MB | 225,256 K (220.0 MB) | | |
| 1 | WebContent 4290844955 | 10.1 MB | 225,256 K | 163,512 K | **61,744 K = 60.3 MB** |
| 2 | RequestServer 4290828791 | 2.0 MB | 163,508 K | 111,976 K | **51,532 K = 50.3 MB** |
| 3 | ImageDecoder 4290830807 | 2.0 MB | 111,976 K | 60,684 K | **51,292 K = 50.1 MB** |
| 4 | Browser 4290800095 | 1.4 MB | 60,684 K | 0 K | **60,684 K = 59.3 MB** |

After step 4: load=21%, phys free 38,828 K, commit 0 → back to the idle baseline.
Sum of the four deltas = 225,252 K == the 225,256 K measured at start. So this is a clean
partition: every byte of the 220 MB belongs to one of the four processes.

Per-process commit vs its heap walk:

| process | commit | heap walk | commit − heap |
|---|---|---|---|
| Browser (UI) | 59.3 MB | 1.4 MB | **57.9 MB** |
| RequestServer | 50.3 MB | 2.0 MB | **48.3 MB** |
| ImageDecoder | 50.1 MB | 2.0 MB | **48.1 MB** |
| WebContent | 60.3 MB | 10.1 MB | **50.2 MB** |
| total | 220.0 MB | 15.6 MB | 204.4 MB |

The heap walk accounts for only ~7% of the commit. Threads are not it either (thr = 1/1/1/3, so
6 threads total at about:blank; 2 MB stack reserve each = 12 MB of address space, a few KB
committed).

Module list per process: 16 modules, modbytes = 162,220 K = 158.4 MB (LADYBIRD.EXE image ≈
158 MB + 15 system DLLs ≈ 4 MB), mapped in every process — but shared, not per-process commit.

## 4. LPROBE — the ~50 MB is charged by CreateProcess itself

LPROBE.EXE d:\LADYBIRD.EXE --win95-role=Bogus: prints GlobalMemoryStatus, CreateProcess(...,
CREATE_SUSPENDED), prints again, ResumeThread, sleep 5 s, prints, terminates, prints.
--win95-role=Bogus makes the child exit immediately after CRT start (before any browser init).

### Idle desktop (no Ladybird running), creating LADYBIRD.EXE suspended:
    BASELINE  load=15%  phys:47040K/64924K pagefile:1691680K/1691680K   commit 0
    PID 4290807589
    SUSPENDED load=100% phys:46420K/64924K pagefile:1635160K/1691680K   commit 56,520 K = 55.2 MB
    AFTER5S   load=15%  phys:46564K/64924K pagefile:1691680K/1691680K   commit 0 (child exited)
    FINAL     load=15%  phys:46564K/64924K pagefile:1691680K/1691680K   commit 0

### With the 4 Ladybird processes running (commit 225,436 K), creating a 5th LADYBIRD.EXE suspended:
    BASELINE  pagefile:1466276K/1691712K   commit 225,436 K
    PID 4290856241
    SUSPENDED pagefile:1415480K/1691712K   commit 276,232 K   → +50,796 K = 49.6 MB
    AFTER5S   pagefile:1466256K/1691712K   commit 225,456 K   (child ran and exited)

### Control: a small EXE (KILLP.EXE, 86 KB, same runtime) created suspended:
    BASELINE  pagefile:1466216K/1691712K → SUSPENDED 1466136K: delta −80 K ≈ 0

So **~50 MB (49.6 MB with other Ladybirds alive, 55.2 MB on an idle desktop) is charged by the
loader for every new LADYBIRD.EXE process, before one instruction of the new process runs** — it
is not the browser's heap, threads, or runtime allocations.

## 5. Synthetic EXEs — what property of the image costs the 50 MB?

Same build recipe (mingw-w64 i686, 0 CMOV), 32 MB arrays etc., measured with LPROBE on the idle
desktop (commit = 1691680 K − pagefile avail K):

| exe | what it is | file size | SUSPENDED commit delta |
|---|---|---|---|
| A_rodata.EXE | 32 MB const .rdata | 33.6 MB | **0** (load% 15→40 only) |
| B_data.EXE | 32 MB .data (non-const, initialised) | 33.6 MB | **0** |
| C_bss.EXE | 32 MB .bss (untouched) | 52 KB | **0** |
| D_section.EXE | 32 MB writable .rodata (non-const, like LADYBIRD.EXE's) | 33.6 MB | **0** |
| E_reloc.EXE | 1M pointer relocations (4 MB .data + ~2 MB .reloc) | 6.4 MB | **0** |
| G_big.EXE | 150 MB const .rdata, no relocations | 157 MB | 5,940 K = **5.8 MB** |
| BIGTEXT.EXE | 64 MB .text (NOP padding), no relocations | 67 MB | 5,876 K = **5.7 MB** |
| KILLP.EXE | 86 KB control | 86 KB | −80 K ≈ **0** |

So the loader does NOT charge per process for section size, writability, initialised content, or
relocations (a 32 MB .rodata/.data/.bss/.rdata exe costs 0 commit; all four only raised
dwMemoryLoad 15%→40%, the same heuristic BSSPROBE-win95.md describes). Large images cost a
little (150 MB .rdata → 5.8 MB; 64 MB .text → 5.7 MB, ≈4 %), but not 50 MB.
(E_reloc also shows Win95 is not relocating/copying pages for relocations when the image loads
at its preferred base 0x400000.)

## 6. PE-surgery on LADYBIRD.EXE — the .text section accounts for about half of it

Copies of LADYBIRD.EXE whose section-header VirtualSize fields were set to 0x1000 (raw data left
in the file), LPROBE on the idle desktop:

| exe | patched VirtualSize → 0x1000 | SUSPENDED commit delta |
|---|---|---|
| LADYBIRD.EXE | – | 56,520 K = **55.2 MB** |
| LADYBIRD_NT.EXE | .text (0x535ea0c → 0x1000) | 29,536 K = **28.8 MB** |
| LB_BSS.EXE | .text + .bss | CreateProcess popped a Win95 "illegal operation" dialog → not measurable |
| LB_RO.EXE | .text + .rodata | not measurable (same construction) |
| LB_ALL.EXE | .text + .rodata + .rdata + .eh_frame + .bss + .reloc | not measurable (same construction) |

Cutting the .text VirtualSize from 83.4 MB to 4 KB cut the load charge from 55.2 MB to 28.8 MB
(−26.4 MB) — so **roughly half of the per-process loader charge is tied to the .text section**
(83 MB), and ~29 MB to the rest of the image. (Patching .bss/other sections this crudely made
Win95's loader crash; a real shrink has to be done at link time, e.g. --gc-sections or a smaller
build.)

## 7. Conclusion — where the ~274 MB goes

1. **Not the heaps.** All LADYBIRD processes together walk only 15.6 MB of heap blocks at
   about:blank (21.2 MB in the 5-process build 5144733a, 25.0 MB at about:settings). WebContent is
   the only process whose heap grows with the page (10.1 → 14.1 MB on about:settings,
   29,687 → 75,025 blocks).
2. **~50 MB per LADYBIRD process is charged by Win95's loader at CreateProcess time** when the
   144 MB (158 MB image) LADYBIRD.EXE is loaded: LPROBE shows +49.6 MB (with other Ladybirds
   alive) / +55.2 MB (idle desktop) while the new process is still CREATE_SUSPENDED — before a
   single instruction of it runs. The kill test confirms it per process: Browser 59.3,
   RequestServer 50.3, ImageDecoder 50.1, WebContent 60.3 MB (4-process build c33bb6db);
   minus their heaps that leaves 48–58 MB each. The four deltas sum exactly to the 220.0 MB
   measured with all four alive.
3. **Not**: .bss (BSSPROBE: 0), thread stacks (1–3 threads per process, 6 total), or plain
   section size/writability/initialised content (32 MB synthetics: 0), or relocations (1M
   relocations: 0). Patching LADYBIRD.EXE's .text VirtualSize 83 MB → 4 KB drops the charge
   55.2 → 28.8 MB, so ~half of it is tied to the .text section; the other ~29 MB is in the
   remaining image structure (not reproducible with single big synthetic sections).
4. It scales with the **number of processes**: 4 processes = 220 MB (c33bb6db, spare removed);
   5 processes incl. the spare WebContent of 5144733a = 274 MB. Removing the spare saved 54.3 MB.
5. **For the 64 MB machine** the 4-process build still needs ~220 MB commit = 4 × (~50 MB loader
   charge) + 15.6 MB heaps. The biggest lever is the **number of processes**: each extra
   LADYBIRD.EXE instance costs ~50 MB no matter how little it does (RequestServer/ImageDecoder
   each: 50 MB commit for a 2 MB heap). Merging helpers into fewer processes (or into the UI
   process) saves ~50 MB per process removed; shrinking the image (.text 83 MB) attacks the
   other half — the .text patch suggests ~26 MB per process could come back from a smaller
   .text, but that needs a link-time shrink, not header patching.

## Files

- This report: /workspace/port/MEMPROF-win95.md
- VM: /workspace/win95vm/memprof/memprof.qcow2, share /workspace/win95vm/memprof/share/
- Serial logs (raw, all in /workspace/win95vm/memprof/):
  serial-1.log — 5144733a: baseline + about:blank (5 procs) + about:settings (5 procs)
  serial-2.log — c33bb6db: MEMPROF2 + kill test (WebContent, RequestServer, ImageDecoder, Browser)
  serial-3.log — c33bb6db: LPROBE with 4 Ladybirds alive (49.6 MB) + KILLP control (≈0); first block is the failed %* .bat test
  serial-4.log — synthetic A_rodata, B_data, C_bss, D_section (all 0) + LPROBE of LADYBIRD.EXE on the idle desktop (55.2 MB)
  serial-5.log — E_reloc (0), G_big (5.8 MB)
  serial-6.log — BIGTEXT (5.7 MB), LADYBIRD_NT (28.8 MB)
  serial-7.log — LB_BSS attempt (crashed in loader, no numbers)
  serial-8.log — LB_BSS suspend-only attempt (crashed in loader, no numbers)
- Screens: /workspace/win95vm/memprof/screens/ (mp_procs.png = about:processes with the 5 PIDs,
  mp_settings.png = about:settings, mp1.png = about:blank, mp_console.png)
- Probes: /workspace/win95vm/memprof/{memprof2,memprof3,killp,lprobe,lprobe2}.c + .EXE,
  build_probes.sh; synthetic exes + sources in /workspace/win95vm/memprof/synth/
  (A_rodata, B_data, C_bss, D_section, E_reloc, G_big, BIGTEXT, LADYBIRD_NT, LB_BSS, LB_RO, LB_ALL).
