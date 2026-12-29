# HTTPSDEBUGVM-win95 — the HTTPS diagnostic build in the 64 MB pentium VM (2026-12-27)

**Result: the diagnostics work (after the build fix below), the debug build behaves like the
normal one, and the timeline pins the https cost on the Fetch stage (TLS handshake +
certificate verification + response), not on DNS or the UI.**

VM: copy of `win95net.qcow2`, QEMU `-m 64 -cpu pentium -vga cirrus` (i586/no-CMOV build),
QEMU slirp user-net, host CPU. All times below are from the serial log (`2> COM1`).

## 1. Build problem found in the first `httpsdebug` zip — and the fix

`/workspace/dist/ladybirb-httpsdebug.zip` (sha256 `607bbf192c0530b3…`) **contains no diagnostics**:
its `LADYBIRB.DLL` (`728f80e0…`) is byte-identical to the alpha build's DLL (`937f1609…`)
except for 6 PE timestamp bytes. `strings` finds none of `RequestServer: start_request`,
`Request::Transition`, `Resolve list`, `DNS lookup successful` in it.

Cause: the three RequestServer `.obj` files were rebuilt at 17:30 with
`-DREQUESTSERVER_DEBUG=1 -DCURL_DEBUG=1` (the generated `build-win95/Lagom/AK/Debug.h` has
these macros at 0), but `build-win95/lib/librequestserverservice.a` was **not re-archived**
(still the 10:04 build); `build-dll-win95.py` links the `.a` archives, so the link took the
old objects. (Same class of mistake as the earlier stale-`liblagom-webview.a` link.)

Fix (done here):

1. Recompile the 3 objects from `compile_commands.json` with `-DREQUESTSERVER_DEBUG=1 -DCURL_DEBUG=1` appended
   (`Services/RequestServer/{Request,CURL,ConnectionFromClient}.cpp.obj`).
2. Re-archive `lib/librequestserverservice.a` from the 8 objects in the build.ninja order
   (`ConnectionFromClient CURL Request RequestPipe Resolver ResourceSubstitutionMap WebSocketImplCurl EmbeddedCACertificates`).
3. `python3 /workspace/port/win95crt/build-dll-win95.py --out /workspace/win95vm/ladybirb-httpsdbg2 --skip-exe`
   → `LADYBIRB.DLL` 114,846,734 B, sha256 `27ab86de14a1004c5665e945b8370f1c7572256302fdbafb5861b80ac368437a`,
   the 4 debug strings present, PE import check CLEAN.
4. Restored the release archive and rebuilt the 3 objects without the defines afterwards; the release
   build tree again reproduces the alpha DLL (only the 6 timestamp bytes differ).

**Fixed debug package: `/workspace/dist/ladybirb-httpsdebug2.zip`**
(42,661,610 B, sha256 `dc20b90e8df3c5bbc3dce1c08badff2432ef7f1442a81fae367f134b57e00dc8`,
DLL `27ab86de…`, EXE `bf307392…`). Differences vs the first zip: the working DLL, a README section
about the diagnostics, and a fixed `TLSDEBUG.BAT`:

```
ladybirb.exe %* about:blank 2> C:\LBDEBUG.LOG
```

(the old `> C:\LBDEBUG.LOG 2>&1` does not work: Win95 `command.com` does not support `2>&1` —
see FINALCHECK-win95.md. Verified here: `command.com /c echo hello 2> C:\TEST2.TXT` creates the
file; `... 2> COM1` in a .bat captures the app's stderr. Note: starting the exe from an
*interactive* DOS box with `2> file` created an empty file — use the Run dialog / a .bat,
as the README says.)

## 2. VM setup (`/workspace/win95vm/httpsdebugvm/`)

- Share: `ladybirb-httpsdebug.zip` unzipped → `D:\ladybirb-httpsdebug\…`, plus a root `dbg.bat`:
  ```
  @echo off
  set USERPROFILE=C:\LADY
  set APPDATA=C:\LADY
  set LOCALAPPDATA=C:\LADY
  set HOME=C:\LADY
  d:\ladybirb-httpsdebug\LADYBIRB.EXE about:blank 2> COM1
  ```
- `hd.qcow2` = copy of `win95net.qcow2`; QEMU: `-m 64 -cpu pentium -vga cirrus -drive file=hd.qcow2,if=ide,index=0
  -drive file=fat:rw:share,format=raw,if=ide,index=1 -display none -monitor unix:/tmp/qm-hd.sock,server,nowait
  -qmp unix:/tmp/qmp-hd.sock,server,nowait -serial file:/tmp/vmserial-hd.log -netdev user,id=n0 -device ne2k_isa,netdev=n0`.
- Boot: ScanDisk (Fix It ×2 → Skip Undo) → Enter Network Password → Enter → Set Windows Password → Esc → desktop.
  Run dialog: `d:\dbg.bat`. Console `LADYBIRB` (empty: stderr goes to COM1), browser window in ~16 s.
- Start of the log: the usual 24 lines (4 × `Unable to set console mode`, 1 × `Settings.json` missing,
  19 × `/res/color-schemes/Default.ini`), then request 0 starts at VM uptime 70.083.
- Driver: `hd.py` (HMP screendump + QMP keys), `https_probe.py` (Ctrl+L, type URL, Enter, screenshots at
  chosen offsets), `poller.py` (host arrival time of every new serial line, 20 ms poll),
  `click.py`. Logs: `vmserial-httpsdbg.log` (run A), `vmserial-httpshttp.log` (A+B), `vmserial-full.log`
  (A–D, 637 lines), `line-arrival.log` (host arrival times).

## 3. Run A — `https://example.com`, first request after app start (debug build)

[VM uptime seconds, Δ = time since the previous line]

| VM time | Δ | event |
|---:|---:|---|
| 70.083 | | `RequestServer: start_request(0, https://example.com/)` |
| 70.239 | +0.156 | `Request::Transition[0]: Init -> DNSLookup` |
| 70.363 | +0.124 | `DNSLookup -> RetrieveCookie` |
| 70.509 | +0.146 | `RetrieveCookie -> Fetch` |
| 70.554 | +0.045 | `RequestServer: DNS lookup successful` |
| 70.605 | +0.051 | `Resolve list: example.com:443:104.20.23.154,172.66.147.243` |
| 75.976 | **+5.371** | `Fetch -> Complete` (no `Connect` state on this path) |

`start_request` → `Complete` = **5.893 s**; the whole Fetch state is 5.37 s of it.

curl verbose highlights inside Fetch (in order; no per-line timestamps in this run):
`* Added example.com:443:… to DNS cache` → `* Hostname example.com was found in DNS cache` →
`*   Trying 104.20.23.154:443...` → `* ALPN: curl offers h2,http/1.1` →
`* SSL Trust Anchors: / CA Blob from configuration` →
`* SSL connection using TLSv1.3 / TLS_AES_256_GCM_SHA384 / X25519MLKEM768 / id-ecPublicKey` →
`* ALPN: server accepted h2` → `* Server certificate: CN=example.com … Cloudflare TLS Issuing ECC CA 3` →
4 × `* Certificate level n: … EC/prime256v1 … EC/secp384r1 …` → `* subjectAltName: "example.com" matches` →
`* SSL certificate verified via OpenSSL.` → `* Established connection to example.com (104.20.23.154 port 443)` →
`* using HTTP/2` → `* [HTTP/2] [1] OPENED stream` → `> GET / HTTP/2` → `* Request completely sent off` →
`< HTTP/2 200` → `* Connection #0 to host example.com:443 left intact` → `Fetch -> Complete`.

Subsequent requests of the same page (HTTP/2 on the same connection):
`request 1 (s.js)`: 78.557 → 83.423 (Fetch 79.531 → 83.423 = 3.78 s);
`request 2 (favicon.ico)`: 87.478 → 90.421 (Fetch 88.657 → 90.421 = 1.69 s, 404).

Rendering (host screenshots, t = after the Enter key press; `https_probe.py` marks Enter ~0.3 s after keydown):

| t | state | screenshot |
|---:|---|---|
| +2 s, +4 s, +6 s | still loading, title = URL | `httpsdbg-04s.png`, `httpsdbg-06s.png` |
| +9 s | title `Example Domain - Ladybirb`, page still blank | `httpsdbg-09s.png` |
| +12 s | page text rendered | `httpsdbg-12s.png` |
| +20 s | full page (logo, links, br-decompressed content) | `httpsdbg-20s.png` |

**Compare with the non-debug alpha DLL on the same VM** (run 0, same setup, before the debug DLL):
Enter → text visible at **t+6 s**, full page at **t+12 s** (`httpsdbg-nondebug-06s.png`, `-12s.png`).
So the debug logging itself adds ~5-8 s to an https page on this VM (serial + formatting cost).

## 4. Run B — `http://example.com` (same app instance, plain HTTP)

| VM time | Δ | event |
|---:|---:|---|
| 169.529 | | `start_request(3, http://example.com/)` |
| 169.561 | +0.032 | `Init -> DNSLookup` |
| 169.621 | +0.060 | `DNSLookup -> RetrieveCookie` |
| 169.698 | +0.077 | `RetrieveCookie -> Fetch` |
| 169.735 | +0.037 | `DNS lookup successful` |
| 169.757 | +0.022 | `Resolve list: example.com:80:…` |
| 170.216 | **+0.459** | `Fetch -> ReadCache` (304 Not Modified) |
| 170.275 | +0.059 | `ReadCache -> Complete` |

`start_request` → `Complete` = **0.746 s**. curl: `*   Trying 104.20.23.154:80...` →
`* Established connection … port 80` → `* using HTTP/1.x` → `> GET / HTTP/1.1` → `< HTTP/1.1 304 Not Modified` →
`* Connection #1 to host example.com:80 left intact`. Page rendered at **t+2 s** (`httpdbg-02s.png`).

Subsequent: `s.js` 172.005 → 173.073 (1.07 s); `favicon.ico` 174.941 → 177.592 (2.65 s).

## 5. Run C — `https://example.com` again ~2.5 min later (TLS session resumed)

Request 6: `start_request` 251.679 → `Init->DNSLookup` 251.710 → `→RetrieveCookie` 251.771 → `→Fetch` 251.839 →
`Fetch -> ReadCache` 253.304 (+1.411) → `ReadCache -> Complete` 253.366 (+0.062). Total **1.687 s**.
curl: `* Too old connection (161647 ms idle, max idle is 118000 ms), disconnect it` → new TCP connection →
`* SSL reusing session with ALPN 'h2'` → `* SSL connection using TLSv1.3 / … / X25519MLKEM768` — no full
handshake/cert verify. Host arrival timings: `Trying` +0.38 s, `SSL connection using` +0.78 s,
`Established` +0.94 s, `Fetch -> Complete` +1.64 s. Page: text t+4 s, full t+8 s (`httpsarr-04s.png`, `-08s.png`).

## 6. Run D — `https://example.org` (fresh host, full TLS handshake), host-arrival breakdown

Host arrival time of each serial line (20 ms poll; Δ from the `start_request(9)` line, ±0.05 s):

| Δ (host) | line |
|---:|---|
| +0.00 | `start_request(9, https://example.org/)` (VM 320.160) |
| +0.02 | `Init -> DNSLookup` (VM 320.184) |
| +0.10 | `DNSLookup -> RetrieveCookie` (VM 320.267) |
| +0.16 | `RetrieveCookie -> Fetch` (VM 320.332) |
| +0.22 | `DNS lookup successful` (VM 320.357) |
| +0.26 | `Resolve list: example.org:443:104.20.26.136,172.66.157.237` (VM 320.397) |
| +0.41 | `*   Trying 104.20.26.136:443...` (TCP connect) |
| +0.49 | `* ALPN: curl offers h2,http/1.1` (TLS ClientHello) |
| +0.99 | `* SSL connection using TLSv1.3 / TLS_AES_256_GCM_SHA384 / X25519MLKEM768 / id-ecPublicKey` |
| +1.03 | `* Server certificate:` … CN=example.org |
| +1.11 | `* Certificate level 0: … EC/prime256v1 … ecdsa-with-SHA256` |
| +2.15 | `* Certificate level 1: … EC/prime256v1 … ecdsa-with-SHA384` (**1.04 s gap here**) |
| +2.21 | `* Certificate level 2: … EC/secp384r1 …` / level 3 |
| +2.29 | `* subjectAltName: "example.org" matches …` / `* SSL certificate verified via OpenSSL.` |
| +2.33 | `* Established connection …` / `* using HTTP/2` |
| +2.73 | `* Request completely sent off` (after `> GET / HTTP/2` + headers) |
| +2.75 | `< HTTP/2 200` (+ response headers to +2.91) |
| +2.93 | `* Connection #3 to host example.org:443 left intact` |
| +2.95 | `Fetch -> Complete` (VM 323.102) |

`start_request` → `Complete` = **2.94 s** (VM 320.160 → 323.102); Fetch = 2.70 s. Breakdown:
DNS/states ≈ 0.25 s, TCP connect ≈ 0.15 s, **TLS handshake ≈ 0.5–0.58 s**, **certificate chain
verification ≈ 1.3 s**, HTTP/2 request write ≈ 0.4 s, server response ≈ 0.2 s.
Render: t+2 s old page with new URL in title; t+6 s text; t+8 s full page (`httpsorg-02s/06s/08s.png`).
Next requests on the same connection: `s.js` 325.042 → 326.326 (1.28 s), favicon 328.178 → 329.137 (0.96 s).

## 7. Summary table

| load (debug build unless noted) | start_request → Complete | Fetch(+ReadCache) | Enter → text | Enter → full page |
|---|---:|---:|---:|---:|
| https://example.com, first after app start | 5.89 s | 5.37 s | ~12 s | ~20 s |
| https://example.com, 2.5 min later (session resumed) | 1.69 s | 1.41 s | ~4 s | ~8 s |
| https://example.org, fresh host (full handshake) | 2.94 s | 2.70 s | ~6 s | ~8 s |
| http://example.com (304 → ReadCache) | 0.75 s | 0.46 s + 0.06 s | ~2 s | ~2 s |
| https://example.com, non-debug alpha DLL | (no log) | – | ~6 s | ~12 s |

## 8. Interpretation

- **The time is in `Fetch`** (TCP connect + TLS + request/response through libcurl). DNS lookup
  (LibDNS) is 0.1–0.3 s, the RequestServer state machine is <0.2 s, and there are no stalls in the
  UI. On this VM everything completes; no `VERIFICATION FAILED`, no curl errors, page renders
  exactly as with the non-debug build (only slower because of the logging).
- The negotiated connection is **TLSv1.3, TLS_AES_256_GCM_SHA384, key exchange X25519MLKEM768**
  (OpenSSL 3.6's default hybrid post-quantum group), with a 4-cert **ECDSA** chain
  (P-256 leaf + P-256/P-384 intermediates). On our i586 build all of that is software (no
  SSE2/AVX2/AES-NI paths): ML-KEM-768 keygen/encaps/decaps, ECDSA P-256/P-384 verification and
  AES-256-GCM. Even on the host CPU under QEMU the handshake is ~0.5 s and the certificate
  verification ~1.3 s; on a real **133 MHz Pentium** these CPU-bound steps can be tens of
  seconds to minutes — which fits "https just hangs on loading <url>" with no error, while
  plain http loads immediately. (No evidence of a deadlock: every request in all runs reached
  `Fetch -> Complete`.)
- This snapshot has **no separate `Connect` transition** on the normal path (it goes
  `RetrieveCookie -> Fetch`; `Connect` is only used by `CacheLevel::CreateConnection`), so the
  connect/TLS lines appear only in the curl verbose output between `RetrieveCookie -> Fetch`
  and `Fetch -> Complete`.
- Next step for the user: run `ladybirb-httpsdebug2.zip` via `TLSDEBUG.BAT`, type the https URL,
  and report the last 20–30 lines of `C:\LBDEBUG.LOG`. If it stops after `* ALPN: curl offers
  h2,http/1.1` or among the `Certificate level …` lines → CPU-bound TLS/cert verify. If it stops
  before `*   Trying` → DNS. A possible later mitigation is to drop the PQ group
  (e.g. `SSL_CTX_set1_groups_list("X25519:P-256")` / libcurl `CURLOPT_SSL_OPTIONS` knob) and/or
  shorten the chain verification; not done here.

## 9. Files

- VM dir `/workspace/win95vm/httpsdebugvm/`: `hd.qcow2`, `share/` (`dbg.bat`, `ladybirb-httpsdebug/`),
  `hd.py`, `click.py`, `https_probe.py`, `poller.py`, `shots/` (all screenshots),
  `vmserial-httpsdbg.log` (run A), `vmserial-httpshttp.log` (A+B), `vmserial-full.log` (A–D, 637 lines),
  `line-arrival.log` (host arrival times), `https-timeline.txt`, `httpsdbg-timeline.txt`,
  `httpdbg-timeline.txt`, `httpsarr-timeline.txt`, `httpsorg-timeline.txt`.
- Screenshots copied to `/workspace/port/screenshots-win95/`: `httpsdbg-04s/06s/09s/12s/20s.png`,
  `httpsdbg-nondebug-04s/06s/12s.png`, `httpdbg-02s.png`, `httpsarr-04s/08s.png`,
  `httpsorg-02s/06s/08s.png`, `b2-launch1/2.png`.
- Fixed debug package: `/workspace/dist/ladybirb-httpsdebug2.zip` (+ `.sha256`), dir
  `/workspace/dist/ladybirb-httpsdebug2/`; debug DLL also `/workspace/win95vm/ladybirb-httpsdbg2/`.
- QEMU was stopped with monitor `quit`.
