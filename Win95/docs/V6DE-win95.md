# IPv6 validation on Windows 95 — updated TCPIP6 package, `http://v6.de`

Status: 2026-12-27 19:50 UTC — **PASS** (agent `/root/v6decheck`)

VM: copy of `/workspace/win95vm/win95ipv6.qcow2` → `/workspace/win95vm/v6decheck/v6de.qcow2`
QEMU: `-m 64 -cpu pentium -vga cirrus … -netdev user,id=n0,ipv4=on,ipv6=on -device ne2k_isa,netdev=n0`
Build: `/workspace/dist/ladybirb-win95-alpha.zip` (sha256 `2745958159ecc461f305911ab12fe59aba9603b510ee4996cfd9acaea65cfd5d`)
Driver: **new** package `/workspace/port/ipv6/upload2/` (installed over the old 10:58 driver via `d:\v6new\tcpip6setup.exe /Q /R` → reboot)

## Result overview

| test | result |
|---|---|
| `TCPIP6SETUP.EXE` upgrade over old install | OK — `existing installation: version 1.0`, new files copied, `already bound TCPIP6\0000 (instance NetTrans\0002)`, `WinSock2 catalog: ws2ip6 entries already installed`, `install OK (errors=0)`; rebooted |
| `IP6.EXE` | PASS — Ethernet iface has `fec0::5054:ff:fe12:3456` + `fe80::5054:ff:fe12:3456`, loopback `::1` |
| `IP6.EXE -r` | PASS — `::/0 default via fe80::2 if 2 router stale pref 16 valid 1758s`, `fec0::/64 on-link if 2`, `fe80::/10 on-link` |
| `IP6.EXE -n` | PASS — `fe80::2 router stale link 52-56-00-00-00-02`, `::1 host permanent` |
| `IP6.EXE -s` | PASS — 1 RS sent, 1 RA received, 0 invalid, router lifetime 1800 s, flags 0x00, prefixes 1, autoconf 1, DAD duplicates 0 |
| `IP6.EXE -d` | PASS — RDNSS learned: `fec0::3` on if 2 (valid 1199957 s), 0 DNSSL |
| `PING6 -n 3 ::1` (loopback) | PASS — 3/3, 0% loss, 1 ms (`screenshots-win95/v6de-ping6-loopback.png`) |
| `PING6 -n 2 fec0::2` (slirp host alias) | PASS — 2/2, 1 ms |
| `PING6 -n 2 v6.de` | name resolved via ws2ip6ns → `2001:608:0:1007::34`; echo replies blocked by slirp (see below) |
| `PING6 -n 3 2001:608:0:1007::34` | echo blocked by slirp (`destination unreachable: port unreachable (status 11005)` from the target — see below); **not** a stack problem |
| Browser `http://v6.de/` | **PASS** — title at ~4 s, page painted at ~9 s, full incl. IPv6 iframe at ~12 s (`screenshots-win95/v6de-http-v6de-09s.png`, `…-60s.png`) |
| Browser `https://v6.de/` | **PASS** — loaded; page shows the SSL note variant, `screenshots-win95/v6de-https-v6de-100s.png` |
| Browser `http://[2001:608:0:1007::34]/` (literal) | **PASS** — `screenshots-win95/v6de-http-literal-25s.png` |
| Browser `http://example.com/` (IPv4 regression) | **PASS** — `screenshots-win95/v6de-http-example-v4-25s.png` |

## 1. Installer upgrade log (from `C:\WINDOWS\TCPIP6SETUP.LOG`)

```
=== TCPIP6SETUP 1.0 (2026-12-27) 2026-12-27 19:43:45 ===
mode: install /Q /R (D:\V6NEW\TCPIP6SETUP.EXE)
existing installation: version 1.0
file: copied D:\V6NEW\tcpip6.386 -> C:\WINDOWS\SYSTEM\TCPIP6.386 (157071 bytes)
file: copied D:\V6NEW\ws2ip6.dll -> C:\WINDOWS\SYSTEM\WS2IP6.DLL (53248 bytes)
file: copied D:\V6NEW\ws2ip6ns.dll -> C:\WINDOWS\SYSTEM\WS2IP6NS.DLL (50176 bytes)
file: copied D:\V6NEW\ip6.exe -> C:\WINDOWS\IP6.EXE (37376 bytes)
protocol node: reusing NetTrans\0002
enum node: reusing Enum\Network\TCPIP6\0000
  adapter Enum\Root\*PNP80D6\0000 ["NE2000 Compatible"] Driver=Net\0000: already bound TCPIP6\0000 (instance NetTrans\0002)
adapters found: 1; bindings added: 0
WinSock2 catalog: ws2ip6 entries already installed
install OK (errors=0)
=== TCPIP6SETUP exit OK ===
calling ExitWindowsEx(EWX_REBOOT) ...
```

The VM has only one adapter (NE2000), which the old installer had already bound, so the upgrade only replaced
files. On a machine with several adapters (the ThinkPad: Dial-Up + PCMCIA Ethernet) the new installer splits the old
single shared instance per adapter (see `upload2/DEPLOY.md` §per-adapter instances / §upgrade).

## 2. What the guest stack shows after the update (serial log `screenshots-win95/v6de-diag2-serial.log`)

```
=== IP6 ADDRS ===
TCPIP6.386 v1.0 - IPv6 addresses (2 interfaces, 8 entries)
Interface 2 (Ethernet 52-54-00-12-34-56):
  fec0::5054:ff:fe12:3456   site-local unicast  preferred  autoconfigured  valid 86358s  pref 14358s
  fe80::5054:ff:fe12:3456   link-local unicast  preferred  valid infinite  pref infinite
Interface 1 (loopback):
  ::1                       interface-local unicast  preferred  valid infinite  pref infinite

=== IP6 ROUTES ===
Routing table (5 entries):
  fec0::5054:ff:fe12:3456/128  via ::1             if 2  host     permanent  pref 0   valid infinite
  fec0::/64                    on-link             if 2             pref 1   valid 86358s
  ::/0                         default via fe80::2 if 2  router   stale      pref 16  valid 1758s
  fe80::/10                    on-link             if 2             pref 1   valid infinite
  fe80::5054:ff:fe12:3456/128  via ::1             if 2  host     permanent  pref 0   valid infinite

=== IP6 NEIGH ===
Neighbours (2):
  if 2   fe80::2      router  stale       link 52-56-00-00-00-02
  if 1   ::1          host    permanent

=== IP6 STATS ===
  router solicitations sent: 1   router advertisements received: 1   invalid: 0
  last RA: 43 s ago   router lifetime 1800 s   flags 0x00 (M=0 O=0)   prefixes 1
  autoconf attempts: 1   DAD duplicates: 0

=== IP6 DNS ===
  DNS servers (1):  fec0::3   if 2   scope 0   valid 1199957s
  DNS search suffixes (0)
```

So with QEMU slirp: default router is `fe80::2` (slirp), prefix `fec0::/64` from the RA, RDNSS server `fec0::3` (slirp's DNS).

## 3. ping6 and the slirp ICMPv6 caveat

`PING6 -n 2 v6.de` resolved the name (ws2ip6ns → DNS AAAA → `2001:608:0:1007::34`) but got:

```
PING v6.de (2001:608:0:1007::34): 56 data bytes
From 2001:608:0:1007::34 icmp_seq=1: destination unreachable: port unreachable (status 11005)
```

This is QEMU slirp, not the MSR stack: modern libslirp's `icmp6_input` handles external echo requests by opening an
ICMPv6 socket on the host, and when that fails (this sandbox has no ICMPv6 socket permission:
`socket(AF_INET6, SOCK_DGRAM, 58)` → EACCES, `/proc/sys/net/ipv4/ping_group_range` = `1 0`) it falls back to a UDP
"echo service" packet to port 7; the target answers *port unreachable*. TCP is unaffected — the browser loaded
`http://v6.de` and `https://v6.de` over the same IPv6 address. Do not use `PING6 <global>` as a health check under slirp;
use `IP6.EXE -r` (default route present) and the browser.

## 4. Browser tests

Started with `d:\ladybirb-win95-alpha\LADYBIRB.EXE about:blank 2> COM1` (resources from the package's
`share\Lagom`), then Ctrl+L + URL + Enter. No new lines in the serial log during the loads (release build,
no RequestServer tracing) and no error dialogs.

**http://v6.de/** (9.6 s after Enter: page painted; 12.6 s: IPv6-only iframe loaded):

- title: `Gert Döring - Greenie.net - Ladybirb`
- page: `IPv4/IPv6 test page` — *you are using IPv6 and your address is: 2001:3ac0:c200:e:5a50:ed62:5622:a8ff*,
  *The server address you have reached is: 2001:608:0:1007::34*
- iframe from IPv4-only server: `213.239.140.174`; iframe from IPv6-only server: the v6 address above
  (that is the host's global IPv6; slirp NATs the guest's `fec0::…` to the host address)
- `https://v6.de/` also loads (page shows the SSL variant note; this VM's CryptoAPI RNG worked — serial log: `[win95crypt] CryptAcquireContextA(...) ... ok=1`, no deterministic-fallback line)
- `http://[2001:608:0:1007::34]/` literal also loads
- `http://example.com/` still loads (IPv4)

Screenshots: `/workspace/port/screenshots-win95/v6de-http-v6de-04s-title.png` (title, not painted yet),
`v6de-http-v6de-09s.png` (page painted), `v6de-http-v6de-60s.png` (full), `v6de-https-v6de-100s.png`,
`v6de-http-literal-25s.png`, `v6de-http-example-v4-25s.png`; serial: `v6de-diag2-serial.log`.
Raw driver dir: `/workspace/win95vm/v6decheck/` (share, shots, `vmserial-v6-full.log`).

## 5. Diagnosis of the user's "IPv6 connect doesn't work"

With the **new** driver the VM reaches the IPv6 internet (`http://v6.de` over a real global IPv6 address) — the
stack, ws2ip6, ws2ip6ns, the libcurl IPv6 build and the Ladybirb socket/select shim are all fine.

The old driver's installer created a single shared `TCPIP6\0000` instance, and Win95 attaches a protocol instance to
only one adapter (first in discovery order). `upload2/DEPLOY.md` records exactly this field report: on a PCMCIA combo
card machine it bound only the Dial-Up adapter → no IPv6 on the Ethernet card. That matches the ThinkPad.
The new installer is per-adapter and splits the old shared instance on upgrade.

What to do on the ThinkPad: run `TCPIP6SETUP.EXE` from the new package (or just double-click; it reboots), then
- `C:\WINDOWS\IP6.EXE` → expect a `fec0::…` (site-local) and `fe80::…` address **on the Ethernet interface**
  (if only the loopback shows up, the adapter is not bound);
- `C:\WINDOWS\IP6.EXE -r` → expect `::/0 default via fe80::… router …` (if missing, no RA/default route);
- `C:\WINDOWS\IP6.EXE -d` → RDNSS servers learned from the RA;
- then browse `http://v6.de`.

If `IP6.EXE` shows no Ethernet addresses after the new install, Control Panel → Network → TCP/IP (and MSR IPv6
Protocol) binding for the Ethernet adapter needs to be checked (the installer log `C:\WINDOWS\TCPIP6SETUP.LOG`
names every adapter and what it bound).
