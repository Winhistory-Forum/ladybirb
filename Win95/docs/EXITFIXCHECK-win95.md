# EXITFIXCHECK-win95 — VM check of the exit-path fix (commit 981d202254, 2026-12-27)

**Result: PASS on all tests A–F.** With `TerminateProcess(GetCurrentProcess(), exit_code)` at the end of
`win95_ladybird_main()` instead of returning through the loader's CRT exit path, the GPF dialog that
appeared when a WebContent helper exited (tab close) or the UI exited (last-tab close / File → Exit)
is **gone**: no `Ladybirb` / `Gdi32` invalid-page-fault dialog (`0000:004029fb`) after any close,
clean desktop afterwards, and no `VERIFICATION FAILED` / `[winpthreads]` lines in the serial log.

## Package under test

| file | size | sha256 |
|---|---:|---|
| `ladybirb-win95-alpha.zip` | 42,655,657 B | `18fb45c15639b4b321a64a61623f8c02d337870fd8726c6caa452892234e32c7` |
| `ladybirb-win95-alpha/LADYBIRB.EXE` | 16,398 B | `a676b770a8ef41a266cba8f2964ecfc1c43bd694e4e9b45e19bca600b68d8f6b` |
| `ladybirb-win95-alpha/LADYBIRB.DLL` | 114,845,198 B | `937f1609771328ea0305d721f972deff614625e83e47732bcdd134ee1f6b9dff` |

The zip was unzipped as-is into the VM share → `D:\ladybirb-win95-alpha\{LADYBIRB.EXE, LADYBIRB.DLL,
RUN.BAT, README.TXT, share\Lagom\…}`. Hashes above match the files that were given to this check.

## Setup

- VM image: `cp --reflink=auto win95vm/win95net.qcow2 win95vm/exitfixcheck/exitfix.qcow2`
  (Win95 OSR2 4.00.1111, TCP/IP + QEMU slirp). Share: `win95vm/exitfixcheck/share`.
- QEMU (run from `/workspace/win95vm/exitfixcheck`):

      qemu-system-i386 -m 64 -cpu pentium -vga cirrus \
        -drive file=/workspace/win95vm/exitfixcheck/exitfix.qcow2,if=ide,index=0 \
        -drive file=fat:rw:/workspace/win95vm/exitfixcheck/share,format=raw,if=ide,index=1 \
        -display none -monitor unix:/tmp/qm-exitfix.sock,server,nowait \
        -qmp unix:/tmp/qmp-exitfix.sock,server,nowait -serial file:/tmp/vmserial-exitfix.log \
        -netdev user,id=n0 -device ne2k_isa,netdev=n0

- Boot: ScanDisk (`C:\LADY\LADYBIRD\LADYBIRD\LADYBI~2.DB damaged` → **Fix It** → **Skip Undo**) →
  "Enter Network Password" → Enter → "Set Windows Password" → Esc → desktop (~1.5 min total).
- Driver: `win95vm/exitfixcheck/tf.py` + `cursor.py` (copies of the tabfixcheck helpers with the
  exitfix sockets; QMP `input-send-event` for chords, HMP `screendump` for screenshots).
- Launch (Run dialog): `d:\ladybirb-win95-alpha\LADYBIRB.EXE about:blank`.
  Console window `LADYBIRB` appears in ~4 s; browser window `about:blank - Ladybirb` in ~16 s.

## Results

| test | result | evidence |
|---|---|---|
| **A. Ctrl+T → Ctrl+W**: tab closes, **no GPF dialog**, browser still works (Ctrl+L → about:settings) | **PASS** | `exitfix-A1-ctrlt-2tabs.png`, `exitfix-A2-ctrlw-4s.png`, `exitfix-A3-ctrlw-12s.png`, `exitfix-A3b-ctrlw-20s.png`, `exitfix-A4-about-settings.png` |
| **B. Ctrl+T → Ctrl+W again** | **PASS** | `exitfix-B4-ctrlt-retry-3s.png`, `exitfix-B5-ctrlw-3s.png`, `exitfix-B6-ctrlw-12s.png` (+ `exitfix-G3/G4/G5/G6`) |
| **C. Ctrl+W on the last tab** → window closes, app exits cleanly to desktop, **no dialog** | **PASS** | `exitfix-C1-lasttab-3s.png`, `exitfix-C2-lasttab-15s.png` (also `exitfix-F7/F8`, `exitfix-G7/G8`) |
| **D. Relaunch → File → Exit** → clean exit, **no dialog** | **PASS** | `exitfix-D1-second-launch-16s.png`, `exitfix-D3-altf-menu.png`, `exitfix-D4-after-exit-3s.png`, `exitfix-D5-after-exit-15s.png` |
| **E. After A: https://example.com loads** | **PASS** | `exitfix-E1-example-8s.png`, `exitfix-E2-example-22s.png` |
| **F. Console/serial: any `VERIFICATION FAILED` / `[winpthreads]`?** | **NONE** | serial log 48 lines, see below |

### A — Ctrl+T then Ctrl+W (plain run)

- Ctrl+T: caption `New Tab - Ladybirb`, tab strip `about:blank` + `New Tab` → `exitfix-A1-ctrlt-2tabs.png`.
- Ctrl+W: tab closes, back to 1 tab `about:blank - Ladybirb`. Screenshots at **4 s, 12 s, 20 s** after
  Ctrl+W: **no dialog** (previously the `Ladybirb` GPF dialog `LADYBIRB caused an invalid page fault in
  module <unknown> at 0000:004029fb` appeared 2–3 s after the close).
- Ctrl+L → about:settings → Enter: loads and renders ("Ladybirb Settings", General, New Tab Page URL,
  Default Zoom Level) → `exitfix-A4-about-settings.png`.

### E — HTTPS after A

- Ctrl+L → `https://example.com` → Enter: title/tab `Example Domain - Ladybirb`, page renders
  (~8 s first text, ~22 s full page incl. logo + links) → `exitfix-E1-example-8s.png`, `exitfix-E2-example-22s.png`.
  HTTPS via the embedded CA bundle, no `--certificate` flag.

### B — Ctrl+T → Ctrl+W again

- First attempt: Ctrl+T followed by a screenshot at 4 s showed no new tab yet; the *next* Ctrl+W
  then closed the new tab once it appeared (address bar emptied, tab strip back to `Example Domain`) —
  see `exitfix-B1-ctrlt-again.png` … `exitfix-B3-ctrlw-13s.png`.
  Cause of the apparent "miss": creating a tab spawns a new WebContent process and takes **2–5 s** at
  64 MB. Re-probed in run G: 2 s after Ctrl+T the tab is not there yet (`exitfix-G3-ctrlt-2s.png`),
  5 s after it is (`exitfix-G4-ctrlt-5s.png` → `about:newtab - Ladybirb`). No bug, just timing.
- Retry: Ctrl+T → `about:newtab - Ladybirb` (tabs: `Example Domain` + `about:newtab`) →
  Ctrl+W → back to `Example Domain - Ladybirb`; screenshots at 3 s and 12 s: **no dialog**.
- Run G: Ctrl+T on the example.com tab → about:newtab → Ctrl+W → Example Domain (`exitfix-G5/G6`) → Ctrl+W
  on the last tab → clean desktop (`exitfix-G7-lasttab-3s.png`, `exitfix-G8-lasttab-13s.png`).

### C — Ctrl+W on the last tab

- Ctrl+W with 1 tab: browser window and console window both disappear → **clean desktop** at 3 s and 15 s,
  taskbar shows only Start. **No `Ladybirb` dialog, no `Gdi32` cascade** (previously: dialog at
  `0000:004029fb`, then a `Gdi32` dialog after dismissing it).
- Done twice: plain run (`exitfix-C1/C2`) and in the serial-logged run (`exitfix-F7/F8`).

### D — Relaunch, then File → Exit

- Relaunch via Run dialog → `about:blank - Ladybirb` at ~16 s (`exitfix-D1-second-launch-16s.png`).
- Alt+F opens the File menu (New Tab / New Window / Open File... / Close Tab / Exit) →
  `exitfix-D3-altf-menu.png`; press **x** (E&xit) → both windows close.
- Screenshots at 3 s and 15 s: **clean desktop, no dialog** (`exitfix-D4-after-exit-3s.png`,
  `exitfix-D5-after-exit-15s.png`).

### F — Serial log (stderr → COM1)

Run dialog: `command.com /c d:\ladybirb-win95-alpha\LADYBIRB.EXE about:blank 2> com1` →
`/tmp/vmserial-exitfix.log` (saved as `win95vm/exitfixcheck/vmserial-exitfix.log`, 48 lines / 6,080 B).
With that instance: Ctrl+T → `about:newtab` (`exitfix-F4-serial-ctrlt.png`) → Ctrl+W (`exitfix-F5/F6`)
→ Ctrl+W last tab (`exitfix-F7/F8`).

All 48 lines (ANSI stripped):

- 5 × `Unable to set console mode` (4 processes loading LADYBIRB.DLL + command.com's console)
- 1 × `Core::System::open: 'D:\LADYBIRB-WIN95-ALPHA/Ladybird/Settings.json' … failed` (normal first run)
- 38 × `Core::System::open: '/res/color-schemes/Default.ini' … failed` (known noise flood)
- 2 × from the closed tab's WebContent (PID 4290837935): `TraversableNavigable::destroy_top_level_traversable: No browsing context?`
  and `ConnectionFromClient::set_system_visibility_state: Did not find a page with ID 0`
- 2 × from the UI's WebContent (PID 4290838527): `TraversableNavigable::destroy_top_level_traversable: No browsing context?`
  and `ConnectionFromClient::set_has_focus: Did not find a page with ID 0`

No `VERIFICATION FAILED`, no `[winpthreads] … failed`, no `GetLastError`, no `ak_trap`. The log
stopped growing right after those lines, and the desktop stayed clean (no dialog) for 15+ s afterwards.

## Interpretation

- The post-exit GPF (`0000:004029fb`, the launcher's return address after `call win95_ladybird_main`)
  no longer occurs: neither for the WebContent helper that exits when its tab is closed (A, B, G) nor
  for the UI process on last-tab close (C) nor File → Exit (D). `TerminateProcess(GetCurrentProcess(), exit_code)`
  after `windows_shutdown()` works on Win95 OSR2 at 64 MB with `-cpu pentium` (i586, no CMOV).
- Tab close itself (commit e3e96bfc53) still works: tab strip shrinks, caption switches to the remaining
  tab, WebContent exit is silent.
- Known non-blocking noise unchanged: `/res/color-schemes/Default.ini` flood, 4–5 × `Unable to set console
  mode`, `Settings.json` first-run miss. New-tab latency 2–5 s at 64 MB (new WebContent process).
- No dialogs of any kind were seen during the whole session (boot → A → E → B → C → D → F → G).

## Files

- Report: `/workspace/port/EXITFIXCHECK-win95.md`
- VM dir: `/workspace/win95vm/exitfixcheck/` (`exitfix.qcow2`, `share/`, `shots/`, `tf.py`, `cursor.py`,
  `vmserial-exitfix.log`; QEMU was stopped with monitor `quit`)
- Screenshots (47): `/workspace/port/screenshots-win95/exitfix-*.png`
  - `exitfix-boot1..boot8.png`, `exitfix-desktop1.png` — boot / ScanDisk / login
  - `exitfix-launch1.png` (console, 4 s), `exitfix-launch2.png` (about:blank, ~16 s)
  - `exitfix-A1-ctrlt-2tabs.png`, `exitfix-A2-ctrlw-4s.png`, `exitfix-A3-ctrlw-12s.png`,
    `exitfix-A3b-ctrlw-20s.png`, `exitfix-A4-about-settings.png`
  - `exitfix-E1-example-8s.png`, `exitfix-E2-example-22s.png`
  - `exitfix-B1-ctrlt-again.png`, `exitfix-B2-ctrlw-4s.png`, `exitfix-B3-ctrlw-13s.png`,
    `exitfix-B4-ctrlt-retry-3s.png`, `exitfix-B5-ctrlw-3s.png`, `exitfix-B6-ctrlw-12s.png`
  - `exitfix-C1-lasttab-3s.png`, `exitfix-C2-lasttab-15s.png`
  - `exitfix-D1-second-launch-16s.png`, `exitfix-D2-second-launch-24s.png`, `exitfix-D3-altf-menu.png`,
    `exitfix-D4-after-exit-3s.png`, `exitfix-D5-after-exit-15s.png`
  - `exitfix-F1-rundialog.png` … `exitfix-F8-serial-lasttab-15s.png` (serial-logged run)
  - `exitfix-G1-relaunch.png` … `exitfix-G8-lasttab-13s.png` (Ctrl+T latency re-probe + close)

