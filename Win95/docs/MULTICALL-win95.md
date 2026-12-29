# One multicall Ladybird.exe for Windows 95

**Question:** *can we compile everything into one multicall .exe? Would that make things smaller?*

**Answer: yes.** The five Win95 executables used to be five independent static links of the same
engine: `Ladybird.exe` (136 MB), `WebContent.exe` (135 MB), `RequestServer.exe` (50 MB),
`ImageDecoder.exe` (50 MB), `WebWorker.exe` (133 MB) = **504 MB**, which does not fit on the
516 MB vvfat share (and is why `WebWorker.exe` could not be deployed).

The same code linked as one **multicall** executable is **137.4 MiB (144,045,582 bytes, stripped)**
including the 167 KB CA bundle. That is 3.5x smaller than the five exes, leaves the share at
~150 MB, and gives us WebWorker for free.

| | before | after |
|---|---:|---:|
| executables in `D:\` | 5 (`Ladybird`, `WebContent`, `RequestServer`, `ImageDecoder`, `WebWorker`) | 1 (`Ladybird.exe`) |
| total size (stripped) | 503,953,990 B (480.6 MiB) | 144,045,582 B (137.4 MiB) |
| `D:` share total | 513 MB (cap 516 MB, WebWorker did not fit) | 153 MB (incl. test tools) |

## How it works

On Windows 95 only, the browser starts helpers by **re-executing its own executable** with a leading
`--win95-role=<name>` argument instead of looking for a `WebContent.exe` / `RequestServer.exe` / ...
next to itself:

* `Libraries/LibWebView/HelperProcess.cpp` (`launch_server_process`): on `AK_OS_WIN95` the candidate
  path is `Core::System::current_executable_path()` and `--win95-role=<server_name>` is prepended to
  the helper's arguments. `SOCKET_TAKEOVER`, the inherited socket handle hand-off, `--wait-for-debugger`
  and everything else is unchanged.
* `UI/Win32/Win95Multicall.cpp` is the multicall `ladybird_main`: it consumes the `--win95-role=`
  argument (anywhere in argv), rebuilds `Main::Arguments` without it, and calls the matching role's
  entry point. Without the role argument it runs the browser UI.
  Roles: `Ladybird` (UI), `WebContent`, `RequestServer`, `ImageDecoder`, `WebWorker`.
* The role entry points are the ordinary `ladybird_main()` functions of `UI/Win32/main.cpp` and
  `Services/{WebContent,RequestServer,ImageDecoder,WebWorker}/main.cpp`. The normal targets are
  unchanged (they still build their own exe). When the multicall is linked, the `ladybird_main`
  symbol of each of the five objects is renamed with `objcopy --redefine-sym` to
  `ladybird_main_ui` / `ladybird_main_webcontent` / `ladybird_main_requestserver` /
  `ladybird_main_imagedecoder` / `ladybird_main_webworker`, and the dispatcher defines the one
  remaining `ladybird_main` that LibMain's `main()` calls.
* No launcher stubs are needed: the browser already knows its own path.

Commit: `191389f198` *win95: single multicall executable for the browser and all helper processes*
(branch `win95-port`, `UI/Win32/Win95Multicall.cpp` + `Libraries/LibWebView/HelperProcess.cpp`).

## Building it

```sh
# 1. rebuild whatever libraries changed (ninja targets, as usual)
ninja -C /workspace/build-win95 lib/liblagom-webview.a     # after the HelperProcess.cpp change

# 2. link the multicall exe (also strips it and checks the Win95 imports)
python3 /workspace/port/win95crt/build-multicall-win95.py
#   -> /workspace/win95vm/bin-multicall/Ladybird.exe
```

The script reads the link inputs (objects + LINK_LIBRARIES) of `Ladybird.exe` and the four service
exes straight from `/workspace/build-win95/build.ninja`, renames the five `ladybird_main` symbols
with `objcopy`, compiles `UI/Win32/Win95Multicall.cpp` with the exact flags of `UI/Win32/main.cpp`
(from `compile_commands.json`), and links everything with the same Win95 runtime link line as
`relink-win95.py` (`--start-group` over the union of the five link lines, MSVCRT40 import library,
Win95 shims, static libgcc/libstdc++). Run it after `ninja` has rebuilt any library it depends on —
it links the current `.a` files from the build tree.

Deploy:

```sh
cp /workspace/win95vm/bin-multicall/Ladybird.exe /workspace/win95vm/share/Ladybird.exe
rm -f /workspace/win95vm/share/{WebContent,RequestServer,ImageDecoder,WebWorker}.exe
# restart QEMU (the vvfat share is snapshotted at QEMU start)
```

`relink-win95.py` still relinks the single-role exes if ever needed (e.g. for the pre-Win95 flow);
they are simply not deployed any more.

## What WebWorker needed beyond the multicall

Making the worker run in the multicall exposed three Windows-specific bugs in the IPC layer
(fixed in separate commits on win95-port):

* ada95c4f8c - TransportSocketWindows::clone_for_transfer(): a duplicated socket handle on Windows is
  the same socket. WebContentClient::request_worker_agent() clones the worker connection for
  WebContent and then drops its own WebWorkerClient; PosixSocketHelper::close() calls
  shutdown(SD_BOTH), which killed the socket for the WebContent clone too (the worker got
  WSAESHUTDOWN on its first read). On Win95 the clone now detaches the original handle and closes it
  without shutdown().
* 7bcbdbc633 - the WebWorker connection was the only one that never ran the Windows InitTransport
  peer-pid handshake, so duplicate_handles() could not duplicate the MessagePort socket carried by
  start_worker (m_peer_pid == -1, error ignored by the async proxy). Added init_transport to
  WebWorkerServer.ipc and call it from WorkerAgentParent on Windows.
* 845a7f00b2 - IPC::decode<IPC::File> on Windows read the handle from the inline blob of a
  TransferDataEncoder (which still holds the sender's handle value) instead of the duplicated handles
  that travel in the separate file list. It now prefers the decoder's file queue (like POSIX does),
  which TransferDataDecoder fills from the duplicated list.

## Verified on the Windows 95 OSR2 VM

* One Ladybird.exe in D: (144,045,582 bytes, stripped); share 153,311,939 B total (incl. test tools), no helper exes.
* Browser launches: 6 LADYBIRD processes = browser + RequestServer + ImageDecoder + WebContent
  (page + spare) + WebWorker ("Unable to set console mode" once per process on COM1).
* d:\run2.bat -> about:blank; Ctrl+L -> d:\worker-test.html:
  page loaded; creating Worker / Worker constructed / from worker: {"stage":1,"result":"fib(20)=6765"} /
  main -> worker: square 9 / from worker: {"stage":2,"result":"9 * 9 = 81"} / round trip done;
  window title "Worker OK: 9 * 9 = 81 - Ladybird". Screenshot: screenshots-win95/worker-test-ok.png.
* about:processes (Task Manager) lists Browser, RequestServer, ImageDecoder, WebContent x2, WebWorker.
* Ctrl+L -> https://example.com (no --certificate; CA bundle compiled into RequestServer) renders
  the Example Domain page. Screenshot: screenshots-win95/https-example-com-multicall.png.
* Ctrl+T -> d:\jstest.html renders and runs its script (JS tick ..., image via ImageDecoder).
* Serial log on COM1: no IPC errors after the fixes above.

Note: %* is not expanded by Windows 95 COMMAND.COM, so "d:\run2.bat d:\worker-test.html" passes a
literal %* (ignored) - the worker test page is opened through Ctrl+L instead. d:\runw.bat has the
worker-test.html path hard-coded (and no --certificate any more, the CA bundle is built in).
