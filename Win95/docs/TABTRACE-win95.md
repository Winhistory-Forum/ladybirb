# TABTRACE-win95 — gdbstub call stack of the tab-close trap (2026-12-27)

**Result: the trap at `ak_trap` (0x151a31d0) is reached from `AK::Function<void()>::clear(false)`
while the `ViewImplementation::on_close` Function (offset 0x58 in `ViewImplementation`) is still
executing (`m_call_nesting_level == 1`). Call chain (top → bottom):**

```
ak_trap                                         0x151a31d0  (0f 0b = ud2)
  <- ak_verification_failed+0x9e               0x1002a34e  call 0x151a31d0
  <- AK::Function<void()>::clear(bool)+0x7c     0x127c62bc  (constprop.0) VERIFY fail, path taken because m_call_nesting_level != 0
  <- WebView::ViewImplementation::~ViewImplementation()+0xdfb   0x127d511b  -> clear(&view->on_close @ view+0x58)
  <- Ladybird::WebContentView::~WebContentView() [D0]+0x152    0x10013322  -> ViewImplementation::~ViewImplementation()
  <- Ladybird::BrowserWindow::close_tab(unsigned)+0x4a          0x1000b4aa  -> Ladybird::Tab::~Tab()
  <- AK::Function<void()>::CallableWrapper<BrowserWindow::initialize_tab(Tab&)::{lambda()#2}>::call()+0x34  0x1000b594 -> close_tab
  <- WebView::WebContentClient::did_close_browsing_context(u64)+0x7d   0x127e94fd  call *0x8(%edx)  (view->on_close())
  <- WebContentClientStub::handle(IPC::Message)+0x13cf          0x145583ef  -> did_close_browsing_context
  <- IPC::ConnectionBase::handle_messages()+0x1c1              0x100b93d1  call reg (stub)
  <- Core::deferred_invoke / EventReceiver::deferred_invoke    0x10084bbf / 0x10094044
  <- IPC::ConnectionBase::drain_messages_from_peer()+0x23f     0x100b9b3f
  <- CallableWrapper<Core::LocalSocket::setup_notifier()::{lambda()#1}>::call()+0x4f  0x146c5f8f
  <- Core::ThreadEventQueue::process()+0x28a                   0x1008ccca
  <- Core::EventLoopImplementationWindows::pump(...)+0x113b   0x10092afb
  <- Ladybird::Application::run()+0x182                       0x10003bc2
  <- ladybird_main_ui(Main::Arguments)+0x88                    0x100018e8
```

This is the **UI (browser) process main thread**. It is a frame-level confirmation of
`TABCRASH-win95.md` and of commit `e3e96bfc53` ("win95: don't destroy a tab from inside its own
on_close callback"): the tab is destroyed synchronously by `BrowserWindow::close_tab` while the
`on_close` `AK::Function` is on the stack, so `~ViewImplementation` tears down the very Function
that is being invoked.

## How it was traced

- Build under test: the shipped zip `/workspace/dist/ladybirb-win95-alpha.zip` (pre-fix, 14:57;
  LADYBIRB.DLL sha256 `1c109c52…`, ImageBase 0x10000000). Same layout as `/tmp/dllsym/LADYBIRB.DLL`
  (unstripped relink, sha256 `4793aad1…`): `.text` VMA/file bytes at 0x151a31d0 identical
  (`0f 0b 90 90 66 90 …` = `ak_trap`, verified in both files).
- VM: fresh `-snapshot` overlay of `/workspace/win95vm/win95net.qcow2` (no 444 MB copy needed),
  `-m 64 -cpu pentium -vga cirrus`, share = unzip of the zip (`D:\ladybirb-win95-alpha\…`),
  `-serial file:/tmp/vmserial-trace.log`, `-gdb tcp:127.0.0.1:12345`.
- GDB RSP client: `/workspace/win95vm/tabtrace/gdbtrace.py` (no gdb on host). It handshakes
  (`qSupported`, `QStartNoAckMode`, `?`), sets a software breakpoint `Z0,151a31d0,1`, sends `c`,
  and serves a control socket (`ct.py`) so registers/memory can be read while the vCPUs are stopped.
  QEMU answered `OK` to Z0; qSupported reply: `PacketSize=20020;qXfer:features:read+;vContSupported+;multiprocess+`.
- Boot/login (ScanDisk Fix It → Skip Undo, Enter Network Password → Enter, Set Windows Password → Esc),
  Start → Run → `d:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank`, wait for
  `about:blank - Ladybirb`, Ctrl+T (New Tab), Ctrl+W.
- **Stop #1 arrived within ~2 s of Ctrl+W.** There were no earlier hits: the breakpoint was armed before
  boot and nothing in boot / app start / Ctrl+T executed `ak_trap`.
- Stop packet: `T05thread:p01.01;`, EIP = 0x151a31d0 = `ak_trap`.

## Register state at the trap

```
eax=00000000 ecx=0073ba94 edx=00000048 ebx=15bee0c0 esp=0073bad4 ebp=00000000 esi=0073bae0 edi=00000000
eip=151a31d0 eflags=00000246 cs=0137 ss=013f ds=013f es=013f fs=1a9f gs=0000
```
(ebx=0x15bee0c0 is the VERIFY message string pushed for `ak_verification_failed`:
`"may_defer || !called_from_inside_function at …/AK/Function.h:282"`.)

## Stack frames (candidate return addresses, from `stop-1.txt`)

`esp+off` is relative to the stopped esp (0x0073bad4). `CALL?` = the bytes before the address
decode as a call (e8 rel32, ff 15, ff 50.., ff d0.., ff 90.., …) and the decoded target is the
nearest-symbol name of the callee. Full dump (0x4000 bytes scanned, 131 .text candidates, most of
them stale stack leftovers) in `/workspace/win95vm/tabtrace/stop-1.txt`.

| esp+off | return address | symbol | call site decodes to |
|---|---|---|---|
| +0x000 | 0x1002a34e | `ak_verification_failed+0x9e` | `call 0x151a31d0 (ak_trap)` |
| +0x020 | 0x127c62bc | `AK::Function<void ()>::clear(bool) [clone .constprop.0]+0x7c` | `call 0x1002a2b0 (ak_verification_failed)` |
| +0x02c | 0x127d511b | `WebView::ViewImplementation::~ViewImplementation()+0xdfb` | `call 0x127c6240 (AK::Function<void ()>::clear(bool) [clone .constprop.0])` |
| +0x060 | 0x10013322 | `Ladybird::WebContentView::~WebContentView()+0x152` (D0) | `call 0x127d4320 (WebView::ViewImplementation::~ViewImplementation())` |
| +0x070 | 0x1000b4aa | `Ladybird::BrowserWindow::close_tab(unsigned int)+0x4a` | `call 0x10010bc0 (Ladybird::Tab::~Tab())` |
| +0x088 | 0x127e2840 | non-virtual thunk to `WebContentClient::did_close_browsing_context(u64)` | (thunk pointer, not a frame) |
| +0x090 | 0x1000b594 | `AK::Function<void ()>::CallableWrapper<Ladybird::BrowserWindow::initialize_tab(Ladybird::Tab&)::{lambda()#2}>::call()+0x34` | `call 0x1000b460 (Ladybird::BrowserWindow::close_tab(unsigned int))` |
| +0x0a0 | 0x127e94fd | `WebView::WebContentClient::did_close_browsing_context(unsigned long long)+0x7d` | `call *0x8(%edx)` (virtual `on_close()`) |
| +0x0c8 | 0x145583ef | `WebContentClientStub::handle(AK::NonnullOwnPtr<IPC::Message>)+0x13cf` | `call 0x127e9480 (WebView::WebContentClient::did_close_browsing_context(u64))` |
| +0x3500 | 0x100b93d1 | `IPC::ConnectionBase::handle_messages()+0x1c1` | `call reg` (stub handle) |
| +0x3870 | 0x10084bbf | `Core::deferred_invoke(AK::Function<void ()>)+0xaf` | `call [reg+0x1c]` |
| +0x38b0 | 0x10094044 | `Core::EventReceiver::deferred_invoke(AK::Function<void ()>)+0x164` | `call 0x10084b10 (Core::deferred_invoke)` |
| +0x3918 | 0x100b9b3f | `IPC::ConnectionBase::drain_messages_from_peer()+0x23f` | `call 0x10093ee0 (Core::EventReceiver::deferred_invoke)` |
| +0x39bc | 0x146c5f8f | `AK::Function<void ()>::CallableWrapper<Core::LocalSocket::setup_notifier()::{lambda()#1}>::call()+0x4f` | `call reg` |
| +0x39e0 | 0x1008ccca | `Core::ThreadEventQueue::process()+0x28a` | `call 0x10093e90 (Core::EventReceiver::dispatch_event(Core::Event&))` |
| +0x3a24 | 0x10092afb | `Core::EventLoopImplementationWindows::pump(Core::EventLoopImplementation::PumpMode)+0x113b` | `call 0x1008ca40 (Core::ThreadEventQueue::process())` |
| +0x3e30 | 0x10003bc2 | `Ladybird::Application::run()+0x182` | `call 0x100846e0 (Core::EventLoop::pump(Core::EventLoop::WaitMode))` |
| +0x3ea8 | 0x100018e8 | `ladybird_main_ui(Main::Arguments)+0x88` | `call 0x10003a40 (Ladybird::Application::run())` |

(`esp+0x088` 0x127e2840 is the `this`-adjustor thunk of `WebContentClient::did_close_browsing_context`
that sits in the stub's dispatch table; not a return address.)

## Call-site verification (objdump of the unstripped DLL)

- `ak_verification_failed+0x9e` = 0x1002a34e is the instruction after `1002a349: call 151a31d0 <_ak_trap>`.
- `clear(bool) [clone .constprop.0]` at 0x127c6240:
  ```
  127c6242: 66 8b 41 0a   mov 0xa(%ecx),%ax   ; m_call_nesting_level
  127c6246: 66 85 c0      test %ax,%ax
  127c6249: 75 65         jne 127c62b0        ; taken: nesting != 0  -> VERIFY (constprop: may_defer == false)
  ...
  127c62b0: c7 04 24 c0 e0 be 15  movl $0x15bee0c0,(%esp)
  127c62b7: e8 f4 3f 86 fd         call 1002a2b0 <_ak_verification_failed>   ; returns to 0x127c62bc
  ```
  String at 0x15bee0c0: `may_defer || !called_from_inside_function at …/AK/Function.h:282`.
  (Other VERIFY messages in the clone: 0x15bee120 = `false at …/AK/Function.h:274`, 0x15bee15c = `wrapper at …/AK/Function.h:295` — not the one hit.)
- `ViewImplementation::~ViewImplementation()` (0x127d4320):
  ```
  127d5113: lea 0x58(%ebx),%ecx      ; this = ViewImplementation + 0x58
  127d5116: e8 25 11 ff ff  call 127c6240   ; clear(false) on the member at +0x58 -> returns to 0x127d511b
  ```
  Members are 0x1c bytes apart on i686; walking the destructor's clear() calls
  (0x11c = on_request_file `Function<void(ByteString const&, i32)>`, 0x100 = on_load_finish, 0xe4 = on_load_start,
  0xc8 = on_url_change, 0x90 = on_link_unhover, 0x74 = on_link_hover, **0x58 = on_close**, 0x3c = on_activate_tab,
  0x04 = on_ready_to_paint) matches `ViewImplementation.h:180-189` exactly: **+0x58 is `on_close`**.
- `Tab::~Tab` (0x10010bc0): `mov 0x4(%eax),%ecx; movl $0,0x4(%eax); … jmp 100131d0 <Ladybird::WebContentViewD0Ev>` —
  destroys `m_view` (OwnPtr) → WebContentView deleting dtor 0x100131d0 → at 0x1001331d `call 127d4320 <ViewImplementation::~ViewImplementation()>` (returns to 0x10013322).
- `BrowserWindow::close_tab` (0x1000b460): `mov 0x38(%ecx),%ecx; mov (%ecx,%esi,4),%edx; movl $0,(%ecx,%esi,4); mov %edx,%ecx; call 10010bc0 <Tab::~Tab>` → `operator delete` — this is the *old* `m_tabs.remove(index)`; the pre-fix code.
- `CallableWrapper<initialize_tab lambda()#2>::call` (0x1000b560): loop compares the captured `&tab` with `m_tabs[i]`, then `call 1000b460 <BrowserWindow::close_tab(unsigned)>` (returns to 0x1000b594).
- `WebContentClient::did_close_browsing_context` (0x127e9480): `lock incw 0x62(%eax)` (m_call_nesting_level++ of on_close, 0x58+0xa), `mov (%ecx),%edx; call *0x8(%edx)` (virtual `call()`), then `decw` afterwards — i.e. `if (view->on_close) view->on_close();` inlined.

## Memory evidence captured while stopped (`ct.py mem …`)

Saved stack words (stop-1-stack.bin):

- `esp+0x024 = 0x15bee0c0` — the VERIFY message argument pushed at 0x127c62b0. (In the clone, the `jne` jumps *before* `mov %ecx,%ebx`, so `ebx` still holds the caller's `ViewImplementation*`; it was saved by `push %ebx` at 0x127c6240.)
- `esp+0x028 = 0x007e7ff8` — saved ebx = **`ViewImplementation*`** (`this`), and `[0x7e7ff8] = 0x16224510` = `vtable for WebView::ViewImplementation + 0x8`.
- **`on_close` Function = 0x7e7ff8 + 0x58 = 0x007e8050**. Its bytes (`ct.py mem 0x7e8050 28`):
  ```
  0x7e8050: 08 00 00 00   m_size = 8 (captures: this + &tab)
  0x7e8054: 01 00 00 00   m_kind = 1 (Inline)
  0x7e8058: 00 00         m_deferred_clear = false
  0x7e805a: 01 00         m_call_nesting_level = 1   <-- the Function is currently executing
  0x7e805c: bc d1 75 15   m_storage[0] = vtable ptr 0x1575d1bc
  0x7e8060: a0 8b 7d 00   capture: this (BrowserWindow*) = 0x007d8ba0
  0x7e8064: dc ea 7a 00   capture: &tab (Ladybird::Tab*) = 0x007aeadc
  ```
  `0x1575d1bc` = `vtable for AK::Function<void ()>::CallableWrapper<Ladybird::BrowserWindow::initialize_tab(Ladybird::Tab&)::{lambda()#2}> + 0x8`.
- At `0x007aeadc` (the Tab, mid-destruction by `Tab::~Tab`): `[+0] = 0x007d8ba0` (m_window = the same BrowserWindow*) and `[+4] = 0x00000000`
  (m_view already nulled by the OwnPtr destructor at 0x10010be6 just before the tail call into `~WebContentView`).

So the failing `VERIFY(may_defer || !called_from_inside_function)` in `AK::Function::clear(false)`
(AK/Function.h:282) runs with `m_call_nesting_level == 1` on `ViewImplementation::on_close`, whose
lambda is `[this, &tab] { if (auto index = tab_index(tab); index.has_value()) close_tab(*index); }`
(UI/Win32/BrowserWindow.cpp:621). `close_tab` → `m_tabs.remove(index)` → `~Tab` → `~WebContentView` →
`~ViewImplementation` destroys `on_close` from inside its own `operator()` — exactly the commit
`e3e96bfc53` fix scenario (the fixed `close_tab` takes the tab out and clears it in `Core::deferred_invoke`).

## Notes / caveats

- Some DLL pages are not readable through QEMU's debug page-table walk at the stop (e.g. the page at
  0x151a3000 → "Cannot access memory", while 0x1002a340 / 0x127c6240 / stack are readable; Win95 maps
  file views lazily). Code bytes for those sites were verified against the unstripped DLL file at the
  same VMA (identical layout; `.text` VMA 0x10001000 ↔ file offset 0x600), and the live bytes at
  0x1002a340 match the file exactly.
- The VM was left stopped at the breakpoint (never resumed) and then quit via the monitor; no
  Win95 GPF dialog was raised in this run.

## Files (all in /workspace/win95vm/tabtrace/)

- `gdbtrace.py` — GDB-RSP client daemon (breakpoint, stop dump, symbolizer, control socket `/tmp/gdbtrace-ctl.sock`).
- `ct.py` — control client (`ct.py status|regs|bt|mem ADDR LEN|sym ADDR|c|si|interrupt|quit`).
- `tt.py` — HMP/QMP VM driver (screenshots in `shots/`).
- `syms.txt` — `nm -n -C /tmp/dllsym/LADYBIRB.DLL` (515,305 lines).
- `stop-1.txt` — full dump: registers + 131 candidate addresses with decoded call sites.
- `stop-1-stack.bin`, `stop-1-regs.json` — raw stack (0x4000 bytes from esp) and registers.
- `shots/` — boot, launch, Ctrl+T, Ctrl+W screenshots.

## Reproduce

```bash
cd /workspace/win95vm/tabtrace
qemu-system-i386 -m 64 -cpu pentium -vga cirrus \
  -drive file=/workspace/win95vm/win95net.qcow2,format=qcow2,if=ide,index=0,snapshot=on \
  -drive file=fat:rw:/workspace/win95vm/tabtrace/share,format=raw,if=ide,index=1 \
  -display none -monitor unix:/tmp/qm-trace.sock,server,nowait -qmp unix:/tmp/qmp-trace.sock,server,nowait \
  -serial file:/tmp/vmserial-trace.log -gdb tcp:127.0.0.1:12345 -netdev user,id=n0 -device ne2k_isa,netdev=n0 &
python3 gdbtrace.py --port 12345 &         # sets Z0 breakpoint at 0x151a31d0, continues
python3 tt.py shot boot1                     # drive: ScanDisk (Enter, 's'), login (Enter, Esc)
# Start->Run: tt.run_dialog(q, r'd:\ladybirb-win95-alpha\ladYBIRB.EXE about:blank')
# Ctrl+T then Ctrl+W via tt.qmp().chord(...) -> STOP #1 -> stop-1.txt
python3 ct.py mem 0x7e8050 28                # on_close: nesting level 1
```
