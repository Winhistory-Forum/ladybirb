# FINALCHECK-win95 — VM sanity check of the final Ladybirb package (2026-12-27)

**Result: PASS** — every required check passed in a fresh 64 MB Windows 95 OSR2 VM
(`-cpu pentium`, i586, no CMOV) using only the shipped zip.

## Package verified

| file | size | sha256 |
|---|---:|---|
| `ladybirb-win95-alpha.zip` | 42,656,422 B | `422168b8a6d42dccde91e5b3cb0a73a4442f5a1162b8b724a5125dd3b2372e24` |
| `ladybirb-win95-alpha/LADYBIRB.EXE` | 16,398 B | `a645e5ccbf231889d694aa2b456b1bd7aa39eb7cd9e00a94b178dcaa0197a574` |
| `ladybirb-win95-alpha/LADYBIRB.DLL` | 114,844,686 B | `1c109c525f2dd177f15f03b0789fcefc0432a40e2e2e3f80209271a5a3cef1b1` |
| `share/Lagom/**` | 62 files | (same as in the zip) |

The zip was extracted **as-is** (folder names kept) into the VM share, so the VM saw
`D:\ladybirb-win95-alpha\{LADYBIRB.EXE, LADYBIRB.DLL, RUN.BAT, README.TXT, share\Lagom\…}`.

## Setup

- VM: copy of `win95vm/win95net.qcow2` (Win95 OSR2 4.00.1111, TCP/IP + QEMU slirp) →
  `win95vm/finalcheck/final.qcow2`; share `win95vm/finalcheck/share` (the extracted zip only).
- QEMU: `qemu-system-i386 -m 64 -cpu pentium -vga cirrus -hda final.qcow2
  -drive file=fat:rw:…/finalcheck/share,format=raw,if=ide -display none
  -monitor unix:/tmp/qm-final.sock,server,nowait -qmp unix:/tmp/qmp-final.sock,server,nowait
  -serial file:/tmp/vmserial-final.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`
- Boot: ScanDisk (dirty image) → **Fix It** → **Skip Undo** (it fixed
  `C:\LADY\LADYBIRD\LADYBIRD\LADYBI~2.DB`); "Enter Network Password" → Enter;
  "Set Windows Password" → Esc → desktop.
- Launch: Start → Run → `d:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank` → Enter.

## Checks

### 1. Console startup + window caption — PASS

Screenshot `final-01-console-first-lines.png` (≈6 s after Enter): a console window whose
title bar says **LADYBIRB** (renamed) with

    Unable to set console mode
    45.475 +[33;1mLADYBIRB(4290799431)+[0m: Core::System::open: 'D:\LADYBIRB-WIN95-ALPHA/Ladybird/Settings.json' (flags 80) failed: No such file or directory
    Unable to set console mode
    Unable to set console mode
    Unable to set console mode

- The 4 × "Unable to set console mode" are `initialize_console_settings()` in
  `AK/Format.cpp` — one static init per process that loads LADYBIRB.DLL (browser + WebContent
  + RequestServer + ImageDecoder).
- The `Settings.json … No such file or directory` line is the normal first-run read.
- **No** `Resource root … does not exist`, **no** `Failed to load content filters`, **no**
  error lines at all.

~18 s after Enter the browser window appeared: caption **`about:blank - Ladybirb`**
(`final-02-about-blank.png`), tab `about:blank`, menu File/Edit/View/Help, toolbar
Back/Forward/Reload/Home/New Tab/Go, address bar `about:blank`. The console is then filled by
the usual `/res/color-schemes/Default.ini` flood (19 lines; `final-06-console-colorschemes-flood.png`).

### 2. about:settings — PASS

Ctrl+L → `about:settings` → Enter: caption **`Settings - Ladybirb`**, tab `Settings`,
heading **`Ladybirb Settings`**, card `General`, "New Tab Page URL" = `about:newtab`,
"Default Zoom Level" dropdown (empty — the known JS-population regression), CSS and
scrollbar drawn → `final-03-about-settings.png`. (Styled page = `share\Lagom` resources
were found and used: the heading/about page come from there.)

### 3. https://example.com — PASS

Ctrl+L → `https://example.com` → Enter: title/tab/URL update immediately; page content
renders after ~15–20 s → `final-04-https-example-com.png` (logo icon, paragraph,
centred layout). PageDown shows the rest — French/Russian/Spanish text and a blue
`Learn more` link → `final-04b-example-com-scrolled.png`. HTTPS worked through the
embedded CA bundle, no `--certificate` flag.
(Note: the example.com page served today is a one-paragraph document plus `/s.js`-injected
content; both parts rendered. The translation link lines show as dashed underlines.)

### 4. Help → About — PASS (optional)

Menu Help → **About Ladybirb** → dialog titled `About Ladybirb`:
"Ladybirb for Windows 95" / "A 32-bit Win32/GDI front-end for the Ladybird browser engine.
Built from the pre-Rust C++ snapshot with LibWebView." → `final-05-about-dialog.png`
(menu: `final-05a-help-menu.png`).

### 5. Full console log (captured over the serial port) — PASS

The Win95 console has no scrollback (typed text scrolls lines away for good), so the log
was captured instead by starting a second instance from the Run dialog with **stderr
redirected to COM1**:

    command.com /c d:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank 2> com1

- `dbgln` writes to **stderr** (`AK/Format.cpp:1406` `_write(_fileno(stderr), …)`), and
  Win95 `command.com` supports `2>` to a device (`>` to COM1 works too; `2>&1` does NOT).
  QEMU's `-serial file:/tmp/vmserial-final.log` writes it to the host.
- The complete log of that fresh run is exactly **24 lines**
  (`FINALCHECK-serial.log`; full serial log `FINALCHECK-vm-serial-full.log`):

      4 × "Unable to set console mode"                    (4 processes loading the DLL)
      1 × Settings.json missing (first run)
      19 × /res/color-schemes/Default.ini missing         (usual flood)

  Nothing else: **no `VERIFICATION FAILED`, no `[winpthreads] … failed`, no
  `Resource root …`, no `Failed`, no errors.**
- The log did not grow at all (still 24 lines) while this instance loaded `about:settings`
  and `https://example.com` — both loads produced zero warnings/errors.
- The second instance ran fine **alongside the first at 64 MB** (two
  `about:blank - Ladybirb` windows on the taskbar, both loading settings and example.com;
  `final-07-second-instance-about-settings.png`, `final-08-second-instance-example-com.png`)
  → memory is comfortable at 64 MB with the launcher+DLL split.

### 6. Process count — indirect only

`MEMPROF.EXE` was not copied into the share (vvfat's file list is fixed at QEMU start),
so no direct process listing was taken. Indirect evidence: exactly 4 "Unable to set
console mode" static-init lines per direct run = 4 processes loading LADYBIRB.DLL
(browser + WebContent + RequestServer + ImageDecoder) — the same 4 as the build-4
single-exe result (no spare WebContent).

## Observations (non-blocking)

- The config directory name is still `Ladybird`:
  `…\LADYBIRB-WIN95-ALPHA\Ladybird\Settings.json` — as documented in commit
  `3dad7a149e` ("internal identifiers, role names and the data directory keep the
  Ladybird name"). Console title, window captions, About box and settings heading all say
  Ladybirb.
- about:settings zoom dropdown is still empty (pre-existing JS regression, unchanged).
- The exit-crash (Alt+F4 / File → Exit) was not exercised in this run.
- Tooling note: Alt+Tab via HMP `sendkey alt-tab` was flaky here; a QMP
  `input-send-event` chord (key down alt, tab; up tab, alt) always worked.
- QEMU was quit via monitor (`quit`); `final.qcow2` is a throwaway copy of the master image.

## Screenshots (in `port/screenshots-win95/`)

- `final-01-console-first-lines.png` — console `LADYBIRB`, first lines + Settings.json
- `final-02-about-blank.png` — `about:blank - Ladybirb` window
- `final-03-about-settings.png` — `about:settings` ("Ladybirb Settings")
- `final-04-https-example-com.png` — https://example.com rendered
- `final-04b-example-com-scrolled.png` — scrolled (more text + "Learn more")
- `final-05a-help-menu.png` — Help menu with "About Ladybirb"
- `final-05-about-dialog.png` — About dialog
- `final-06-console-colorschemes-flood.png` — console `/res/color-schemes` flood
- `final-07-second-instance-about-settings.png` — 2nd instance (serial-captured run) about:settings
- `final-08-second-instance-example-com.png` — 2nd instance example.com

## How to repeat the serial log capture

1. QEMU with `-serial file:/tmp/vmserial-<name>.log` (as above).
2. Run: `command.com /c d:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank 2> com1`
3. Read `/tmp/vmserial-<name>.log` on the host.
