# TABCRASH-win95 — "closing a tab crashes things" reproduced in QEMU/Win95 (2026-12-27)

**Result: REPRODUCED.** Closing a tab (Ctrl+W, i.e. File → Close Tab / accelerator `ID_CLOSE_TAB`)
makes the **UI (browser) process** die on a VERIFY in `AK::Function`:

    VERIFICATION FAILED: may_defer || !called_from_inside_function at /workspace/src/ladybird-prerust/AK/Function.h:282

Win95 shows the GPF dialog **`Ladybirb` — "This program has performed an illegal operation"** with

    LADYBIRB executed an invalid instruction in module LADYBIRB.DLL at 0137:151a31d0.
    EAX=00000000 CS=0137 EIP=151a31d0 EFLGS=00010246
    EBX=15bee0c0 SS=013f ESP=0073bad4 EBP=00000000
    ECX=0073ba94 DS=013f ESI=0073bae0 FS=1a9f
    EDX=00000048 ES=013f EDI=00000000 GS=0000
    Bytes at CS:EIP: 0f 0b 90 90 66 90 66 90 66 90 66 90 66 90 66 90

`0f 0b` = `ud2` = `ak_trap()` (`ak_trap` is at RVA 0x51a31d0 in LADYBIRB.DLL, image base 0x10000000;
verified with an unstripped relink: symbol `ak_trap` at exactly VA 0x151a31d0).

## Environment

- Package: `/workspace/dist/ladybirb-win95-alpha.zip` (sha256 `422168b8…`, the final build-7 zip:
  `LADYBIRB.EXE` 16,398 B + `LADYBIRB.DLL` 114,844,686 B + `share/Lagom`), extracted as-is into
  `/workspace/win95vm/tabcrash/share/` → `D:\ladybirb-win95-alpha\…`.
- VM: copy of `win95net.qcow2` → `/workspace/win95vm/tabcrash/tabcrash.qcow2`; QEMU
  `-m 64 -cpu pentium -vga cirrus -hda … -drive file=fat:rw:…/share,format=raw,if=ide
  -display none -monitor unix:/tmp/qm-tab.sock -qmp unix:/tmp/qmp-tab.sock
  -serial file:/tmp/vmserial-tab.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`.
- Boot: ScanDisk ("Fix It" → "Skip Undo"), Enter Network Password → Enter, Set Windows Password → Esc.
- Driver: `/workspace/win95vm/tabcrash/vmtab.py` (HMP screendump/sendkey + QMP input-send-event chords and buttons).
- All screenshots: `/workspace/port/screenshots-win95/tabcrash-*.png` (640×480).

## Reproduction (exact steps)

1. Start → Run → `d:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank` → Enter.
   ~20 s later the window `about:blank - Ladybirb` appears, one tab `about:blank`
   (`tabcrash-launch1.png` console, `tabcrash-launch2.png` window).
2. Ctrl+T (New Tab) → second tab `about:newtab`, title `New Tab - Ladybirb` (`tabcrash-tab-new2.png`).
3. **Ctrl+W (Close Tab).** Within ~1 s:
   - the tab strip and title bar **do not change** (tab strip still shows both tabs, second one
     raised; caption still `New Tab - Ladybirb`) → `tabcrash-after-ctrlw-1.png`;
   - then the GPF dialog **Ladybirb** appears (`tabcrash-after-ctrlw-2.png`, `-3.png`).
4. `Tab` → `Space` (activates **Details>>**) → `tabcrash-details1.png` shows the details above.
5. After OK on that dialog (click / Enter) a **second** GPF dialog appears, titled **`Gdi32`**:

       GDI32 caused an invalid page fault in module <unknown> at 0000:004029fb.
       EAX=00000000 CS=0137 EIP=004029fb EFLGS=00010246
       EBX=0073fcb8 SS=013f ESP=0073fca4 EBP=0073fcd8
       ECX=0073fca4 DS=013f ESI=81610900 FS=26cf
       EDX=00000000 ES=013f EDI=00000000 GS=0000
       Bytes at CS:EIP: (unreadable)

   (`tabcrash-after-close-dialog2.png`, `tabcrash-gdi32-details.png`, `tabcrash-s-gdi32-details-crop.png`).
   0x004029fb is in `LADYBIRB.EXE` `.text` — it is the instruction right after the
   `call *%eax` that calls `win95_ladybird_main(argc, argv)` in `Win95Loader.c:main()`
   (objdump of the shipped exe: `4029f9: ff d0 call *%eax`, `4029fb: 8d 65 f4 lea -0xc(%ebp),%esp`).
   While this dialog is up the browser window is still drawn; when it is OK'd the browser window
   disappears and the remaining helper processes log transport/select errors and can produce
   further GPF dialogs (e.g. `Renderer … Failed to create event loop wake socketpair: Error 0000013d`
   → `VERIFICATION FAILED: false at Libraries/LibCore/EventLoopImplementationWindows.cpp:62`).

### Variants tried

| test | result |
|---|---|
| Ctrl+T, then **Ctrl+W** (2 tabs, close the active 2nd tab) | **crash, same place** (details identical: `0137:151a31d0`) |
| **Ctrl+W with only 1 tab** (close the last tab) | **same crash**: content area goes grey, window stays, GPF dialog `Ladybirb`, same `0137:151a31d0` (`tabcrash-last-w1.png`, `last-w2.png`, `last-w3-details-crop.png`) |
| left-click the other tab in the tab strip | works (selects that tab; `tabcrash-lclick-firsttab.png`) |
| middle-click a tab (TabStrip `WM_MBUTTONDOWN` → same `on_close_tab` → `request_to_close_tab`) | **no reaction in the VM** — QMP middle-button events did not reach the app (apparently the Win95 PS/2 mouse driver in this VM is 2-button), so this could not be exercised in QEMU. Code path is the same as Ctrl+W (`on_close_tab` → `request_to_close_tab`). |

Both Ctrl+W cases crash at the same instruction, so the bug is not about which tab or about the
last-tab path (`m_tabs.is_empty()` → `DestroyWindow` is never reached).

## Console output (full log via serial, second run)

Run: `command.com /c d:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank 2> com1`
(QEMU `-serial file:/tmp/vmserial-tab.log`; saved as `win95vm/tabcrash/vmserial-tab-crash.log`).
After the usual `Unable to set console mode` ×5 and `/res/color-schemes/Default.ini` flood
(UI PID 4290800205), Ctrl+T then Ctrl+W gives exactly:

    319.018 LADYBIRB(4290868021): TraversableNavigable::destroy_top_level_traversable: No browsing context?
    VERIFICATION FAILED: may_defer || !called_from_inside_function at /workspace/src/ladybird-prerust/AK/Function.h:282
    319.196 LADYBIRB(4290868021): ConnectionFromClient::set_system_visibility_state: Did not find a page with ID 0

and after the GPF dialog is dismissed (children lose the UI process):

    371.125 LADYBIRB(4290867941): TransportSocketWindows::read_as_many_messages_as_possible_without_blocking: Error 0000013d when formatting code 00002736
    371.184 LADYBIRB(4290867941): EventLoopImplementationWindows::pump: select failed: 10038
    371.295 LADYBIRB(4290862525): … Error 0000013d …           371.364 LADYBIRB(4290848677): … Error 0000013d …
    371.486 LADYBIRB(4290862525): EventLoopImplementationWindows::pump: select failed: 10038
    371.528 LADYBIRB(4290848677): EventLoopImplementationWindows::pump: select failed: 10038
    371.692 LADYBIRB(4290867941) Renderer(4290879077): Failed to create event loop wake socketpair: Error 0000013d when formatting code 00002747
    VERIFICATION FAILED: false at /workspace/src/ladybird-prerust/Libraries/LibCore/EventLoopImplementationWindows.cpp:62

Same crash visible in the on-screen console (crops): `tabcrash-drag1-console-2x.png` (run 1),
`tabcrash-after-close-console-2x.png` (run 1 after OK), `tabcrash-last-close2-console-2x.png`
(last-tab run; there the UI PID is 4290815865, the WebContent PID 4290880501, and it also prints
`ConnectionFromClient::set_has_focus: Did not find a page with ID 0`).

## Which process crashes?

The **UI (browser) process**, not the helper:

- The two log lines from PID 4290868021 (the WebContent process of the tab being closed) *bracket*
  the `VERIFICATION FAILED` line (319.018 → 319.196, 178 ms apart) and that PID keeps printing after
  it → the WebContent process is alive at that point. The `VERIFICATION FAILED` line has no PID
  prefix (`ak_verification_failed` prints it directly) → it comes from the other process, the UI.
- Closing the GPF dialog makes the browser window vanish; the remaining helpers then log
  `Error 0000013d` / `select failed: 10038` because their peer (the UI process) is gone.
- The UI is the only process that runs `WebContentClient::did_close_browsing_context` /
  `ViewImplementation::on_close` (see below).

## Faulting code path (best analysis)

Every tab gets its own WebContent process on Win95 (spare WebContent processes are disabled,
commit 5ecd3e8ca8), with page index 0 in each.

1. Ctrl+W → accelerator `ID_CLOSE_TAB` → `BrowserWindow::on_command` (UI/Win32/BrowserWindow.cpp:992)
   → `BrowserWindow::request_to_close_tab(m_current_tab)` → `Tab::request_close()` (Tab.cpp:25)
   → `WebContentView::request_close()` → `ViewImplementation::request_close()`
   → IPC `async_request_close(page_id 0)`.
2. WebContent (PID 4290868021): `ConnectionFromClient::request_close(0)` (ConnectionFromClient.cpp:1389)
   → `TraversableNavigable::close_top_level_traversable()` → `definitely_close_top_level_traversable()`
   → traversal step → `destroy_top_level_traversable()` (TraversableNavigable.cpp:1283):
   `active_browsing_context()` is null → prints `TraversableNavigable::destroy_top_level_traversable:
   No browsing context?` (line 1299) → `page().client().page_did_close_top_level_traversable()`
   → IPC `did_close_browsing_context(0)` → `PageHost::remove_page(0)`.
3. UI: `WebContentClient::did_close_browsing_context(0)` (WebContentClient.cpp:634)
   → `view->on_close()` — an `AK::Function<void()>` member of `ViewImplementation`
   (Libraries/LibWebView/ViewImplementation.h:183), assigned in `BrowserWindow::initialize_tab`
   (UI/Win32/BrowserWindow.cpp:613):

       view.on_close = [this, &tab]() {
           if (auto index = tab_index(tab); index.has_value())
               close_tab(*index);
       };

   → lambda → `BrowserWindow::close_tab(index)` (BrowserWindow.cpp:561) →
   **`m_tabs.remove(index)`** → `~Tab` → `~WebContentView` (the tab owns the WebContentView with `OwnPtr`)
   → `~ViewImplementation` → member destructors → **`~Function()` on the very `on_close`
   object whose `operator()` is still on the stack** → `Function::clear(false)`
   (AK/Function.h:276-282):

       bool called_from_inside_function = m_call_nesting_level > 0;   // == 1 here
       VERIFY(may_defer || !called_from_inside_function);             // may_defer = false → FAILS

   → `ak_verification_failed(...)` → `ak_trap()` → `ud2` at 0x151a31d0 → GPF dialog `Ladybirb`.

   Corroborating details:
   - In `~WebContentView` (WebContentView.cpp:231) `DestroyWindow(m_hwnd)` runs before the base-class
     member teardown → a `WM_SHOWWINDOW(false)` → `set_system_visibility_state(Hidden)` →
     `async_set_system_visibility_state(0, Hidden)`; the WebContent (which already removed page 0)
     logs `ConnectionFromClient::set_system_visibility_state: Did not find a page with ID 0` at
     319.196, i.e. right after the UI trapped. This also proves the teardown of the view is in progress.
   - The tab strip and window caption are unchanged after Ctrl+W (`tabcrash-after-ctrlw-1.png`):
     `select_tab()`, `update_tab_strip()` and `update_window_title()` (called after `m_tabs.remove` in
     `close_tab`) never ran → the crash is inside `m_tabs.remove(index)`, not after it.
   - `AK::Function::operator()` (AK/Function.h:140-147) bumps `m_call_nesting_level` (member of the
     Function object, `Atomic<u16>`) and its `~Function()` calls `clear(false)` → says exactly this.

### Why Qt doesn't hit it

The Qt UI's close handler has the same shape (`UI/Qt/Tab.cpp:117`: `view().on_close = [this] {
 m_window->definitely_close_tab(tab_index()); }`) but `BrowserWindow::definitely_close_tab`
(UI/Qt/BrowserWindow.cpp:381) calls **`tab->deleteLater()`** — the tab (and the executing
`on_close` Function) is destroyed on the next event loop iteration, after the callback returned.
The Win32 UI's `BrowserWindow::close_tab` destroys it synchronously → bug in the Win32 front-end
(UI/Win32 /*, the Win95-specific code), not in LibWeb.

Also note WM_CLOSE / Alt+F4 (UI/Win32/BrowserWindow.cpp:938) does `DestroyWindow(m_hwnd)` directly
and does NOT go through `on_close`, so the previously known "exit crash" (KERNEL32/GDI32 GPF after
the window closes) is a different path; the `Gdi32 … 0000:004029fb` dialog here is the GPF cleanup
cascade after the UI process is killed, not the root cause.

## Suggested fix (not applied here — report only)

Defer the destruction of the tab / WebContentView out of the `on_close` invocation, e.g. either

- make `close_tab()` move the tab out and destroy it later:

      auto tab = move(m_tabs[index]);
      m_tabs.remove(index);
      …
      Core::deferred_invoke([tab = move(tab)]() mutable { tab.clear(); });   // or tab->deleteLater-like

- or defer the whole close in the `on_close` lambda:

      view.on_close = [this, &tab]() {
          Core::deferred_invoke([this, &tab]() {
              if (auto index = tab_index(tab); index.has_value())
                  close_tab(*index);
          });
      };

The same self-destruction hazard exists for any other view callback that ends up destroying the
view (today only `on_close` → `close_tab`).

## Screenshots (port/screenshots-win95/)

- `tabcrash-launch1.png`, `tabcrash-launch2.png` — console + `about:blank - Ladybirb` (1 tab)
- `tabcrash-tab-new2.png` — after Ctrl+T: 2 tabs (`about:blank`, `about:newtab`), caption `New Tab - Ladybirb`
- `tabcrash-pre-ctrlw.png` — just before Ctrl+W
- `tabcrash-after-ctrlw-1.png` — ~0.5 s after Ctrl+W: **unchanged tab strip/caption**, content grey
- `tabcrash-after-ctrlw-2.png`, `-3.png` — GPF dialog `Ladybirb`
- `tabcrash-details1.png` — Details>> : invalid instruction in LADYBIRB.DLL at 0137:151a31d0
- `tabcrash-console1.png`, `tabcrash-drag1.png`, `tabcrash-drag1-console-2x.png` — console text: `TraversableNavigable::destroy_top_level_traversable: No browsing context?` / `VERIFICATION FAILED: may_defer || !called_from_inside_function at …/AK/Function.h:282` / `ConnectionFromClient::set_system_visibility_state: Did not find a page with ID 0`
- `tabcrash-after-close-dialog2.png`, `tabcrash-after-close-console-2x.png` — after OK: `Gdi32` dialog + console
- `tabcrash-gdi32-details.png`, `tabcrash-s-gdi32-details-crop.png` — `GDI32 caused an invalid page fault in module <unknown> at 0000:004029fb`
- `tabcrash-after-gdi32-close.png` — browser window gone, helpers logging `Error 0000013d` / `select failed: 10038`
- serial run: `tabcrash-s-tab2.png`, `tabcrash-s-afterw1.png`, `tabcrash-s-afterw2.png`, `tabcrash-s-close-dialog1.png` (Gdi32), `tabcrash-s-gdi32-details.png`, `tabcrash-s-after-gdi32-close.png`
- last-tab run: `tabcrash-last-launch2.png`, `tabcrash-last-w1.png` (grey content, window stays), `tabcrash-last-w2.png` (dialog), `tabcrash-last-w3-details-crop.png` (same 0137:151a31d0), `tabcrash-last-close2.png` + `tabcrash-last-close2-console-2x.png` (last-tab console incl. Renderer VERIFY at EventLoopImplementationWindows.cpp:62)
- tab-strip click tests: `tabcrash-mid-click*.png` (middle-click: no reaction), `tabcrash-lclick-firsttab.png` (left-click selects the other tab)

## Files kept in /workspace/win95vm/tabcrash/

- `tabcrash.qcow2` (throwaway copy of win95net.qcow2), `share/` (fresh unzip of the Ladybirb zip)
- `vmserial-tab-crash.log` (full serial log of the serial run), `vmserial-tab-crash-tail.txt`
- `vmtab.py` (VM driver used), `dbgdll/LADYBIRB.DLL` (unstripped relink used to resolve 0x151a31d0 → `ak_trap`)

QEMU was quit via the monitor (`quit`) after the tests.
