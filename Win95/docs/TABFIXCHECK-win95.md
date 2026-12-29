# TABFIXCHECK-win95 — VM check of the tab-close fix (commit e3e96bfc53), 2026-12-27

Package under test: `/workspace/dist/ladybirb-win95-alpha.zip` (42,658,188 B,
sha256 `a88b1b6acc45c0b3d0a38a9d8a02aafffd817d5ee165e270eaeb08672ce074a9`),
freshly unzipped into `/workspace/win95vm/tabfixcheck/share/` → `D:\ladybirb-win95-alpha\…`
(LADYBIRB.EXE 16,398 B sha256 486db7d4…, LADYBIRB.DLL 114,845,198 B sha256 83d696d1…,
share/Lagom present).

VM: copy of `win95net.qcow2` → `/workspace/win95vm/tabfixcheck/tabfixcheck.qcow2`;
`qemu-system-i386 -m 64 -cpu pentium -vga cirrus -drive …tabfixcheck.qcow2,if=ide,index=0
-drive file=fat:rw:/workspace/win95vm/tabfixcheck/share,format=raw,if=ide,index=1
-display none -monitor unix:/tmp/qm-tabfix.sock -qmp unix:/tmp/qmp-tabfix.sock
-serial file:/tmp/vmserial-tabfix.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`.
Boot: ScanDisk (`C:\LADY\LADYBIRD\…\LADYBI~2.DB damaged` → **Fix It** → **Skip Undo**) →
Enter Network Password → Enter → Set Windows Password → Esc → desktop.
Driver: `/workspace/win95vm/tabfixcheck/tf.py` + `cursor.py` (HMP screendump/sendkey/mouse +
QMP input-send-event). Serial log saved as `/workspace/win95vm/tabfixcheck/vmserial-tabfix.log`.

## TL;DR

**The on_close self-destruction trap is FIXED** — Ctrl+W now really closes the tab (tab strip and
caption update, no `VERIFICATION FAILED`, nothing at `ak_trap`, console clean), and the browser
keeps working.

**But closing a tab still pops up a GPF dialog**: after the tab closes, Win95 shows
`Ladybirb — This program has performed an illegal operation and will be shut down` with
**`LADYBIRB caused an invalid page fault in module <unknown> at 0000:004029fb`**.
That is the *exiting helper process* (the tab's WebContent), not the browser UI:
after clicking **Close** the browser window is still there, responsive, and loads
`about:settings` and `https://example.com`.

The same `004029fb` fault is the **pre-existing process-exit crash** already seen in
`TABCRASH-win95.md` (the `Gdi32 … 0000:004029fb` dialog) and in `PKGTEST-win95.md`
(File → Exit crash). It is not caused by the tab-close fix — it fires on *every* normal exit of
LADYBIRB.EXE (helper after a tab closes, UI after the last tab closes).

## What the dialog is

Details>> (two runs, identical):

    LADYBIRB caused an invalid page fault in module <unknown> at 0000:004029fb.
    Registers:
    EAX=00000000 CS=0137 EIP=004029fb EFLGS=00010246
    EBX=0073fcb8 SS=013f ESP=0073fca4 EBP=0073fdc8
    ECX=0073fca4 DS=013f ESI=81613c00 FS=25ef
    EDX=00000000 ES=013f EDI=00000000 GS=0000
    Bytes at CS:EIP:            <-- (empty: address not readable in the faulting process)
    Stack dump:
    0000000c 00850a88 00000104 0073fcdc 0073fcd0
    4c5c3a44 42594441 2d425249 394e4957 4c412d35   D:\LADYBIRB-WIN95-ALPHA
    5c414850 5944414c 42524942 4c4c442e 00000000   \LADYBIRB.DLL
    00000000

- `0x004029fb` is in `LADYBIRB.EXE` `.text`: the instruction right after
  `4029f9: ff d0  call *%eax` (the call to `win95_ladybird_main(argc, argv)` in
  `UI/Win32/Win95Loader.c:main()`; `4029fb: 8d 65 f4 lea -0xc(%ebp),%esp`).
  The stack dump still holds the launcher's `char path[MAX_PATH]` = `D:\LADYBIRB-WIN95-ALPHA\LADYBIRB.DLL`.
- So the fault is at the return from `win95_ladybird_main` → i.e. in the **process exit path**
  of a LADYBIRB.EXE process that has just finished its role (nothing to do with the UI thread
  or `on_close`).
- The serial-logged run (below) shows the closed tab's WebContent PID prints
  `TraversableNavigable::destroy_top_level_traversable: No browsing context?` and
  `ConnectionFromClient::set_system_visibility_state: Did not find a page with ID 0`, then
  nothing more — and ~2–3 s later the dialog appears. With site isolation disabled each tab owns
  one WebContent process, which exits when its only page is gone (`ConnectionFromClient::die()`
  → event loop quit → `ladybird_main_webcontent` returns → `win95_ladybird_main` returns).

## Test results

| test | result |
|---|---|
| **A. Ctrl+T → 2 tabs; Ctrl+W → tab closes, back to 1 tab, no GPF; browser still works** | **PASS for the fix / FAIL for "no GPF"** — tab really closes (tab strip 1 tab, caption `about:blank - Ladybirb`, no UD2 trap, no `VERIFICATION FAILED`), but a GPF dialog `Ladybirb` at `0000:004029fb` appears from the exiting helper; after Close the browser is alive and `Ctrl+L → about:settings` renders. |
| **B. Ctrl+T then Ctrl+W a second time** | **Same as A** — tab closes, same GPF dialog (same `004029fb`, ESI=81613e00 FS=25d7), after Close the remaining `about:settings` tab still shows. |
| **C. Ctrl+W on the LAST remaining tab** | Window closes (browser window gone, taskbar only shows the console); dialog **Ladybirb** `0000:004029fb` → Close → second dialog **Gdi32** `0000:004029fb` → Close → clean desktop (console gone too). No hang, no repeated dialogs. |
| **D. After A: Ctrl+L → https://example.com** | **PASS** — `https://example.com/` loads and renders `Example Domain` (tab title `Example Domain - Ladybirb`). Also done in the serial-logged run after the dialog (screenshot `tabfix-S8`). |
| **E. `VERIFICATION FAILED` / `[winpthreads]` / trap in console or serial log** | **None.** Serial log (46 lines) contains only: `Unable to set console mode` ×5, the `Settings.json` not-found line, 38 × `/res/color-schemes/Default.ini` flood (UI PID 4290786789), and the two WebContent lines from PID 4290811205. No `VERIFICATION FAILED`, no `[winpthreads]`. |

### Serial-logged run (PID evidence)

Run dialog: `command.com /c d:\ladybirb-win95-alpha\LADYBIRB.EXE about:blank 2> com1`
(so stderr → COM1 → `/tmp/vmserial-tabfix.log`). Same steps: Ctrl+T, Ctrl+W.

    Unable to set console mode
    474.243 LADYBIRB(4290786789): Core::System::open: 'D:\LADYBIRB-WIN95-ALPHA/Ladybird/Settings.json' (flags 80) failed: No such file or directory
    Unable to set console mode   ×4
    485.389 … (38 × color-schemes lines, PID 4290786789 = UI)
    511.088 LADYBIRB(4290811205): TraversableNavigable::destroy_top_level_traversable: No browsing context?
    511.210 LADYBIRB(4290811205): ConnectionFromClient::set_system_visibility_state: Did not find a page with ID 0

4290786789 is the browser UI (keeps running); 4290811205 is the closed tab's WebContent (last
words). GPF dialog appears ~2–3 s after 511.210; after Close, Ctrl+L → https://example.com works.
(No new serial lines after 511.210 — page load produced none either.)

### Test C detail (last tab)

1. Ctrl+W with 1 tab → the `Settings - Ladybirb` window disappears, taskbar shows only
   `LADYBIRD` (console).
2. Dialog `Ladybirb` → Details: invalid page fault `0000:004029fb` (EAX=0 CS=0137 EIP=004029fb
   EFLGS=00010246 EBX=0073fcb8 ESP=0073fca4 EBP=0073fdc8 ECX=0073fca4 ESI=81610900 FS=25ef).
3. Close → dialog `Gdi32` ("This program has performed an illegal operation…"; same cascade as
   the old report's `Gdi32 … 0000:004029fb`).
4. Close → clean desktop, console gone, taskbar only Start.

## Interpretation

- Commit e3e96bfc53 does what it says: the `~AK::Function` VERIFY inside `on_close`
  (`may_defer || !called_from_inside_function`, `AK/Function.h:282` → `ak_trap` UD2 at
  `0137:151a31d0`) no longer happens; the tab is removed from the strip and the caption switches
  back before anything else happens, and the UI survives.
- What remains is the **exit crash of the process that ends**: the tab's WebContent helper exits
  when its page is gone, and its exit path faults at the loader return address `004029fb`
  → GPF dialog `Ladybirb`; dismissing it kills that helper only (UI unaffected).
  Closing the last tab makes the UI itself exit the same way (→ `Ladybirb` dialog, then the
  `Gdi32` cascade as in `TABCRASH-win95.md`).
- So "closing a tab crashes things" is now down to the pre-existing exit crash; the tab-close
  logic itself is fixed.

## Suggested next step for the parent (not done here)

Locate the exit-path fault at `004029fb` (loader `main` return address; page unreadable when the
dialog is up). Cheap experiment: in `win95_ladybird_main`, after `windows_shutdown()`, call
`ExitProcess(rc)` (or `_exit(rc)`) directly instead of returning through the loader/CRT exit
path, and/or dump the address-space state right before returning. If that makes the dialog
disappear, the culprit is in the CRT/atexit/DLL-detach path; if not, it is the Win95
`ExitProcess` teardown itself (threads still alive at exit?). Note the old multicall exe (no
loader) showed the same class of post-exit fault in KERNEL32 (`PKGTEST-win95.md`, File→Exit),
so it is not new to the DLL split.

## Files / screenshots

- Report: `/workspace/port/TABFIXCHECK-win95.md`
- VM dir: `/workspace/win95vm/tabfixcheck/` (`tabfixcheck.qcow2`, `share/`, `shots/`, `tf.py`,
  `cursor.py`, `vmserial-tabfix.log`)
- Screenshots in `/workspace/port/screenshots-win95/`:
  - `tabfix-00-scandisk-fixit.png`, `tabfix-00-desktop.png`, `tabfix-00-launch-console.png`,
    `tabfix-01-about-blank.png` — boot + launch
  - `tabfix-A1-ctrlt-2tabs.png` — Ctrl+T: 2 tabs (`about:blank`, `New Tab`)
  - `tabfix-A2-ctrlw-3s-dialog.png`, `tabfix-A3-ctrlw-10s-dialog.png` — Ctrl+W: 1 tab +
    `Ladybirb` GPF dialog
  - `tabfix-A6-details-dialog.png`, `tabfix-A6-details-crop.png` — Details: `0000:004029fb`
  - `tabfix-A8-details-stackdump.png`, `tabfix-A8-stackdump-crop.png` — stack dump with
    `D:\LADYBIRB-WIN95-ALPHA\LADYBIRB.DLL`
  - `tabfix-A11-console-behind-dialog.png` — console window behind the dialog
  - `tabfix-A13-console-after-dialog.png`, `tabfix-A13-console-2x.png` — console after Close
    (last lines: PID 4290849349 `destroy_top_level_traversable` / `set_system_visibility_state`)
  - `tabfix-A14-browser-alive.png` — browser still there after Close
  - `tabfix-A15-about-settings-after-close.png` — Ctrl+L → `about:settings` renders
  - `tabfix-B1-ctrlt-again.png`, `tabfix-B2-ctrlw-dialog-again.png`, `tabfix-B4-details-again.png`
    — second Ctrl+T / Ctrl+W
  - `tabfix-C1-lasttab-ctrlw-dialog.png`, `tabfix-C3-lasttab-details.png`,
    `tabfix-C3-console-2x.png`, `tabfix-C5-gdi32-dialog.png`, `tabfix-C5-gdi32-crop.png`,
    `tabfix-C7-desktop-clean.png` — closing the last tab
  - `tabfix-S4-serial-ctrlt.png`, `tabfix-S5-serial-ctrlw-dialog.png`,
    `tabfix-S6-serial-ctrlw-8s.png`, `tabfix-S7-serial-after-dialog.png`,
    `tabfix-S8-serial-example-com.png` — serial-logged run

QEMU was quit via the monitor (`quit`) at the end.

