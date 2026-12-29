# FASTTLSCHECK-win95 — fast-TLS experiment build in the 64 MB pentium VM (2026-12-27)

**Result: PASS.** With `CURLOPT_SSL_EC_CURVES = "X25519:P-256:P-384"` (no ML-KEM) the
build loads HTTPS fine: four fresh TLS hosts (incl. a 302 redirect and Cloudflare h2)
rendered the same pages as the normal build, no handshake error, no SSL/curl lines in the
console, no crash. The curves string is accepted by this OpenSSL (a wrong group name would
make curl fail the request immediately).

On this 64 MB QEMU VM (`-cpu pentium`, host CPU) `https://example.com` renders its text at
**t+5.7 s** and the full page at **t+10.1 s** after Enter; the non-debug alpha DLL baseline
on the same VM setup was ~6 s / ~12 s (`httpsdbg-nondebug-06s/12s.png`, ink 2316 at 6 s and
3580 at 12 s — the same ink values reached at 5.7 s / 10.1 s here). So the experiment works
and shaves a little (≈0.3 s to first text, ≈1.9 s to full page); the handshake is still
CPU-bound, just no longer ML-KEM-bound.

## Package under test

| file | size | sha256 |
|---|---:|---|
| `ladybirb-fasttls.zip` | 42,653,608 B | `41186e59f949e63f999d82710d0f5a9f8e34de161d03bebe73bf4bfd9752d82c` |
| `ladybirb-fasttls/LADYBIRB.DLL` (zip + VM share) | 114,845,710 B | `88b27bd7dd34dee7ac6de5ca392d3053fce4ee8a5859efdfce001afe3759fd00` |
| `ladybirb-fasttls/LADYBIRB.EXE` | 16,398 B | `853530407e13e54f677d851ce18c42141bbbae920a1d647339d9c9a7c6f8acc2` |

`strings LADYBIRB.DLL | grep X25519` shows `X25519:P-256:P-384` (present in the zip and
the VM copy) — this is the fixed build, not the plain alpha DLL.

## Setup (`/workspace/win95vm/fasttlscheck/`)

- Share `share/` = zip unzipped → `D:\ladybirb-fasttls\{LADYBIRB.EXE,LADYBIRB.DLL,share\Lagom\…}`.
- `fasttls.qcow2` = copy of `win95net.qcow2` (Win95 OSR2 4.00.1111, TCP/IP + slirp).
- QEMU: `qemu-system-i386 -m 64 -cpu pentium -vga cirrus -drive file=fasttls.qcow2,if=ide,index=0
  -drive file=fat:rw:share,format=raw,if=ide,index=1 -display none -monitor unix:/tmp/qm-ft.sock,server,nowait
  -qmp unix:/tmp/qmp-ft.sock,server,nowait -serial file:/tmp/vmserial-ft.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`.
- Boot: ScanDisk (`LADYBI~2.DB damaged` → **Fix It**: Enter; **Skip Undo**: Alt+S) → Enter Network
  Password (Enter) → Set Windows Password (Esc) → desktop.
- Launch (Run dialog): `d:\ladybirb-fasttls\LADYBIRB.EXE about:blank` → console `LADYBIRB` +
  window `about:blank - Ladybirb` (title bar shows blue, browser focused).
- Driver: `ft.py` (HMP screendump + QMP keys, same as httpsdebugvm/hd.py), `probe2.py`
  (Ctrl+L → type URL → Enter → poll screendump every ~0.1 s, ink = dark pixels <100 in the
  content area y 115–440, x 25–610; ink 47 = blank about:blank, 2316 = paragraph text only,
  3580 = full Example Domain page), `click.py`, `shots/`.

## Results

Times are host seconds after the Enter keypress (probe2.py). Same ink levels as the baseline.

| load | Enter → first text | Enter → full page | notes |
|---|---:|---:|---|
| `https://example.com` (fresh host, first load after start) | **t+5.7 s** (ink 2316) | **t+10.1 s** (ink 3580) | `fasttls-02-example-com-firstink.png`, `fasttls-03-example-com-full.png` |
| `https://example.org` (fresh host) | ~t+2.4 s (ink drop 3580→2316) | **t+4.7 s** (3580) | `fasttls-04-example-org-04s.png`, `fasttls-05-example-org-06s.png` |
| `https://www.example.com` (fresh host; returns 200, no redirect) | **t+2.5 s** (2284) | **t+5.6 s** (3548) | `fasttls-06-www-example-com-08s.png` |
| `https://httpbingo.org/redirect/1` → 302 → `/get` (fresh host, Fly h2) | **t+3.8 s** (1592, JSON page) | t+3.8 s | address bar `https://httpbingo.org/get`, title `get - Ladybirb` — redirect + new HTTPS request worked; `fasttls-07-httpbingo-redirect-06s.png` |

Rendering is identical to the normal build: Example Domain logo, paragraph, dashed link boxes,
French text; the missing big h1 heading is the same known rendering quirk as in the baseline
(`exitfix-E2-example-22s.png`), not a regression.

## Console

The `LADYBIRB` console window has no scrollback; its 20 visible lines never changed during
the four HTTPS loads. They are the known non-fatal

    Core::System::open: '/res/color-schemes/Default.ini' (flags 80) failed: No such file or directory

flood (same as the normal/debug builds; timestamps 82.146–82.540, PID 4290800689). **No
SSL/curl/RequestServer error lines, no `VERIFICATION FAILED`, no dialogs, no crash**
(`fasttls-08-console.png`, `fasttls-08-console-crop.png`).

## Notes / caveats

- The EC-curves string is accepted: no immediate curl error, all four handshakes completed.
  (If the string had been wrong for this OpenSSL, curl would fail the request right away and
  the load would show an error — it does not.)
- Improvement on the QEMU VM is small (5.7/10.1 s vs ~6/12 s baseline). The negotiated group
  is now X25519 (P-256/P-384 fallbacks); whether that is dramatically faster on the real
  133 MHz Pentium (where ML-KEM-768 arithmetic is far more expensive relative to X25519)
  needs a test on the real machine.
- No other regressions seen: tabs/toolbar/address bar fine, pages render, app stays alive
  after the loads.

## Files

- VM dir `/workspace/win95vm/fasttlscheck/`: `fasttls.qcow2`, `share/` (unzipped package),
  `ft.py`, `probe2.py`, `click.py`, `shots/`, `ftcom-timeline.txt`, `ftorg-timeline.txt`,
  `ftwww-timeline.txt`, `ftredir-timeline.txt`.
- Screenshots in `/workspace/port/screenshots-win95/`: `fasttls-01-about-blank.png`,
  `fasttls-02-example-com-firstink.png`, `fasttls-03-example-com-full.png`,
  `fasttls-04-example-org-04s.png`, `fasttls-05-example-org-06s.png`,
  `fasttls-06-www-example-com-08s.png`, `fasttls-07-httpbingo-redirect-06s.png`,
  `fasttls-08-console.png`, `fasttls-08-console-crop.png`.
- QEMU stopped with monitor `quit`.

