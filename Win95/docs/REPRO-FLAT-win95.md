# REPRO-FLAT: running the alpha package without `share/Lagom` in the Win95 VM

Task: reproduce (or rule out) the user's crash when LADYBIRD.EXE runs from a package folder
without a `share/Lagom` resource directory, in QEMU/Win95 (64 MB, `-cpu pentium`).

## TL;DR

- **The crash reproduces in the VM** — but through a *different* assertion than the user's log.
  In the VM the UI process dies on
  `UNEXPECTED ERROR: stat: No such file or directory (errno=2) at /workspace/src/ladybird-prerust/UI/Win32/WebContentView.cpp:62`
  (`MUST(Core::Resource::load_from_uri("resource://themes/Default.ini"))`), which calls `ak_trap()` → UD2 `0f 0b`.
  Win95 shows the same "LADYBIRD führte eine ungültige Anweisung … aus" dialog as in the user's photo.
  build-1: `0137:055a3040`, bytes `0f 0b 90 90 66 90 66 90 66 90 66 90 66 90 66 90` (user's photo: identical).
- **The user's exact `VERIFICATION FAILED: rc == 0 at …/LibThreading/Thread.cpp:115` did NOT reproduce**, in
  4 runs (build-1 @64 MB ×2, build-1 @32 MB ×1, build-2 @64 MB ×1). In this VM `pthread_create` always
  succeeds, so the WebContent point never fails and the UI's theme-resource MUST is what traps.
  No `Threading::Thread::start: pthread_create(...) failed` diagnostic line was printed by build-2.
- Missing resources are fatal in several unconditional places (`MUST(resource://themes/Default.ini)` in the
  UI; and the WebContent startup sequence right after the content-filter failure). The user's message is
  from the WebContent side of that same sequence (`Thread.cpp:115` = `Thread::start` → `pthread_create`
  failed: the first `Renderer` thread, created from `PageHost::PageHost` → `create_a_fresh_top_level_traversable`
  → `Navigable::Navigable` → `RenderingThread::start`).

## Setup

- exe (the one the user has, build-1): `d331303dfdd487397072adddc63e89358083730e0a3616be71457a967191cc2b`,
  144,040,974 B (copied from `/workspace/win95vm/share/Ladybird.exe`, kept as
  `/workspace/win95vm/repro-flat/old-ladybird-d331303d.exe`).
- build-2 exe: `188b32bd3ad1a15e0091daf4d1994438796c37e5f3bcac24464f9743f5b8df0c`, 144,042,510 B
  (`/workspace/dist/ladybird-win95-alpha/LADYBIRD.EXE`, zip sha256 `5b37fe83…`).
- disk: copy of `win95net.qcow2` → `/workspace/win95vm/repro-flat/repro.qcow2` (444 MB, TCP/IP installed).
- share (D:): `/workspace/win95vm/repro-flat/share/` contains **only** `LBFLAT/LADYBIRD.EXE` + `LBFLAT/DEMO.HTML`
  — no `share`, no `Lagom` anywhere (checked with `find -iname lagom`).
- launch: `Ctrl+Esc` → `R` (Run dialog) → the path `d:\lbflat\ladybird.exe` → Enter (no arguments, like the user
  double-clicking the exe). Chrome: console window "LADYBIRD" + GPF dialog, exactly as in the photo.
- QEMU: `qemu-system-i386 -m 64 -cpu pentium -vga cirrus -hda repro.qcow2 -drive file=fat:rw:…/share,format=raw,if=ide
  -display none -monitor unix:/tmp/qm-flat.sock,server,nowait -netdev user,id=n0 -device ne2k_isa,netdev=n0`
  (attempt 3: `-m 32`, attempt 4: `-m 64` with the build-2 exe in the same flat share).

## Run 1 — build-1 exe, flat, 64 MB (`reproflat-01…25`)

Boot (ScanDisk fixed one damaged test file `C:\LADY\LADYBIRD\LADYBIRD\LADYBI~2.DB`, then normal login).
Launched from the Run dialog. Console text (crop of `reproflat-24-closed.png`, after closing the dialog):

```
Unable to set console mode
51.331 +[33;1mLADYBIRD(4290798781)+[0m: Core::System::open: 'D:\LBFLAT/Ladybird/Settings.json' (flags 80) failed: No such file or directory
Unable to set console mode
Unable to set console mode
Unable to set console mode
58.538 +[33;1mLADYBIRD(4290842945)+[0m: Core::System::open: 'D:\share\Lagom/ladybird/default-config/BrowserContentFilters.txt' (flags 80) failed: No such file or directory
58.560 +[33;1mLADYBIRD(4290842945)+[0m: Failed to load content filters: open: No such file or directory (errno=2)
UNEXPECTED ERROR: stat: No such file or directory (errno=2) at /workspace/src/ladybird-prerust/UI/Win32/WebContentView.cpp:62
81.006 +[33;1mLADYBIRD(4290842945)+[0m: TransportSocketWindows::read_as_many_messages_as_possible_without_blocking: Error 0000013d when formatting code 0000273…
81.035 +[33;1mLADYBIRD(4290842945)+[0m: EventLoopImplementationWindows::pump: select failed: 10038
```

(ellipsis = truncated by the 80-column console window, not by me).

The GPF dialog (`reproflat-18-details.png`):

```
LADYBIRD executed an invalid instruction in module LADYBIRD.EXE at 0137:055a3040.
Registers:
EAX=00000000 CS=0137 EIP=055a3040 EFLGS=00010246
EBX=0a20f870 SS=013f ESP=0a20f810 EBP=0a20f8b0
ECX=0a20f814 DS=013f ESI=04229320 FS=1a9f
EDX=00000048 ES=013f EDI=0a20f8c0 GS=0000
Bytes at CS:EIP:
0f 0b 90 90 66 90 66 90 66 90 66 90 66 90 66 90
```

Same EIP and byte pattern as the user's photo (`013f:055a3040` in their case — the segment selector differs,
the offset does not). While the dialog was open a second fault appeared in it (`KERNEL32.DLL` at `0137:bff9a5d0`,
`reproflat-21.png`) — an already-doomed helper thread faulting during teardown; not relevant.

## Run 2 — build-1 exe, flat, 64 MB, second launch in the same boot (`reproflat-26…30`)

Same result, same EIP `0137:055a3040`, same registers, same bytes; log:

```
195.739 … Core::System::open: 'D:\LBFLAT/Ladybird/Settings.json' (flags 80) failed: No such file or directory
Unable to set console mode ×3
198.492 … Core::System::open: 'D:\share\Lagom/ladybird/default-config/BrowserContentFilters.txt' (flags 80) failed: …
198.513 … Failed to load content filters: open: No such file or directory (errno=2)
UNEXPECTED ERROR: stat: No such file or directory (errno=2) at /workspace/src/ladybird-prerust/UI/Win32/WebContentView.cpp:62
249.455 … TransportSocketWindows::read_as_many_messages_as_possible_without_blocking: Error 0000013d …
249.494 … EventLoopImplementationWindows::pump: select failed: 10038
```

## Run 3 — build-1 exe, flat, **32 MB** (memory-pressure test; `reproflat-31…40`)

Wanted to see whether a tighter machine turns the crash into the user's `Thread.cpp:115`. Result: **same path**.

```
35.460 … 'D:\LBFLAT/Ladybird/Settings.json' (flags 80) failed: No such file or directory
Unable to set console mode ×3
42.712 … 'D:\share\Lagom/ladybird/default-config/BrowserContentFilters.txt' (flags 80) failed: …
42.741 … Failed to load content filters: open: No such file or directory (errno=2)
UNEXPECTED ERROR: … (behind the dialog; UI process)
```

So even at 32 MB, `pthread_create` for the "Renderer" thread succeeded in this VM.

## Run 4 — **build-2** exe (`188b32bd…`), flat, 64 MB (`reproflat-41…52`)

New messages from the build-2 patch show up, then the same crash:

```
42.551 … Core::System::open: 'D:\LBFLAT/Ladybird/Settings.json' (flags 80) failed: No such file or directory
42.646 … Resource root 'D:\share\Lagom' does not exist; the browser resources (share/Lagom) are missing.   [UI pid 4290798631]
Unable to set console mode ×3
48.542 … Resource root 'D:\share\Lagom' does not exist; the browser resources (share/Lagom) are missing.   [WebContent pid 4290844487]
49.714 … Core::System::open: 'D:\share\Lagom/ladybird/default-config/BrowserContentFilters.txt' (flags 80) failed: …
49.732 … Failed to load content filters: open: No such file or directory (errno=2)
UNEXPECTED ERROR: stat: No such file or directory (errno=2) at /workspace/src/ladybird-prerust/UI/Win32/WebContentView.cpp:62
74.167 … TransportSocketWindows::read_as_many_messages_as_possible_without_blocking: Error 0000013d …
74.198 … EventLoopImplementationWindows::pump: select failed: 10038
```

GPF dialog details (`reproflat-48-new-exe-details.png`):

```
LADYBIRD executed an invalid instruction in module LADYBIRD.EXE at 0137:055a3340.
… Bytes at CS:EIP: 0f 0b 90 90 66 90 66 90 66 90 66 90 66 90 66 90
```

(`055a3340` vs `055a3040` is just the link shift of build-2; same `ak_trap()` UD2.)

**No `Threading::Thread::start: pthread_create(...) failed: rc=… GetLastError=… memory load=…% avail=…MB`
line was printed** — in this VM `pthread_create` never fails in the flat/no-resource runs.

## What the log means (code path)

Order of events with missing `share/Lagom`:

1. UI: `Settings.json` missing (harmless, first run). Build-2: `Resource root … does not exist`.
2. UI spawns RequestServer, ImageDecoder, WebContent (3 × "Unable to set console mode").
3. WebContent: `load_content_filters(config_path)` fails (`resource root + /ladybird/default-config`) — harmless,
   only `dbgln` (Services/WebContent/main.cpp:216–218).
4. WebContent then constructs `WebContent::ConnectionFromClient` → `PageHost::PageHost` → `create_page()` →
   `TraversableNavigable::create_a_fresh_top_level_traversable(...)` → `Navigable::Navigable(...)` →
   `m_rendering_thread.start(...)` → `Threading::Thread::start()` → `pthread_create("Renderer")`
   (Libraries/LibWeb/HTML/RenderingThread.cpp:243, Navigable.cpp:194; `VERIFY(rc == 0)` is Thread.cpp:115).
   **This is the only `Thread::start()` reachable at that moment** (the other Thread::construct sites are
   audio/video, the POSIX-only IPC thread, MachPortServer and ImageDecoder's BackgroundAction).
   The user's `VERIFICATION FAILED: rc == 0 … Thread.cpp:115` is this `pthread_create` returning
   non-zero on their machine. In my VM it succeeds, then:
5. WebContent replies to `InitTransport`, the UI resumes `ViewImplementation::initialize_client` and
   `WebContentView::initialize_client` calls `make_win95_system_theme()` →
   `MUST(Core::Resource::load_from_uri("resource://themes/Default.ini"))` → ENOENT →
   `UNEXPECTED ERROR: stat: No such file or directory (errno=2) at …/UI/Win32/WebContentView.cpp:62`
   → `ak_trap()` → UD2 `0f 0b` → Win95 GPF dialog.
6. Later: WebContent notes the dead socket (81/249/74 s): the socket error code is 0x2736 = 10038 =
   WSAENOTSOCK, and FormatMessage has no text for it on Win95 (GetLastError 0x13d = 317,
   ERROR_MR_MID_NOT_FOUND), so AK prints `Error 0000013d when formatting code 00002736`
   (AK/Format.cpp:1174 `Formatter<Error>::format_windows_error`); then
   `EventLoopImplementationWindows::pump: select failed: 10038` (WSAENOTSOCK) — consequences of the
   dead UI process.

Both endpoints are `ak_trap()` in the same binary: this is why the GPF dialog (module, UD2, `0f 0b 90 90…`,
register set) is byte-for-byte the user's. The trace line before it just names a different failed check:
theirs is the WebContent `Renderer` thread-create; ours is the UI theme resource load.

Caveat: not determined why `pthread_create` failed on the user's real 64 MB machine but not here (tried 32 MB
too). Likely genuine resource exhaustion at that instant (each thread reserves 2 MB of stack — PE
`SizeOfStackReserve = 0x200000` — and the machine runs 4 processes of a 144 MB exe), but it could not be
reproduced in QEMU.

## `reproflat-21…30` step list (as requested)

- 21: GPF dialog after the KERNEL32.DLL second-fault text appeared in the details pane (dialog stays open;
two faulting threads of the dying app).
- 22: `Esc` in dialog — does nothing.
- 23: `Tab` → focus ring on `Close` (crop showed it).
- 24: `Enter` → dialog closed, console log of run 1 fully visible.
- 25: state screenshot.
- 26: `Ctrl+Esc`, `R` → Run dialog (still prefilled `d:\lbflat\ladybird.exe`).
- 27: `Enter` → **run 2** (second launch of the same build-1 exe in the same boot) — console + GPF dialog.
- 28: `Tab`, `Enter` → details pane of run-2 dialog (`0137:055a3040`, same bytes).
- 29: `Tab`, `Enter` → details pane toggled closed again.
- 30: `c` → dialog closed, run-2 console log fully visible.

(31–40: the `-m 32` run; 41–52: the build-2 run.)

## Screenshots

All in `/workspace/port/screenshots-win95/reproflat-*.png`:
`01–14` boot/login/Run dialog; `15–16` build-1 run-1 console + GPF dialog; `17–18` its details (`055a3040`);
`24` run-1 console log; `27–28` run-2 dialog + details; `30` run-2 console log; `38–40` 32 MB run console +
dialog; `46–48` build-2 console + dialog details (`055a3340`); `52` build-2 console log.

## Files left for inspection

- `/workspace/win95vm/repro-flat/share/LBFLAT/LADYBIRD.EXE` (currently build-2; build-1 copy is
  `/workspace/win95vm/repro-flat/old-ladybird-d331303d.exe`).
- `/workspace/win95vm/repro-flat/repro.qcow2` (VM disk after the four runs; QEMU was quit via monitor).
