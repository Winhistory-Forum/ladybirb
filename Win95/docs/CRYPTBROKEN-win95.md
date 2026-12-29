# CRYPTBROKEN-win95 — QEMU validation with CryptoAPI broken in the guest (2026-12-27)

**Result: PASS (normal speed, custom RAND_METHOD DLL e6951c64…).** With the Win95 CryptoAPI provider
disabled in the guest (guest configuration only, no code shim), the build prints
'using a deterministic fallback RNG (RAND_status=1)' and loads https://example.com and
https://example.org over TLS: first text at t+4.8 s / full page at t+9.2 s after Enter for
example.com; example.org renders by ~t+4.3 s. No
'SSL handshake failed' / 'Insufficient randomness' lines. The two earlier fallback attempts
(RAND_add, and RAND_get0_primary + EVP_RAND_reseed) both FAILED in this same guest with
RAND_status=0 — see Rounds 1-2. Speed-emulation (-icount) test is in ICOUNT-win95.md.

## Guest configuration (persists in cryptbroken.qcow2)

- cryptbroken.qcow2 = copy of win95net.qcow2 (Win95 OSR2 4.00.1111, TCP/IP + slirp).
- d:\cryptooff.bat (in the share): ren c:\windows\system\rsabase.dll rsabase.off. Run once via
  Start → Run. Output on COM1 confirmed: RSABASE.DLL 71,440 → RSABASE.OFF 71,440. rsabase.off is
  still there after reboots (d:\check.bat → COM1 log). C:\WINDOWS\Start Menu\Programs\StartUp is
  empty.
- QEMU: -m 64 -cpu pentium -vga cirrus -drive cryptbroken.qcow2 + -drive fat:rw:share,
  slirp NIC (ne2k_isa), -display none, monitor /tmp/qm-cb.sock, QMP /tmp/qmp-cb.sock,
  serial /tmp/vmserial-cb.log.
- No hardware crypto in -cpu pentium (no AES-NI/RDRAND; also no CMOV/SSE).
- Drivers (in /workspace/win95vm/cryptbrokenvm/): cb.py (HMP/QMP/keys), probe.py (Ctrl+L → URL →
  Enter, poll screendump ink; ink 47 = blank, 2316 = text only, 3580 = full Example Domain page),
  click.py, watch.py/slowwatch.py (OCR boot watcher), peek.py, disasm.py.

## CryptoAPI is broken in this guest (proof from the serial log)

    [win95crypt] CryptAcquireContextA(container=(null), provider=(null), type=1, flags=f0000040) failed err=2148073502; stripped err=2148073502; newkeyset err=2148073502; ok=0
    [win95crypt] CryptAcquireContextA(container=(null), provider=Intel Hardware Cryptographic Service Provider, type=22, flags=f0000040) failed err=2148073497; stripped err=2148073497; newkeyset err=2148073497; ok=0

(2148073502 = 0x8009001E NTE_PROV_DLL_NOT_FOUND; 2148073497 = 0x80090019.)
Same failure class as the user's ThinkPad (0x80090009 → stripped → 0x80090021 NTE_SYS_ERR);
here the provider DLL is gone entirely → NTE_PROV_DLL_NOT_FOUND.

## Round 1 — package DLL e9d01fc0… (RAND_add fallback) — FAIL

Launch: d:\go.bat → d:\ladybirb-win95-alpha\LADYBIRB.EXE about:blank 2> COM1.

Serial:

    RequestServer: OpenSSL RNG was not seeded by the OS; using a fixed fallback seed (RAND_status=0)

RAND_add(seed, 64, 64) left RAND_status() at 0. Ctrl+L → https://example.com → Enter: page stays
blank, tab title/address bar https://example.com/, status line 'Loading https://example.com/...'
for the whole 90 s probe (ink 47 throughout; screenshots cryptbroken-r1-*.png). Console (COM1) only:

    168.140 LADYBIRB(…): ResourceLoader: Failed load of: "https://example.com/", Error: Request finished with error: SSL handshake failed, Duration: 1389ms

## Round 2 — DLL 3dc1388f… (RAND_get0_primary + EVP_RAND_reseed) — FAIL, same symptom

Serial:

    [win95crypt] … (same 6 failures)
    RequestServer: OpenSSL RNG was not seeded by the OS; seeded it with a fixed fallback seed (RAND_status=0)

Still RAND_status=0; https://example.com → SSL handshake failed, Duration 1091ms; https://example.org
→ SSL handshake failed, Duration 1591ms; blank page / 'Loading …' (cryptbroken-r2-*.png).

### Why (OpenSSL 3.6.5, OPENSSL_RAND_SEED_OS, OPENSSL_NO_JITTER)

- With OPENSSL_RAND_SEED_OS (and no jitter seed source: configuration.h defines OPENSSL_NO_JITTER
  and OPENSSL_NO_FIPS_JITTER), the primary DRBG's seed source is SEED-SRC whose entropy comes from
  rand_win.c → CryptAcquireContextW(PROV_RSA_FULL) → CryptGenRandom. With RSABASE.DLL gone that
  returns 0 entropy.
- rand_new_drbg() (crypto/rand/rand_lib.c) instantiates the primary DRBG; it needs >= 32 bytes of
  entropy, gets none → instantiate fails → RAND_get0_primary() returns NULL.
- EVP_RAND_reseed() on an uninstantiated DRBG fails (ossl_prov_drbg_reseed_unlocked() returns 0
  with PROV_R_NOT_INSTANTIATED when state != READY; providers/implementations/rands/drbg.c).
  RAND_add() is only 'additional input' in an OPENSSL_RAND_SEED_OS build (rand_lib.c) and cannot
  seed an uninstantiated DRBG either.

## Round 3 — DLL e6951c64… (custom legacy RAND_METHOD via RAND_set_rand_method) — PASS

Build under test (main package):
- /workspace/dist/ladybirb-win95-alpha.zip sha256 2745958159ecc461f305911ab12fe59aba9603b510ee4996cfd9acaea65cfd5d
- LADYBIRB.DLL sha256 e6951c64a60072dc56da6b3df3dede77892675bd6b58f8c7fbb2d0648213d1f7 (114,846,222 B)
- LADYBIRB.EXE sha256 0e10af93e92f0d120ad39aa38c6a4de418dae47dbe73f12cb6ac8d445a4969d5
- Source: Services/RequestServer/main.cpp — deterministic xorshift64 RNG RAND_METHOD,
  status() returns 1; installed via RAND_set_rand_method() when RAND_status() == 0.

Launch (same guest, after reboot; rsabase.off still in place): d:\go.bat.

Serial (COM1), verbatim lines of interest (full copy: vmserial-cb-normal.log):

    [win95crypt] CryptAcquireContextA(container=(null), provider=(null), type=1, flags=f0000040) failed err=2148073502; stripped err=2148073502; newkeyset err=2148073502; ok=0
    [win95crypt] CryptAcquireContextA(container=(null), provider=Intel Hardware Cryptographic Service Provider, type=22, flags=f0000040) failed err=2148073497; stripped err=2148073497; newkeyset err=2148073497; ok=0
    53.186 LADYBIRB(…): RequestServer: OpenSSL RNG was not seeded by the OS; using a deterministic fallback RNG (RAND_status=1)

No 'SSL handshake failed', no 'Insufficient randomness', no ResourceLoader error lines afterwards.

### Timings (host wall-clock, after Enter; probe.py)

| load | first text (ink 2316) | full page (ink 3580) | screenshots |
|---|---:|---:|---|
| https://example.com (first load after start) | t+4.8 s | t+9.2 s | cryptbroken-r3-https-example-com-06s.png, cryptbroken-r3-https-example-com-10s.png |
| https://example.org | t+2.4 s (ink drops 3580→2316), page text | t+4.3 s | cryptbroken-r3-https-example-org-06s.png |

Rendered pages show 'Example Domain - Ladybirb' title, the address bar https://example.com/ resp.
https://example.org/, the Example Domain text, link boxes and French text (missing big h1 heading is
the known rendering quirk, same as baseline). The app stayed alive after both loads.

## Notes

- The /res/color-schemes/Default.ini missing floods in the serial log are the known flood from the
  about:settings regression; unrelated.
- See ICOUNT-win95.md for the -icount speed-emulation attempt.

