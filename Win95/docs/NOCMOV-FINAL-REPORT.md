# i586 (no-CMOV) build - final link + VM verification (2026-12-27)

Agent `/root/nocmov_finalize`.  Goal: link the Win95 multicall Ladybird against the
no-CMOV dependency rebuild (`deps-i686`, `port/nocmov/lib`) and verify it on a
Pentium-class CPU (no CMOV / SSE).

## Result

**WORKING.** `Ladybird.exe` runs on QEMU `-cpu pentium -m 64`, loads about:settings and
https://example.com over HTTPS with no "invalid instruction" / GPF dialog.

| | |
|---|---|
| exe | `/workspace/win95vm/bin-multicall/Ladybird.exe` |
| size | 144,040,974 B (137.4 MiB, stripped) |
| sha256 | `d331303dfdd487397072adddc63e89358083730e0a3616be71457a967191cc2b` |
| import check | `check_pe.py`: all 9 DLLs OK, **CLEAN** |
| code audit | 0 CMOV, 0 SSE/MMX instructions in executable text |

Deployed: same sha256 in `/workspace/win95vm/share/Ladybird.exe`,
`/workspace/dist/ladybird-win95-alpha/LADYBIRD.EXE` and in the rebuilt
`/workspace/dist/ladybird-win95-alpha.zip` (52,854,001 B,
sha256 `d17ebbf10989e85ea5dbfa781388629e91d7a793bd91d4b53cedd5d99f6b76f3`,
`.zip.sha256` updated).

## Changes made for this step

1. `port/win95crt/relink-win95.py` and `port/win95crt/build-multicall-win95.py`:
   added `NOCMOV = '/workspace/port/nocmov/lib'` and `-L/workspace/port/nocmov/lib`
   **before** `-L/workspace/port/win95crt` in the link command (so libstdc++, libgcc,
   libgcc_eh, libssp, libmingwex, libmingw32, libwinpthread, libmsvcrtfb, libksguid
   come from the i586 no-CMOV rebuilds).
2. `port/win95crt/win95extra.c`: added an `IN6_IS_ADDR_V4MAPPED()` shim (same check as
   the ws2tcpip.h __CRT_INLINE: words[0..4]==0, words[5]==0xffff).  OpenSSL bss_dgram.o
   (built -O0) calls it and Win95 WS2_32 has no such export.  Rebuilt `win95extra.o`
   with the same flags as `build.sh` (no other objects touched).
3. `python3 /workspace/port/win95crt/build-multicall-win95.py` then linked successfully
   (the `IN6_IS_ADDR_V4MAPPED` undefined symbol is gone; no other link errors).
4. dist package: `LADYBIRD.EXE` replaced with the i586 exe; README.TXT requirement line
   changed to "i586 / Pentium-class CPU or later (no CMOV/SSE required)." plus one
   sentence noting the no-CMOV runtime; zip + sha256 rebuilt.

## No-CMOV audit of the exe

`i686-w64-mingw32-objdump -d -j .text Ladybird.exe`:
- `\bcmov` 17 hits, `%(x|y|z)?mmN` 15 hits, `ldmxcsr|emms|...` 1 hit -> 33 hits total.
- All 33 are at 0x5744xxx-0x575dxxx inside **local `.gcc_except_table` symbols**
  (verified by building an unstripped copy with `--no-strip` and mapping every hit
  address to `nm -n` symbols: the nearest preceding symbol is `t .gcc_except_table`
  in every case).  lld places the exception tables for the LibJS exception-heavy
  code as data atoms inside .text, so objdump linear-sweeps them as junk
  instructions.  There is **no CMOV/SSE in real code**.
- (The pre-nocmov exe had 1,000+ real CMOV; with `-cpu pentium` the 10:54 exe GPFs
  immediately - verified in the same VM: "This program has performed an illegal
  operation".)

Also: all 66 archives in `/workspace/deps-i686/lib` and all archives in
`/workspace/port/nocmov/lib` have 0 cmov/SSE per the dependency/nocmov audits.

## VM test (isolated copy)

Setup: `/workspace/win95vm/nocmov-test/` (deleted after the test): copy of
`win95net.qcow2` + copy of the share with the new `Ladybird.exe`
(sha `d331303d...`), own monitor/qmp sockets, own serial log:

    qemu-system-i386 -m 64 -cpu pentium -vga cirrus -hda nocmov.qcow2 \
      -drive file=fat:rw:...,format=raw,if=ide -display none \
      -monitor unix:/tmp/qm-nocmov.sock,server,nowait -qmp unix:/tmp/qmp-nocmov.sock,server,nowait \
      -serial file:/tmp/vmserial-nocmov.log -netdev user,id=n0 -device ne2k_isa,netdev=n0

Steps and result:
- Boot: ScanDisk (from earlier unclean shutdown) fixed the two corrupted DB files,
  Windows 95 booted; "Enter Network Password" (Enter), "Set Windows Password" (Esc).
- Start -> Run -> `d:\run2.bat` -> browser window opens (`about:blank - Ladybird`).
  No GPF / invalid-instruction dialog.  The `--win95-role` helper processes start
  (serial: `Unable to set console mode` x5, Settings.json open warning once).
- Ctrl+L -> `about:settings`: page renders (title "Settings - Ladybird", CSS applied).
  Screenshot: `/workspace/port/screenshots-win95/nocmov-about-settings.png`.
- Ctrl+L -> `https://example.com`: HTTPS (TLS via OpenSSL) loads and renders.
  Screenshot: `/workspace/port/screenshots-win95/nocmov-https-example-com.png`.
- Also: `file:///d:/jstest.html` runs its JS (DOM changes, setInterval title tick,
  test-icon.png decoded via ImageDecoder).

## Caveat found (pre-existing, NOT caused by the no-CMOV link)

`about:settings` renders but its JS-populated content does not appear: the
"Default Zoom Level" dropdown stays empty (no 100%) and the 48px logo is missing.
`about:processes` DOES populate (table of processes with PIDs), i.e. the WebUI socket
works.

This is reproducible with the **pre-nocmov** exe from
`/workspace/port/ipv6/bin-multicall/Ladybird.exe` (10:54, sha... built before the
i586 work) on `-cpu pentium2`, and it is already visible in the 10:18 RAM-test
screenshot `/workspace/win95vm/ramtest/screens/m64_settings.png`.  The 03:57
`about-settings.png` (when it still showed 100% + logo) predates this.  So the
regression happened between ~04:00 and ~10:18, independent of the i586 relink.
Quick facts for whoever picks it up:
- resource:// CSS loads, resource:// images load (data: URL <img src="resource://icons/128x128/app-browser-dark.png"> works),
  and resource:// external ES modules load/execute (import() from a data: page ran
  the module).
- about:processes' WebUILoaded handler works; about:settings' inline handle
  ('loadCurrentSettings') seems never to be sent/handled (no
  "unrecognized interface" warning on COM1 either).
- The logo is drawn when the img is 128px natural size (pre-CSS paint) and vanishes
  once the `header img { height: 48px }` rule applies - separate scaled-image bug.

## Files

- `/workspace/port/win95crt/relink-win95.py` (NOCMOV lib dir)
- `/workspace/port/win95crt/build-multicall-win95.py` (NOCMOV lib dir)
- `/workspace/port/win95crt/win95extra.c`, `win95extra.o` (IN6_IS_ADDR_V4MAPPED shim)
- `/workspace/win95vm/bin-multicall/Ladybird.exe` (new i586 exe)
- `/workspace/win95vm/share/Ladybird.exe` (new i586 exe)
- `/workspace/dist/ladybird-win95-alpha/{LADYBIRD.EXE,README.TXT}`,
  `/workspace/dist/ladybird-win95-alpha.zip{,.sha256}
- `/workspace/port/screenshots-win95/nocmov-about-settings.png`,
  `/workspace/port/screenshots-win95/nocmov-https-example-com.png`
