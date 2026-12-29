# Ladybird-on-Win95 state — 2026-12-27 (alpha build 2)

Branch `win95-port` in /workspace/src/ladybird-prerust, head `40887a217e`
(`win95: log pthread_create failure details in Thread::start`; before it `d8912ef412`
`win95: find share/Lagom next to the exe; warn when the resource root is missing`).

## Build
- i586/no-CMOV: `-march=pentium -mno-mmx -mno-sse -mno-sse2`, deps rebuilt (ICU, OpenSSL,
  FFmpeg...) with 0 CMOV, GCC runtime rebuilt from GCC 16.2 with `--with-arch=pentium`
  (`/workspace/port/nocmov/lib`, linked first in both relink scripts). Verified with
  QEMU `-cpu pentium`.
- Multicall exe (one `Ladybird.exe` = UI + WebContent + RequestServer + ImageDecoder +
  WebWorker via `--win95-role=<name>`): 114,843,662 B, sha256
  `6f0a938b5b6d16cb483d54d3748b6409a0781e7d72cabb22981f729282f9129b`
  `/workspace/win95vm/bin-multicall/Ladybird.exe` = `/workspace/win95vm/share/Ladybird.exe`
  = `/workspace/dist/ladybird-win95-alpha/LADYBIRD.EXE`.
  Link: `python3 /workspace/port/win95crt/build-multicall-win95.py` (6 s).
- PE import check CLEAN (9 Win95 DLLs only); 17/15 cmov/xmm objdump hits are .gcc_except_table
  data inside .text (same as the audited nocmov exe).

## Package (alpha build 2)
`/workspace/dist/ladybird-win95-alpha/` -> `/workspace/dist/ladybird-win95-alpha.zip`
(42,646,763 B, sha256 `9d5c7b774366a3e5a0675dff0f3b54bd633bb97a78546e2bb16b50b43e29cfa4`).
Layout (flat, resource lookup supports it since d8912ef412):

    ladybird-win95-alpha/
      LADYBIRD.EXE   RUN.BAT   README.TXT   LICENSE   THIRD-PARTY.TXT
      DEMO.HTML   worker-test.html   worker-test.js
      share/Lagom/{fonts,icons,ladybird,themes}   (62 files, 2.3 MB)

Resource root resolution (Libraries/LibWebView/Utilities.cpp, platform_init):
1. `$XDG_CONFIG_HOME|$HOME/.lagom` if that dir exists
2. `<exe dir>/share/Lagom` (flat layout — NEW)
3. `find_prefix(<exe dir>)/share/Lagom` (classic bin/ + share/ layout; also what
   D:\Ladybird.exe -> D:\share\Lagom did in the VM)
4. otherwise logs `Resource root '...' does not exist; ...` and continues (page shows
   unstyled / missing about: pages).

Build 1 (the zip the user tried) was flat without share/Lagom -> resource root
`C:\WINDOWS\DESKTOP\share\Lagom` missing.

## Verified on VM (Win95 OSR2 4.00.1111, QEMU, -cpu pentium -m 64)
UI (tabs/address bar/menus), CSS/layout, text (FreeType/HarfBuzz/Skia), images, Canvas2D, SVG,
JS, WebWorker, HTTP+HTTPS (CA bundle embedded), about:settings/about:processes, IPv6 (NT IPv6
port installed in win95ipv6.qcow2). RAM probe: 8 MB works (slow), 16 MB usable, 32 MB
comfortable (ramtest/RESULTS.md).

## User crash (photo) = missing resource root; build 2 fixes it
- port/REPRO-FLAT-win95.md: build-1 exe in a flat folder without share/Lagom in the VM
  -> content filter open fails -> UI `UNEXPECTED ERROR: stat ... UI/Win32/WebContentView.cpp:62`
  (MUST on `resource://themes/Default.ini`) -> UD2 0f 0b at 0137:055a3040 (same dialog as the
  user's photo). The user's log has `VERIFICATION FAILED: rc == 0` Thread.cpp:115 instead
  (WebContent's Renderer thread pthread_create failed first) - same missing-resource startup
  path; not reproduced in VM at 64/32 MB (pthread_create always succeeded there).
- Build 2 (d8912ef412) finds `share/Lagom` next to the exe and logs a clear warning when the
  root is missing; 40887a217e adds Thread::start diagnostics (rc, GetLastError, memory load).
- port/PKGTEST-win95.md: fresh unzip of the final zip in the VM -> PASS: no resource errors,
  about:settings renders, https://example.com loads (embedded CA), RUN.BAT from the Run
  dialog works. Caveat: `ninja Utilities.cpp.obj` alone is NOT enough for a relink - also
  `ninja lib/liblagom-webview.a` (the archive is what the multicall link uses).

## Memory (64 MB machines)
- port/MEMPROBE-win95.md: on the 64 MB VM the desktop uses 17 MB; Ladybird adds ~274 MB of
  commit for about:blank (4 processes), 286 MB after about:settings, 292 MB after https, +
  64 MB for another tab. After about:blank only 2.3 MB physical is free; after about:settings
  avail phys = 0 K - the same state as the user's `memory load=100% avail=0MB`, but the VM
  survives it because its dynamic swap file is 1.55 GB.
- port/BSSPROBE-win95.md: Win95 does NOT commit untouched .bss (16 MB test array: 0 commit,
  ~0 RAM; only dwMemoryLoad rises). So the 17.5 MB FFmpeg `ff_tx_tab_*` bss costs nothing.
  `dwMemoryLoad` is inflated by .bss; available phys/pagefile is the real signal.
- 5d9d06ce73: Thread::start on Windows sleeps 100 ms, trims the working set and retries
  pthread_create up to 30 times before giving up; the failure line now prints page-file
  and virtual availability too.

## Where the memory goes (build 4: 220 MB commit at about:blank)
- port/MEMPROF-win95.md: per-process commit: Browser 59.3, RequestServer 50.3, ImageDecoder
  50.1, WebContent 60.3 MB; heap walks only 15.6 MB total. ~50 MB per process is charged by the
  Win95 loader at CreateProcess (CREATE_SUSPENDED probe: +50 MB before any code of the child
  runs); NOT .bss (BSSPROBE: 0), not stacks, not plain section size (synthetic 32 MB sections 0).
- port/VMAP-win95.md: 220 MB = shared exe image counted once (~142 MB) + per-process COW of
  writable image data (4 x 13.5 MB) + heaps/stacks (22.8 MB) + desktop (3.2 MB).
  Win95 reports every committed region as MEM_PRIVATE (no MEM_IMAGE).
- Levers: shrink the image (ICU data 31.6 MB of .rodata, .text 85 MB incl. ANGLE 13 MB, Skia 19
  MB, FFmpeg ~8 MB, eh_frame 8.9 MB, .reloc 2.5 MB) and the per-process COW.
- 5ecd3e8ca8 disabled the spare WebContent process on Win95: 5 -> 4 processes, 274 -> 220 MB.
- 5d9d06ce73: pthread_create retry with working-set trim (+ page-file diagnostics).

## ICU data trim (build 5 candidate, icutrim agent)
- port/ICUTRIM-win95.md: icudt78l.dat 33.1 MB -> 3.9 MB (817 items), libsicudt.a 33.1 -> 3.9 MB
  (now in /workspace/deps-i686/lib), Ladybird.exe 144.0 -> 114.8 MB (6f0a938b...), SizeOfImage
  162.4 -> 133.2 MB. Validated in VM: about:blank, about:settings, https, Intl JS tests pass.
- Pre-existing crash (not the trim): Intl.DateTimeFormat / Date.toLocaleString /
  Intl.RelativeTimeFormat -> VERIFICATION FAILED m_ref_count AK/RefCounted.h:48.
- Trim list: port/icu/make_trimlist.py (mode C), originals backed up in port/icu/.

## DLL split (in progress, dllsplit agent)
- DLLPROBE-win95.md: Win95 charges DLL image pages once system-wide (64 MB-.text DLL: 6.5 MB once,
  +0.85 MB per extra process) vs exe image per process (~50 MB each). Splitting multicall
  LADYBIRD.EXE into small launcher + shared LADYBIRD.DLL -> expected 220 MB -> ~70-90 MB commit.
- LOWMEM-win95.md: no rc=11 reproduction possible in the VM even at 0 KB phys free with the
  user's 380 MB page file -> the user's failure is a razor-thin threshold; shrink the charge.

## DLL split (build 6 beta) — done, memory halved, crash persists
- commit ac9dbec5bf: small LADYBIRD.EXE launcher (UI/Win32/Win95Loader.c, 16,398 B) +
  shared LADYBIRD.DLL (export win95_ladybird_main from Win95Multicall.cpp).
  Build: `python3 /workspace/port/win95crt/build-dll-win95.py --out DIR`.
- User test on the 64 MB ThinkPad: works up to the same point; `page file free=275MB/380MB`
  (commit used ~105 MB, was ~216 MB) -> DLL charge is shared as measured (DLLPROBE-win95.md).
  Same `pthread_create('Renderer') rc=11 GetLastError=0 ... avail phys=0MB ... avail virtual=1888MB`
  failure -> memory is NOT the trigger.
- winpthreads instrumented (nocmov lib rebuilt): prints which of pop_pthread_mem(calloc) /
  CreateEvent / _beginthreadex failed (+GetLastError). Diagnostic build /workspace/win95vm/dlldiag
  -> /workspace/dist/ladybird-win95-alpha-dll.zip (42,655,515 B, sha
  99e2af1bdd915bd0844e27ac2460f7fad618b44537fad2ff8107310afc7e307b; exe e2914fb3..., DLL dd2fb764...).
- LOWMEM-win95.md: no repro in VM at 0K phys / 380 MB pagefile.

## Rename: Ladybirb (commit 3dad7a149e)
- User-visible strings renamed: window caption "<title> - Ladybirb", message box titles, About
  menu/text, settings page heading; launcher loads LADYBIRB.DLL; package ships LADYBIRB.EXE +
  LADYBIRB.DLL; RUN.BAT runs ladybirb.exe.
- Current package: /workspace/dist/ladybirb-win95-alpha.zip 42,654,819 B, sha256
  14ff865bb99a72ffceb52a85cac2ef1d3b38249c9bc3dcb822e246d8f8a640b3 (LADYBIRB.EXE
  a47183652f30d63587eaab57c748a867bbde658df1953e627f32f3ffbe985e25, LADYBIRB.DLL
  e96f95ec7a31ef38d6d5a029f99aec4b19aef992c4313323cf942e06bb7e61d8).

## FIX: the rc=11 pthread_create failure (Win95 lpThreadId)
- winpthreads diagnostic line on the user's machine: `[winpthreads] pthread_create:
  _beginthreadex failed GetLastError=87` -> ERROR_INVALID_PARAMETER.
- Windows 95/98 CreateThread REQUIRES non-NULL lpThreadId (MS docs: may not be NULL);
  winpthreads passed NULL -> CreateThread returns 87 -> pthread_create EAGAIN -> VERIFY.
  (The VM's later kernel32 tolerates NULL -> never reproduced there.)
- Fix in /workspace/port/nocmov/.../winpthreads/src/thread.c: pass &thread_id to
  _beginthreadex; rebuilt libwinpthread.a in nocmov/lib.
- CURRENT package: dist/ladybirb-win95-alpha.zip 42,656,422 B, sha256
  422168b8a6d42dccde91e5b3cb0a73a4442f5a1162b8b724a5125dd3b2372e24; LADYBIRB.EXE
  a645e5ccbf231889d694aa2b456b1bd7aa39eb7cd9e00a94b178dcaa0197a574, LADYBIRB.DLL
  1c109c525f2dd177f15f03b0789fcefc0432a40e2e2e3f80209271a5a3cef1b1.

## FINALCHECK (build 7, lpThreadId fix) — VM PASS
- port/FINALCHECK-win95.md: fresh unzip of dist/ladybirb-win95-alpha.zip in 64 MB -cpu pentium
  VM: caption `about:blank - Ladybirb`, `Ladybirb Settings`, https://example.com renders,
  About dialog says "Ladybirb for Windows 95", console clean (no [winpthreads] lines), second
  browser instance also runs.
- Wait for user confirmation on the 64 MB ThinkPad.

## Tab-close crash fixed (e3e96bfc53)
- port/TABCRASH-win95.md: Ctrl+W -> WebContent destroy_top_level_traversable -> did_close_browsing_context ->
  ViewImplementation::on_close -> BrowserWindow::close_tab -> m_tabs.remove destroys Tab + WebContentView
  -> the on_close AK::Function currently being called is destroyed -> VERIFY may_defer ||
  !called_from_inside_function (AK/Function.h:282) -> ak_trap UD2 (module LADYBIRB.DLL 0137:151a31d0).
- Fix: close_tab takes the tab with m_tabs.take(index) and destroys it via Core::deferred_invoke.
- CURRENT package: dist/ladybirb-win95-alpha.zip 42,658,188 B sha256
  a88b1b6acc45c0b3d0a38a9d8a02aafffd817d5ee165e270eaeb08672ce074a9; LADYBIRB.EXE 486db7d4...,
  LADYBIRB.DLL 83d696d1... (after the lpThreadId fix 422168b8 was confirmed working on the ThinkPad).
- tabtrace agent: gdbstub backtrace attempt (pending, may be obsolete).

## Exit-path crash attempt (981d202254)
- After e3e96bfc53 the tab closes, but the exiting WebContent helper still popped the exit crash:
  invalid page fault at 0000:004029fb (first launcher-main instruction after the
  win95_ladybird_main call returns). Same fault on last-tab close / File->Exit.
- 981d202254: win95_ladybird_main after windows_shutdown() calls
  TerminateProcess(GetCurrentProcess(), exit_code) instead of returning.
- Package: dist/ladybirb-win95-alpha.zip 42,655,657 B sha256
  18fb45c15639b4b321a64a61623f8c02d337870fd8726c6caa452892234e32c7; LADYBIRB.EXE a676b770...,
  LADYBIRB.DLL 937f1609... - exitfixcheck agent validating in VM.

## EXITFIXCHECK (build 9) — VM PASS
- port/EXITFIXCHECK-win95.md: with 981d202254 (TerminateProcess after windows_shutdown):
  Ctrl+T -> Ctrl+W closes the tab with NO dialog; repeat OK; Ctrl+W on last tab -> clean exit
  (no dialog); File -> Exit clean; https still loads; no VERIFICATION FAILED / winpthreads lines.
- CURRENT package: dist/ladybirb-win95-alpha.zip 42,655,657 B sha256
  18fb45c15639b4b321a64a61623f8c02d337870fd8726c6caa452892234e32c7; LADYBIRB.EXE
  a676b770a8ef41a266cba8f2964ecfc1c43bd694e4e9b45e19bca600b68d8f6b, LADYBIRB.DLL
  937f1609771328ea0305d721f972deff614625e83e47732bcdd134ee1f6b9dff.
- Commits since build 6: e3e96bfc53 (defer closing Tab destruction), 981d202254 (TerminateProcess).

## HTTPS slowness (in progress)
- User: http://example.com loads on the ThinkPad, https://example.com hangs on "loading", no console output;
  CPU Pentium 133, clock correct.
- port/HTTPSDEBUGVM-win95.md (64 MB -cpu pentium VM): https example.com = 5.9 s (all in Fetch state:
  connect 0.15 s, TLS handshake 0.5 s, ECDSA cert-chain verify ~1.3 s, HTTP/2 0.6 s); http = 0.75 s;
  TLS group = X25519MLKEM768 (OpenSSL 3.6 PQ hybrid default).
- Diagnostic DLL (RequestServer transitions + curl verbose) -> dist/ladybirb-httpsdebug2.zip (dc20b90e…).
  NOTE: the first httpsdebug zip (607bbf19) was a no-op because librequestserverservice.a was stale -
  always ninja the archive after rebuilding objects.
- Fast-TLS experiment: CURLOPT_SSL_EC_CURVES "X25519:P-256:P-384" (drop ML-KEM) -> dist/ladybirb-fasttls.zip
  (41186e59…, DLL 88b27bd7…). User testing.

## HTTPS slowness / failure (continued)
- When the user tried the ML-KEM-free build (ladybirb-fasttls.zip): after 9.6 s the page shows
  "SSL handshake failed" (CURLE_SSL_CONNECT_ERROR) instead of hanging.
- FASTTLSCHECK-win95.md: in the 64 MB VM the fast-TLS build works: https example.com text 5.7 s,
  full 10.1 s (baseline 6 / 12 s); example.org 2.4/4.7 s; www.example.com 2.5/5.6 s; redirect OK.
- 31ecc899c7: CURLOPT_SSL_EC_CURVES "X25519:P-256:P-384" on Win95 (drops X25519MLKEM768).
- Combined debug build (EC curves + RequestServer transitions + curl verbose):
  dist/ladybirb-httpsdebug3.zip sha256 33d534c0... (DLL 5f5bf066...). User to send C:\LBDEBUG.LOG.

## "Insufficient randomness" -> fixed seed fallback (c519266bff)
- User's httpsdebug3 photo: curl `* Insufficient randomness` -> RAND_status() false -> SSL handshake failed.
  OpenSSL seeds only via CryptoAPI on Windows; the CryptAcquireContextW shim retries fail on the
  ThinkPad (works in VM).
- c519266bff: Services/RequestServer/main.cpp — if RAND_status()==0 at startup, RAND_add a fixed
  64-byte seed (all 0x04) + dbgln.  Also (implicitly) the EC-curves change 31ecc899c7 is in.
- CURRENT package: dist/ladybirb-win95-alpha.zip 42,655,656 B sha256
  1a8dbbf9f1805625d27f0e1a6d54654befd2ef626ca3f713600d41b01609c737 (LADYBIRB.EXE 40951a4a…,
  LADYBIRB.DLL e9d01fc0…).  Also win95extra.o prints [win95crypt] CryptAcquireContextA … on failure.
- randfixcheck agent validating in VM.

## RAND fallback v2: EVP_RAND_reseed (build 11)
- cryptbrokenvm test (guest rsabase.dll renamed -> CryptoAPI NTE_PROVIDER_DLL_FAIL): RAND_add() fallback
  did NOT work: printed RAND_status=0 (OpenSSL 3 with OPENSSL_RAND_SEED_OS treats RAND_add as
  additional input only; RAND_status() == primary DRBG state READY).
- Fix: RAND_get0_primary(nullptr) + EVP_RAND_reseed(drbg, 0, seed, 64, nullptr, 0).
- CURRENT package: dist/ladybirb-win95-alpha.zip 42,655,540 B sha256
  6f78f9a64986ae11d0893c580e4d9c6a0d8c9349dc8efad4db8b0ce85d13d9f1 (LADYBIRB.DLL 3dc1388f...).
- cryptbrokenvm re-testing.

## RAND fallback v3: deterministic RAND_METHOD (build 12) — validated in the CryptoAPI-broken VM
- cryptbrokenvm (guest rsabase.dll renamed): RAND_add attempt -> RAND_status=0; EVP_RAND_reseed ->
  RAND_status=0 (DRBG never instantiated, PROV_R_NOT_INSTANTIATED).
- Final: custom legacy RAND_METHOD (xorshift, status()->1) via RAND_set_rand_method when
  RAND_status()==0 at RequestServer start (Services/RequestServer/main.cpp).
  VM (CryptoAPI broken): `deterministic fallback RNG (RAND_status=1)` then https example.com
  text 4.8 s, full 9.2 s; example.org OK.
- CURRENT package: dist/ladybirb-win95-alpha.zip 42,657,827 B sha256
  2745958159ecc461f305911ab12fe59aba9603b510ee4996cfd9acaea65cfd5d (LADYBIRB.DLL e6951c64...).
- Next: -icount shift=3 (Pentium-133 speed) emulation test.

## IPv6 v6.de validation with the new TCPIP6 driver (upload2)
- User sent updated NT IPv6 driver package -> port/ipv6/upload2/ (per-adapter TCPIP6 instances,
  ip6.exe, RDNSS, new TCPIP6SETUP).
- port/V6DE-win95.md: in the VM (win95ipv6 image + new driver) http://v6.de loads over IPv6
  ("you are using IPv6 ... 2001:3ac0:c200:e:5a50:ed62:5622:a8ff", server 2001:608:0:1007::34),
  https://v6.de and http://[2001:608:0:1007::34]/ too. IP6.EXE shows fec0::... addresses,
  ::/0 default via fe80::2, RDNSS fec0::3. NOTE: ping6 to global addresses gives bogus
  "port unreachable" under slirp - don't use as health check.
- User: ping6 google.com works on the ThinkPad, Ladybird still has IPv6 issues -> asked for details
  (error text / literal URL / console).

## Open
- about:settings JS widgets regression (zoom dropdown/logo) — pre-existing since ~04:00-10:18.
- Exit crash: Alt+F4 or File->Exit after the window closes gives a KERNEL32 invalid-page-fault
  dialog (pre-existing; README warns about it).
- Console noise: `/res/color-schemes/Default.ini` failed lines flood the console (LibGfx
  SystemTheme fallback) - harmless.
- Known limits: no audio; <video> crash; JXL/TIFF/ICO/anim GIF hang; no CJK fonts;
  WebGL absent.

## Docs
MULTICALL-win95.md, RENDER-FEATURES-win95.md, SOURCE-FIXES-i686.md, NOCMOV-FINAL-REPORT.md,
NOCMOV-DEPS-REPORT.md, FONTS-i686.md, skia-i686.md, RUNTIME-LINK-i686.md,
WIN95-LINK-ALL-REPORT.md, SSE-APP-REPORT.md, ipv6/IPV6-WIN95-PLAN.md,
win95vm/README.md (QEMU rig), win95vm/ramtest/RESULTS.md, REPRO-FLAT-win95.md, PKGTEST-win95.md.

## IPv6 ThinkPad diagnosis — V6CONN.LOG + WS2V6TEST -self (2026-12-27 20:40 UTC)
- User ran dist/v6diag/V6CONN.EXE on the ThinkPad (log saved: .langdock/attachments/fcf0ac67-.../V6CONN.LOG):
  WSAStartup rc=0 ver=0202 "WinSock 2.0"; v6.de:80 connect rc=-1 err=10065 (WSAEHOSTUNREACH, proto=TCP and proto=0);
  [v6only] setsockopt(IPV6_V6ONLY=0) rc=-1 err=10022 (unsupported, harmless - curl ignores it), connect err=10065;
  2606:4700:4700::1111:80 err=10065; ::1:80 err=10061 (ECONNREFUSED = normal, nothing listening); done.
- WS2V6TEST.EXE -self on the ThinkPad: self=1 udp=0 tcp=0 nb=0 event=0 overlapped=0 addrs=1.
- => NOT a curl/Ladybird bug: plain WinSock2 connect() fails before any browser code (no curl patch needed).
  The stack/provider on the ThinkPad is unhealthy (loopback self-tests fail too; VM same package = all 1s).
- ThinkPad: ping6 google.com works, global 2a01:5a8:747:821a:210:a4ff:fee2:c161, ULA fde6:bf4:41bb:1::...,
  RDNSS learned on if 3 and if 4 (2 live interfaces?). VM: single NE2000 + fec0::/64, everything passes.
- Asked the user for IP6.EXE, IP6.EXE -r, -n, -s, -d output (redirect to files / photo) + TCPIP6SETUP.LOG adapter lines.
- Running subagents: v6conn2 (V6CONN2.EXE: address-list, bind-to-source, UDP, loopback tests; dist/v6diag2.zip),
  v6selfvm (VM reference run of -self/IP6 + ULA-prefix ipv6-prefix=fd12:3456:789a:: experiment -> port/V6SELF-VM-win95.md),
  v6bin (ws2ip6.dll 10065 path, -self test flow -> port/V6-BIN-NOTES.md),
  v6srcresearch (MSR IPv6 source-address selection -> port/V6-STACK-RESEARCH.md).
- Driver source is NOT in this sandbox: it lives in the shared thread "NT IPv6 Win95 port" (01a2b35a-4849-707f-960a-e90d9cdcc139);
  send_message_to_thread from here is refused ("not a worker of this thread") -> driver changes must be relayed there by the user.
