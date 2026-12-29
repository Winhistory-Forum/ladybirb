# PKGTEST-win95 — acceptance test of the alpha build-2 package (2026-12-27)

Result: **PASS for the final zip** `5b37fe83...` (exe `188b32bd...`).
The first build-2 zip (`db6640d4...`, exe `e89445bb...`) **FAILED** — it was packed
with a stale exe (see "History" below).

## Setup

- Package: `/workspace/dist/ladybird-win95-alpha.zip` (54,216,916 B,
  sha256 `5b37fe83c27989b48797b860bda68ff97651ca54870d7ac8616a56b56c786971`),
  extracted flat into `/workspace/win95vm/pkgtest/share/` → `d:\ladybird-win95-alpha\`
  (vvfat shows the folder as `LADYBI~1`, long name `ladybird-win95-alpha`).
  `LADYBIRD.EXE` sha256 `188b32bd3ad1a15e0091daf4d1994438796c37e5f3bcac24464f9743f5b8df0c`
  (144,042,510 B), `share/Lagom` = 62 files as in the zip.
- VM: copy of `win95net.qcow2` → `/workspace/win95vm/pkgtest/pkgtest.qcow2`,
  QEMU `-m 64 -cpu pentium -vga cirrus -hda pkgtest.qcow2
  -drive file=fat:rw:/workspace/win95vm/pkgtest/share,format=raw,if=ide
  -netdev user,id=n0 -device ne2k_isa,netdev=n0`, monitor `/tmp/qm-pkg.sock`,
  serial `/tmp/vmserial-pkg.log`.
- Boot: ScanDisk (dirty image), "Enter Network Password" Enter, "Set Windows
  Password" Esc, then desktop. ScanDisk was needed after every QEMU reset because
  Win95's FAT for the vvfat share (and `C:\LADY\LADYBIRD\*.DB` written by RUN.BAT
  runs) gets dirty on an abrupt reset.

## History: the first build-2 zip (`db6640d4...`) is NOT ok

VM run of exe `e89445bb...` (packed 12:27:16) reproduced the user's crash.
Console (screenshot `pkg2-stale-exe-crash-console.png`):

    69.931 LADYBIRD: Core::System::open: 'D:\LADYBIRD-WIN95-ALPHA/Ladybird/Settings.json' (flags 80) failed: No such file or directory
    77.961 LADYBIRD: Core::System::open: 'D:\share\Lagom/ladybird/default-config/BrowserContentFilters.txt' (flags 80) failed: No such file or directory
    77.981 LADYBIRD: Failed to load content filters: open: No such file or directory (errno=2)
    UNEXPECTED ERROR: stat: No such file or directory (errno=2) at /workspace/src/ladybird-prerust/UI/Win32/WebContentView.cpp:62
    164.341 ... TransportSocketWindows::read_as_many_messages_as_possible_without_blocking: Error 0000013d when formatting code 00002736
    164.375 ... EventLoopImplementationWindows::pump: select failed: 10038

…then the "LADYBIRD führte eine ungültige Anweisung … bei 0137:055a3040 aus, Bytes 0f 0b …" dialog (UD2).
Cause: the exe had been linked at 12:26:40, *before* `liblagom-webview.a` was
re-archived with commit d8912ef412 (12:33:49); the "Resource root … does not
exist" string is absent from that exe. So the flat `share/Lagom` lookup never ran
and the resource root stayed `D:\share\Lagom` (missing). A fresh link then (sha
`2143d1da…`) and the final relink (sha `188b32bd…`, adds the Thread.cpp
pthread_create diagnostic) both contain the fix; the final zip is the one tested
below.

## Test A — Run dialog: `d:\ladybird-win95-alpha\ladYBIRD.EXE about:blank`

**PASS.**

Screenshots: `pkg2-A-console-first-lines.png` (first console output, ~4 s after
Enter), `pkg2-A-about-blank.png` (browser window ~18 s), `pkg2-about-settings.png`,
`pkg2-https-example-com.png`, `pkg2-A-console-tail-colorschemes.png`.

Exact first console lines (screenshot `pkg2-A-console-first-lines.png`; the
timestamp is seconds since VM boot, PID differs per run):

    Unable to set console mode
    42.222 +[33;1mLADYBIRD(4290799537)+[0m: Core::System::open: 'D:\LADYBIRD-WIN95-ALPHA/Ladybird/Settings.json' (flags 80) failed: No such file or directory
    Unable to set console mode
    Unable to set console mode
    Unable to set console mode

No `Resource root ... does not exist`, no `Failed to load content filters`, no
`UNEXPECTED ERROR`, no `VERIFICATION FAILED`. (The `Settings.json … no such file`
line is the normal first-run read of the not-yet-existing settings file.)

- ~6 s after Enter the browser window appears: title `about:blank - Ladybird`,
  menu File/Edit/View/Help, tab `about:blank`, toolbar Back/Forward/Reload/Home/
  New Tab/Go, address bar `about:blank`.
- Ctrl+L → `about:settings` → Enter: window title `Settings - Ladybird`, tab
  `Settings`, page renders after ~5-10 s: heading "Ladybird Settings", card
  "General", "New Tab Page URL" field with `about:newtab`, "Default Zoom Level"
  dropdown (empty — the known JS-population regression, unrelated). CSS and
  scrollbar are drawn → theme/CSS from `share/Lagom` are being loaded.
- Ctrl+L → `https://example.com` → Enter: title/tab/URL update immediately, page
  content renders after ~20 s: "Example Domain" heading, body text, SVG logo
  (HTTPS via the embedded CA bundle, no `--certificate` flag).
- Console tail after startup (screenshot `pkg2-A-console-tail-colorschemes.png`):
  about 20 lines of

      47.278 +[33;1mLADYBIRD(4290799537)+[0m: Core::System::open: '/res/color-schemes/Default.ini' (flags 80) failed: No such file or directory

  (LibGfx::SystemTheme `get_color()` falls back to the absolute SerenityOS path
  `/res/color-schemes/Default.ini` for every color the theme doesn't define;
  each misses → one line). Harmless noise — the page still has its theme — but it
  fills the console window and scrolls the first lines out of view. Also present
  before this build; a candidate for quieting (e.g. skip the fallback when the
  file doesn't exist) in a later build.

## Test B — Run dialog: `d:\ladybird-win95-alpha\run.bat`

**PASS — RUN.BAT works from the Run dialog, its relative `ladybird.exe` resolves.**

Screenshots: `pkg2-B-runbat-console.png`, `pkg2-B-runbat-aboutblank.png`.

- Run → `d:\ladybird-win95-alpha\run.bat` → Enter: a console window titled
  LADYBIRD appears with

      Unable to set console mode
      49.226 +[33;1mLADYBIRD(...)+[0m: Core::System::open: 'C:\LADY\Ladybird/Settings.json' (flags 80) failed: No such file or directory
      Unable to set console mode
      Unable to set console mode

  i.e. the `set APPDATA=C:\LADY` lines of RUN.BAT took effect (config dir C:\LADY),
  and the browser starts (window `New Tab - Ladybird` → `about:blank - Ladybird`).
- So the Win95 Run dialog runs the .bat with the working directory = the batch
  file's directory; no path change is needed in RUN.BAT (a relative
  `ladybird.exe` is fine).

## Problems found (not blocking)

1. **File → Exit crash (the known exit crash, also happens via the File menu, not
   just Alt+F4).** Closing the browser via File → Exit closes the window, then
   Win95 shows "LADYBIRD caused an invalid page fault in module KERNEL32.DLL at
   0137:bff9a5d0" (screenshot `pkg2-exit-crash.png`). Clicking Close shows the
   same dialog for another faulting thread (e.g. at 0137:bff857e7), several
   times; after ~5 such dismissals the dialog still came back and stopped
   responding to keyboard (mouse still worked; Details toggled). The console
   window belonging to the helper processes stayed on the desktop. Only a VM
   reset got back to a clean desktop. (README already lists the Alt+F4 variant;
   this is the same class of bug and it makes File→Exit effectively unusable.)
   Not investigated further here (it happens after a successful session).
2. Console noise: `/res/color-schemes/Default.ini` flood (see above) and
   `Unable to set console mode` ×5 (AK's console init on Win95; harmless).
3. ScanDisk runs after every QEMU reset because the Win95 FAT on the vvfat share
   + `C:\LADY\LADYBIRD\*.DB` is dirty after an abrupt reset (test-rig only).

## Files

- This report: `/workspace/port/PKGTEST-win95.md`
- Screenshots: `/workspace/port/screenshots-win95/pkg2-*.png`
  (`pkg2-A-console-first-lines.png`, `pkg2-A-about-blank.png`,
  `pkg2-about-settings.png`, `pkg2-https-example-com.png`,
  `pkg2-A-console-tail-colorschemes.png`, `pkg2-B-runbat-console.png`,
  `pkg2-B-runbat-aboutblank.png`, `pkg2-exit-crash.png`,
  `pkg2-stale-exe-crash-console.png`)
- VM copy: `/workspace/win95vm/pkgtest/pkgtest.qcow2`, share with the extracted
  final zip: `/workspace/win95vm/pkgtest/share/ladybird-win95-alpha/`
