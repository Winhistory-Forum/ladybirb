# RANDFIXCHECK-win95 — main Ladybirb package (OpenSSL fixed-seed fallback) in the 64 MB pentium VM (2026-12-27)

**Result: PASS.** The current package (`ladybirb-win95-alpha.zip`, sha256 `1a8dbbf9…`, DLL `e9d01fc0…`)
loads HTTPS in the 64 MB `-cpu pentium` VM: `https://example.com` shows text at **t+5.0 s** and the
full page at **t+9.5 s**, `https://example.org` at **t+2.4 s / t+4.6 s**, `http://example.com` at
**t+1.9 s / t+3.9 s** (all with the same ink values as the fasttls check: 47 blank / 2316 text /
3580 full page). No crash, no dialog, no SSL/curl/VERIFICATION lines. Same as the fasttls baseline
(5.7/10.1 s) within noise.

**Key observation: the fixed-seed fallback branch does NOT trigger in the VM.** RequestServer's
first `RAND_status()` call goes through OpenSSL's `RAND_poll` → the `CryptAcquireContextW` shim
(flags `f0000040` = CRYPT_VERIFYCONTEXT|CRYPT_SILENT, type 1 = PROV_RSA_FULL). The first call fails
with `err=2148073481` (0x80090009 NTE_BAD_FLAGS), the shim retries with the flags stripped and
**succeeds** (`stripped err=0 … ok=1`), so OpenSSL is seeded from CryptoAPI in the VM,
`RAND_status()` is **1**, and the `if (RAND_status() == 0)` branch (RAND_add + dbgln) is skipped.
The `RequestServer: OpenSSL RNG was not seeded…` line is therefore **absent** (0 occurrences in the
serial log). That is the expected/correct behaviour where CryptoAPI works; the VM cannot exercise
the fallback itself — the ThinkPad (where CryptAcquireContext fails even after the retries) is the
real test of that branch.

## Package under test

| file | size | sha256 |
|---|---:|---|
| `/workspace/dist/ladybirb-win95-alpha.zip` | 42,655,656 B | `1a8dbbf9f1805625d27f0e1a6d54654befd2ef626ca3f713600d41b01609c737` (matches `.sha256`) |
| `ladybirb-win95-alpha/LADYBIRB.DLL` (zip + VM share) | 114,846,222 B | `e9d01fc01bdf7f0a5cfd80bc7d8607de84002bc948968423656a957aa686f6a6` |
| `ladybirb-win95-alpha/LADYBIRB.EXE` | 16,398 B | `40951a4a141906a66c7dea7424eeba5ded29cdd8ff7903abe30c0054cab904c7` |

Strings in the DLL confirm the new code is in this build:
`RequestServer: OpenSSL RNG was not seeded by the OS; using a fixed fallback seed (RAND_status={})`,
`X25519:P-256:P-384`, `[win95crypt] CryptAcquireContextA(container=%s, provider=%s, type=%lu, flags=%lx) failed err=%lu; stripped err=%lu; newkeyset err=%lu; ok=%d`.

## Setup (`/workspace/win95vm/randfixcheck/`)

- Share `share/` = the zip unzipped → `D:\ladybirb-win95-alpha\{LADYBIRB.EXE, LADYBIRB.DLL, share\Lagom\…}`,
  plus `share\go.bat`:

      @echo off
      set USERPROFILE=C:\LADY
      set APPDATA=C:\LADY
      set LOCALAPPDATA=C:\LADY
      set HOME=C:\LADY
      d:\ladybirb-win95-alpha\LADYBIRB.EXE about:blank 2> COM1

- `randfix.qcow2` = copy of `win95net.qcow2` (Win95 OSR2 4.00.1111, TCP/IP + QEMU slirp).
- QEMU: `qemu-system-i386 -m 64 -cpu pentium -vga cirrus -drive file=randfix.qcow2,if=ide,index=0
  -drive file=fat:rw:share,format=raw,if=ide,index=1 -display none -monitor unix:/tmp/qm-rf.sock,server,nowait
  -qmp unix:/tmp/qmp-rf.sock,server,nowait -serial file:/tmp/vmserial-rf.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`.
- Boot: ScanDisk (`LADYBI~2.DB damaged` → **Fix It**: Enter; **Skip Undo**: Alt+S, 87% fixed) →
  Enter Network Password (Enter) → Set Windows Password (Esc) → desktop.
- Run dialog `d:\go.bat` → console window `LADYBIRB` ~10 s later; browser window
  `about:blank - Ladybirb` ~18 s after that.
- Drivers: `rf.py` (HMP screendump + QMP keys), `probe.py` (Ctrl+L → type URL → Enter, poll
  screendump ~0.1 s, ink = dark pixels <100 in the content region x 25–610, y 115–440),
  `click.py`. Shots in `shots/`, timelines in `*-timeline.txt`, serial copy `vmserial-rf.log`.

## Results (host seconds after the Enter key press)

| load | Enter → text (ink 2316) | Enter → full page (ink 3580) | screenshots |
|---|---:|---:|---|
| `https://example.com` (fresh host, first load after start) | **t+5.0 s** | **t+9.5 s** | `randfix-02-example-com-firstink.png`, `randfix-03-example-com-10s.png`, `randfix-04-example-com-final.png` |
| `https://example.org` (fresh host) | **t+2.4 s** | **t+4.6 s** | `randfix-05-example-org-06s.png` |
| `http://example.com` | **t+1.9 s** | **t+3.9 s** | `randfix-06-http-example-com-04s.png` |

All screenshots in `/workspace/port/screenshots-win95/` (`randfix-*.png`): `randfix-01-about-blank.png`
(the `about:blank - Ladybirb` window), the three loads above, `randfix-07-console-empty.png`
(Alt+Tab to the LADYBIRB console: black, because stderr went to COM1).

Titles/address bars observed: `Example Domain - Ladybirb` with `https://example.com/`, then
`https://example.org/`, then `http://example.com/`. The missing big h1 heading is the same known
rendering quirk as in the baseline. The app stayed alive after all three loads and after Alt+Tab
back and forth.

## Serial log (COM1), complete and verbatim — 25 lines / 3047 bytes

```
Unable to set console mode
37.803 LADYBIRB(4290799957): Core::System::open: 'C:\LADY/Ladybird/Settings.json' (flags 80) failed: No such file or directory
Unable to set console mode
[win95crypt] CryptAcquireContextA(container=(null), provider=(null), type=1, flags=f0000040) failed err=2148073481; stripped err=0; newkeyset err=0; ok=1
Unable to set console mode
Unable to set console mode
45.417 LADYBIRB(4290799957): Core::System::open: '/res/color-schemes/Default.ini' (flags 80) failed: No such file or directory
... (19 such color-schemes lines, 45.417 – 46.387, PID 4290799957)
```

Counts: 4 × `Unable to set console mode` (static console init of the 4 processes), 1 × Settings.json
missing (normal first run), **1 × `[win95crypt]`**, 19 × color-schemes (known flood), **0 × RNG
line, 0 × SSL/curl, 0 × VERIFICATION FAILED, 0 × `[winpthreads]`**. The log did not grow at all
during the three page loads (3047 bytes before and after).

### Reading the `[win95crypt]` line

- It sits between the 2nd and 3rd child-process `Unable to set console mode` lines, i.e. it comes
  from the **RequestServer** process at startup: the UI process starts first (Settings.json line),
  then `Application::launch_request_server()` (RequestServer) and `launch_image_decoder_server()`
  (ImageDecoder) and the WebContent process follow.
- `RAND_status()` is called only in `Services/RequestServer/main.cpp` (new code) — the only
  `RAND_status` caller in the tree. On first use OpenSSL's Windows `RAND_poll` calls
  `CryptAcquireContextW(NULL, NULL, PROV_RSA_FULL=1, CRYPT_VERIFYCONTEXT|CRYPT_SILENT=0xf0000040)`:
  that is exactly the logged call.
- `err=2148073481` = `0x80090009` = `NTE_BAD_FLAGS` (Win95 CryptoAPI 1.0 rejects the two flags).
  The shim's retry with the flags stripped succeeded (`stripped err=0`, `ok=1`), so seeding worked
  and `RAND_status()` returned 1 → the fixed-seed fallback (`RAND_add` of 64 × 0x04 + dbgln) was
  **not** executed in the VM.
- The line proves RequestServer's stderr is connected to COM1 in this run, so the absence of the
  `RequestServer: OpenSSL RNG was not seeded…` line is not a redirection artefact: it simply was
  not printed.

## Caveats / notes

- The fallback path itself (RAND_status()==0 → RAND_add(0x04 × 64) → dbgln) could not be exercised
  in the VM, because CryptoAPI seeding succeeds there after the shim's flag-strip retry. The
  ThinkPad (where `CryptAcquireContextW` fails even after all retries) remains the real test.
- In the VM with a working CryptoAPI the new build behaves identically to the fasttls build
  (example.com 5.0/9.5 s vs 5.7/10.1 s; example.org 2.4/4.6 vs 2.4/4.7).
- Console window is empty by design here (all stderr redirected to COM1 by `go.bat`).
- QEMU stopped with monitor `quit` (`exit_code 0`).
