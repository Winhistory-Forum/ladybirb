# Windows 95 source-level fixes (audio, COM, IPC socket passing) — report

Owner: `/root/win95_source_fixes`. Branch `win95-port` in `/workspace/src/ladybird-prerust`.

These are the source-level blockers that are outside the link/CRT shim layer (`/workspace/port/win95crt`,
own by `/root/win95_link_all`). The new compile-time switch is `AK_OS_WIN95`, defined in
`AK/Platform.h` when `AK_OS_WINDOWS && _WIN32_WINNT < 0x0500` (the Win95 toolchain passes
`-D_WIN32_WINNT=0x0400 -DWINVER=0x0400`).

## 1. Audio: no WASAPI / avrt on Win95  → null PlaybackStream

- `Meta/CMake/audio.cmake`: the WIN32 `WASAPI` backend is only selected when
  `CMAKE_SYSTEM_VERSION >= 6.0` (Vista+; WASAPI needs `avrt.dll` + MMDevice API). The Win95 toolchain
  sets `CMAKE_SYSTEM_VERSION 4.0`, so `LADYBIRD_AUDIO_BACKEND` stays unset and `LibMedia` falls back to
  `Audio/PlaybackStream.cpp` (weak null backend on Unix, plain null backend on Windows), whose
  `PlaybackStream::create()` returns an error that `AudioMixingSink::create_playback_stream()`
  tolerates (`Failed to create playback stream: ...`).
- Result: the GUI exes no longer import `avrt.dll` (2 imports gone), no `CoInitializeEx` from
  PlaybackStreamWasapi.cpp, `LibMedia` no longer links `avrt`.
- A native `waveOut` backend (`winmm` is on Win95) would be the follow-up if audio is wanted:
  implement `PlaybackStream` over `waveOutOpen/waveOutWrite` in `Libraries/LibMedia/Audio/` and
  select it in `audio.cmake` for `AK_OS_WIN95` targets (the interface is ~150 lines; see
  `PlaybackStreamPulseAudio.cpp` for the shape).

## 2. ole32: `CoInitializeEx` is not exported by Windows 95 ole32

- `Services/WebContent/main.cpp`: under `AK_OS_WIN95`, call `CoInitialize(nullptr)` instead of
  `CoInitializeEx(0, COINIT_MULTITHREADED)` (CoInitializeEx arrived with DCOM95; Win95 ole32 only has
  single-threaded apartments). SDL3 is already patched to `CoInitialize` for the same reason.
- After this, no exe imports `CoInitializeEx` (the only remaining user is `PlaybackStreamWasapi.cpp`,
  which is no longer compiled on Win95).

## 3. IPC socket passing without `WSADuplicateSocketW` (Winsock 1.1)

### Facts (Win95 OSR2, wsock32 = Winsock 1.1, no ws2_32)

- `wsock32.dll` has no `WSADuplicateSocket`, no `WSASocket`, no `WSARecv/WSASend`, no `WSAEventSelect`.
- Win95 socket handles are kernel handles: **KB Q150523** (`Socket Inheritance in Windows 95 and
  NT 3.51`) documents that (a) sockets are *not* inheritable when created, and (b) the way to pass one
  to a child is `DuplicateHandle(GetCurrentProcess(), sock, GetCurrentProcess(), &dup, 0, TRUE,
  DUPLICATE_SAME_ACCESS)` and pass `dup`'s value on the child's command line; a child can use that
  number directly as a SOCKET. (c) On Win95 the parent must keep the duplicate open while the child
  uses it.
- Cross-process `DuplicateHandle` (OpenProcess(PROCESS_DUP_HANDLE, pid) + DuplicateHandle into the
  peer process) is what Ladybird's Windows IPC already uses for every non-socket handle
  (`TransportSocketWindows::duplicate_handles`, Generic branch) — the whole IPC protocol on Windows is
  "DuplicateHandle into the peer, send the handle value".

### Source changes

(live document; authoritative list is the commit on `win95-port`)

### Probe results (Win95 OSR2 4.00.1111 VM, real wsock32; /workspace/port/win95-sockprobe/sockprobe.exe)

`SOCKT.EXE` was run in the win95net VM (TCP/IP installed). Output:

| Test | Result |
|---|---|
| `GetProcAddress(wsock32, "WSADuplicateSocketW" / "WSARecv" / "WSASend" / "WSAEventSelect" / "WSAIoctl")` | all NULL |
| `GetFileType((HANDLE)socket)` | `FILE_TYPE_UNKNOWN` (0) — GetFileType cannot identify sockets on Win95 |
| `GetHandleInformation`, `SetHandleInformation` (socket and pipe) | FALSE, error 120 (ERROR_CALL_NOT_IMPLEMENTED) — both are fail-stubs |
| `DuplicateHandle(self, socket, self, &dup, 0, FALSE, DUPLICATE_SAME_ACCESS)` | works; `send`/`recv` on the duplicate work |
| `DuplicateHandle(self, socket, self, &dup, 0, TRUE, ...)`; child via `CreateProcess(bInheritHandles=TRUE)` gets `dup` value on cmdline and uses it as SOCKET | works (child recv/send/select on it, exit 0) |
| same, but parent closes `dup` right after `CreateProcess` | child still works on OSR2 → no need to keep the parent's copy open |
| `SetHandleInformation(socket, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT)` + CreateProcess | child cannot use the value (makes no sense; call fails) |
| `OpenProcess(PROCESS_DUP_HANDLE, FALSE, child_pid)` + `DuplicateHandle(self, socket, child_process, &h, 0, FALSE, DUPLICATE_SAME_ACCESS)` | works; child receives `h` (new value) and uses it as a SOCKET (recv/send/select all work) |
| child → parent injection (`OpenProcess(parent_pid)` + `DuplicateHandle(self, socket, parent_process, ...)`) | `send` works on the injected handle; `select()`/`recvfrom()` on it **fails** in the parent (see T6 diagnostics below) |

**Consequences accounted for in the source:**
- `is_socket()` cannot use `GetFileType()` on Win95 → LibCore keeps a process-local handle set
  (`register_socket`/`unregister_socket`, `SystemWindows.cpp`), filled at `socket()`, `accept()`,
  `socketpair()`, `dup()`, `duplicate_handle_for_child()`, `LocalSocket/TCPSocket::adopt_fd()`, and
  `IPC::File` socket decode; `PosixSocketHelper::close()` and `System::close()` remove entries.
- `set_close_on_exec()` is a no-op on Win95 (SetHandleInformation is a fail-stub; handles are
  non-inheritable when created anyway). Child hand-off uses `duplicate_handle_for_child()`.
- All `SetHandleInformation(..., HANDLE_FLAG_INHERIT, 0)` calls in LibCore servers / LibWebView were
  replaced with `Core::System::set_close_on_exec(...)` (which is the no-op on Win95).
- `IPC::File` socket transfer: Win95 encodes sockets as `HandleType::Socket` + the WSAPROTOCOL_INFO-sized
  blob with the handle int in it (as before), but at send time `TransportSocketWindows::duplicate_handles()`
  does `DuplicateHandle(self, socket, peer_process, ...)` and stores the peer's handle value, and the
  receiver decodes the int directly (no `WSASocket`/WSAPROTOCOL_INFO on Win95), registering it as a socket.
- `IPC::File::clear_close_on_exec()` makes an inheritable duplicate for the child (the File marks it
  `m_keep_open` so its destructor does not close it — on RTM Win95 the parent may need to hold it;
  OSR2 does not).
- `LibWebView/Process.cpp` puts the inheritable duplicate's value into `SOCKET_TAKEOVER`; the child
  registers it in `LocalSocket::adopt_fd`.
- `SystemServerTakeover` skips the `is_socket()` sanity check on Win95 (the handle is not yet registered).

### T6 follow-up: cross-process injected handles ARE usable (select/recv included)

The first T6 run showed `recv` returning 0/`select` not signalling in the parent for a handle injected
by a child. The follow-up run (child sleeps 4 s after replying, so it does not exit first) shows all of
them work while the owning process is alive:

```
T6 handle injected into parent=12
T6 parent send on injected handle=4 err=0
T6 parent ioctlsocket(FIONREAD) on injected handle: rc=0 avail=4 wsaerr=0
T6 parent wsock32 select() on injected handle: rc=1 wsaerr=0
T6 parent recvfrom on injected handle: got=4 err=0 (YES!)
T6 child_exit=0
```

The earlier failure was a teardown race: when the child exited (closing its socket), Win95's socket
went away for the injected copy too. This is normal for the IPC design (a process only sends a socket
handle to a peer that will use it while the sender lives, and dies / EOF only happens on real teardown).

## Files changed (commit 38f6924cbb on win95-port)

| File | Change |
|---|---|
| `AK/Platform.h` | `AK_OS_WIN95` = `AK_OS_WINDOWS && _WIN32_WINNT < 0x0500` |
| `Meta/CMake/audio.cmake` | WASAPI only when `CMAKE_SYSTEM_VERSION >= 6.0`; Win95 → null PlaybackStream |
| `Services/WebContent/main.cpp` | `CoInitialize(nullptr)` on Win95 |
| `Libraries/LibCore/System.h` / `SystemWindows.cpp` | Win95: `dup()` via DuplicateHandle; `set_close_on_exec()` no-op; `duplicate_handle_for_child()`; socket-handle registry for `is_socket()` (`register_socket`/`unregister_socket`), filled in `socket()`, `accept()`, `socketpair()`, `dup()`, `duplicate_handle_for_child()`, and removed in `close()` |
| `Libraries/LibCore/SocketWindows.cpp` | Win95: `recv`/`send` instead of `WSARecv`/`WSASend`; register adopted sockets; unregister in `PosixSocketHelper::close()` |
| `Libraries/LibCore/SocketpairWindows.cpp` | Win95: `socket()` instead of `WSASocketW` |
| `Libraries/LibCore/SystemServerTakeover.cpp` | skip `is_socket()` sanity check on Win95 |
| `Libraries/LibCore/TCPServerWindows.cpp`, `UDPServerWindows.cpp`, `LocalServerWindows.cpp` | replace `SetHandleInformation(..., INHERIT, 0)` (fail-stub on Win95) with `Core::System::set_close_on_exec(..., true)` |
| `Libraries/LibCore/EventLoopImplementationWindows.cpp` | wake socketpair made non-blocking (blocking `recv` drain hung) |
| `Libraries/LibIPC/File.h`, `FileWindows.cpp` | `m_keep_open`; Win95 `clear_close_on_exec()` → inheritable DuplicateHandle; decode `HandleType::Socket` reads the DuplicateHandle'd handle value and registers it |
| `Libraries/LibIPC/TransportSocketWindows.cpp` | Win95 `HandleType::Socket` send → `DuplicateHandle(socket → peer process)`, handle value in the blob |
| `Libraries/LibWebView/Process.cpp` | Win95 `SOCKET_TAKEOVER` uses `duplicate_handle_for_child()`; `create_ipc_socket` uses `set_close_on_exec()` |

Also a CMake cache change in `/workspace/build-win95` (not a source file):
`CMAKE_EXE_LINKER_FLAGS='-Wl,--start-group'` and `-Wl,--end-group` appended to
`CMAKE_CXX_STANDARD_LIBRARIES`/`CMAKE_C_STANDARD_LIBRARIES`.
Reason: the new `libskia.a` is built with `skia_use_freetype=true`; for `Ladybird.exe` CMake deduplicated
HarfBuzz's `libfreetype.a` to a position *before* Skia, so Skia's `FT_*` references were unresolved.
The link group rescans the archives. `port/win95crt/relink-win95.py` needs `-Wl,--start-group` and
`-Wl,--end-group` filtered out of `edge['libs']` (they are the only bare `-Wl,--*` tokens).
Alternative: reconfigure with the default link flags and add a trailing FreeType after Skia in CMake.

## Verification

- `/workspace/build-win95`: `ninja` is clean, all 11 exes link (incl. `Ladybird.exe`).
- Import audit on the new exes: no `avrt.dll`, no `CoInitializeEx`;
  `WSADuplicateSocketW`, `WSARecv`, `WSASend`, `WSASocketW/A` are gone from every exe's ws2_32 imports
  (remaining: Winsock 1.1 + getaddrinfo/freeaddrinfo/getnameinfo, plus libcurl's
  WSAEvent*/WSAIoctl/WSASocketA in RequestServer).
- Relinked Win95 PEs (via `relink-win95.py` with the -Wl filter): Ladybird, WebContent, RequestServer,
  ImageDecoder, WebWorker are all `CLEAN` against the Win95 export tables.
- Win95 OSR2 VM: running the relinked browser to be reported separately (see below).
- Wine 10 "experimental wow64" is not usable for these PEs: every relinked exe (even js.exe that runs
  fine on Win95) dies with a GPF inside Wine's own ntdll.so; not a port bug.

## Remaining actionables for other owners

- link layer (`/workspace/port/win95crt`): `relink-win95.py`: filter the two `-Wl,--…-group` tokens
  (above). Your current shims covered the remaining imports (all exes CLEAN).
- deps still importing Win7+ APIs (your `win95sync.c` shims cover them now; for reference):
  `libdav1d` (SRW locks, `SleepConditionVariableSRW`, `InitOnce*`, `GetThreadGroupAffinity`),
  `libcrypto` (SRW locks, `CreateFiberEx` etc. from OpenSSL async), `libxml2`
  (`RegisterWaitForSingleObject` via `USE_WAIT_DTOR` in static builds), `libskia` (`GetNativeSystemInfo`).
- `libcurl` (RequestServer) uses Winsock 2 event APIs (`WSAEventSelect`, `WSAWaitForMultipleEvents`,
  `WSAEnumNetworkEvents`, `WSAIoctl`, `WSASocketA`); the wsock32 shim now emulates them — needs a real
  HTTP fetch test on Win95 to see if curl's multi_wait path behaves.
- `LIBCORE` select() fd_set is `FD_SETSIZE == 64` in Winsock; the Win95 event loop puts every notifier
  into an `fd_set`. If a session ever has >64 notifiers this will overflow. Not hit in smoke tests.
- The parent still leaks the inheritable duplicate handles for spawned children (leak comment in
  `LibWebView/Process.cpp`); OSR2 probe shows closing right after `CreateProcess` works, so this can be
  turned into a close when the child is created (would also stop later children inheriting old copies).

## Follow-up (same day): getting the Win95 browser past startup on the VM

Running the relinked browser in the win95net VM (after `947b3f9149`) got further each time:

1. `Core::Directory::create()` failed with `open: Permission denied` → fixed in source (`947b3f9149`):
   Win95 `_open()` cannot open a directory → Directory is path-only there. (Settings/Database/cache
   directories now create.)
2. SQLite 3.55 could not open a database: `sqlite3_open` → SQLITE_NOMEM "out of memory".
   Reproduced with a standalone probe (`/workspace/port/win95-sockprobe/sqtest.c`).
   Cause: sqlite's Win32 layer is Unicode-only:
   - `winUtf8ToUnicode()` uses `MultiByteToWideChar(CP_UTF8, ...)`; Win95 has no CP_UTF8 → returns 0 →
     `winConvertFromUtf8Filename()` returns 0 → `winOpen()` returns SQLITE_IOERR_NOMEM → `sqlite3_open`
     maps it to SQLITE_NOMEM.
   - after that, sqlite's os_win.c calls `CreateFileW`, `DeleteFileW`, `GetFileAttributesW`,
     `GetTempPathW`, `GetDriveTypeW`, `FormatMessageW`, `LoadLibraryW` (exported by Win95 kernel32 as
     fail-stubs returning ERROR_CALL_NOT_IMPLEMENTED).
   Fix (link layer): new `/workspace/port/win95crt/win95wide.c` with a UTF-8 ⇄ UTF-16 converter for
   `MultiByteToWideChar`/`WideCharToMultiByte` (CP_UTF8 only; other code pages forwarded to real
   kernel32) and W→A shims for all of the above plus `CreateDirectoryW`/`RemoveDirectoryW`/
   `CopyFileW`/`MoveFileExW`/`LoadLibraryExW`/`GetModuleHandleW`/`GetCurrentDirectoryW`/
   `GetEnvironmentVariableW`/`OutputDebugStringW`/`CreateEventW`/`CreateSemaphoreW`/`FindFirstFileW`.
   `win95direct.c` got the plain (non-`__imp__`) decorated aliases that sqlite's syscall table
   references; `build.sh` + `relink-win95.py` (`SHIM_OBJS`) include `win95wide.o`.
3. After the wide shims: `sqlite3_open` → SQLITE_IOERR "disk I/O error" on OSR2. Still being pinned down
   (candidate Win95 quirks: synchronous ReadFile at EOF, LockFileEx being a stub) — see sqtest probes.
4. After the wide shims, sqlite still failed: `sqlite3_open` → SQLITE_IOERR (ext 266 = IOERR_READ,
   then ext 1546 = IOERR_TRUNCATE). Probes on OSR2 (`sqtest.exe`):
   - `ReadFile(h, buf, n, &got, &overlapped)` on a handle NOT opened with FILE_FLAG_OVERLAPPED
     → FALSE, error 87. NT allows that combination (positions using OVERLAPPED.Offset); SQLite's
     win32 VFS always passes an OVERLAPPED for positional I/O. → `win95wide.c` now shims
     `ReadFile`/`WriteFile`: if `lpOverlapped` is non-NULL, `SetFilePointerEx(ov->Offset)` + plain
     ReadFile/WriteFile (NT semantics).
   - `LockFileEx` → FALSE, error 120 (ERROR_CALL_NOT_IMPLEMENTED) — Win95 exports it as a stub.
     Forwarding to LockFile() made `SetEndOfFile()` fail with ERROR_LOCK_VIOLATION (33)
     (SQLITE_IOERR_TRUNCATE) in SQLite. → `LockFileEx`/`UnlockFileEx` are now always-successful
     no-ops (Win95 is single-user; SQLite tracks its own lock state).
   - With that, `sqlite3_open` + `PRAGMA journal_mode=WAL` + CREATE TABLE work on OSR2; the browser
     gets past database creation.  Next wall is being chased (spawning RequestServer etc.).

## 5. WebContent Renderer thread deadlock: Win95 TryEnterCriticalSection

Symptom: the browser window opened and about:blank finished loading, then the WebContent main thread
hung forever in BackingStoreManager::update_backing_stores -> RenderingThread::enqueue_command ->
Threading::MutexLocker (the Renderer thread never released m_mutex). The Renderer thread was in
pthread_cond_wait() (winpthreads, from Threading::ConditionVariable::wait()).

Root cause: winpthreads 13 (MinGW-w64 libwinpthread.a) cond.c calls TryEnterCriticalSection()
on its internal CRITICAL_SECTION waiters_count_lock_ in a retry loop; when it returns FALSE it does
do_sema_b_release(); sched_yield(); goto tryagain;. **Windows 95 does not export
TryEnterCriticalSection**, and the link-layer shim (win95crt/win95compat.c) implemented it using
the *NT* RTL_CRITICAL_SECTION layout (LockCount at +4 == -1 when free, OwningThread at +0x0c).
That layout does not exist on Windows 95: disassembling KERNEL32.DLL 4.00.950 shows

    EnterCriticalSection(cs):  if (*(DWORD*)cs != 4) RaiseException(ACCESS_VIOLATION); call Enter(cs+0x0c)
    LeaveCriticalSection(cs):  if (*(DWORD*)cs == 4) Leave(cs+0x0c)
    InitializeCriticalSection(cs): cs+0x0c = 32-byte heap object; later *(DWORD*)cs = 4;
        object: +0 type(4), +4 recursion, +8 owner token, +0x10 lock count (1 = free), +0x1c back-pointer to cs
    Enter(object): decl +0x10; if result==0 -> +8 = owner token, +4 = 1; if +8 == owner -> +4++; else VWIN32 wait trap
    Leave(object): --+4; if 0 -> +8 = 0, ++at +0x10, if >0 return, else VWIN32 wake trap

(owner token is an opaque per-thread handle from *(DWORD*)[0xbffbc278]; GetCurrentThreadId()
returns [0xbffbc184] ^ token, so they are not equal.)

So the old shim's cmpxchg(&cs->LockCount, 0, -1) never saw -1, returned FALSE forever, and
pthread_cond_wait() spun in its retry loop *without ever unlocking the caller's mutex*. That is
why a second condition variable bridged through a plain mutex around the recursive Threading::Mutex
also hung (in signal()).

Fix (win95crt/win95compat.c, l95_TryEnterCriticalSection): use the real Win95 layout and
emulate Enter's uncontended fast path: lock cmpxchg lock count 1->0, set owner token + recursion 1;
if already owned by the current thread, decrement lock count + bump recursion (same bookkeeping as
Enter's recursive path). The current owner token is obtained portably by entering a scratch
CRITICAL_SECTION and reading its object's +8 field.

Probe (/workspace/port/win95-sockprobe/crtest.c + crtest.exe, output captured from COM1 on the
OSR2 VM):
    [init] cs raw: 00000004 aaaaaaaa aaaaaaaa 8170ad6c ...   [init] obj: 4 0 0 0 1 ... 0079fda4
    [enter1] obj: 4 1 81708adc 0 0 ...        (recursion=1, owner token=0x81708adc, lock count=0)
    [leave2] obj: 4 0 0 0 1 ...                (free)
    TryEnter free -> 1, TryEnter same thread -> 1 (recursion 2, lock -1), other thread while held -> 0, free -> 1
    === condvar recursive === ... main locked ... thread woke ... test done
    === condvar normal ===    ... main locked ... thread woke ... test done
    ALL DONE

After this the Renderer thread wakes (RT post-wait) and the full event loop runs. The temporary
ConditionVariable.h bridge was reverted; plain pthread_cond_wait works.

## 6. JS "Call stack size limit exceeded" on Win95: TEB StackLimit is dynamic

After the renderer unblocked, the first "update the rendering" task called
Document::update_layout() -> Window::scroll_by(0, 0) -> WebIDL::create_resolved_promise() ->
new_promise_capability() -> NativeFunction::call -> VM::push_execution_context(..., check) ->
did_reach_stack_space_limit() was true -> InternalError -> MUST() trap at WebIDL/Promise.cpp:46.

Diagnostic print inside the failure path showed:
    stack_info base=0x079ec000 top=0x079f0000 size=16384 size_free=11964
    fs4=0x079f0000 fs8=0x079e9000 esp=0x079eedd4 frame=0x079eeebc
i.e. the 2 MiB stack (PE SizeOfStackReserve = 0x200000) read as 16 KiB with 12 KiB "free".
Windows 95's TEB StackLimit (FS:[0x08]) is the *current* growth boundary and moves down as the
stack commits pages (0x079ec000 at VM creation -> 0x079e9000 later), so a StackInfo snapshot taken
in the VM constructor goes stale and size_free() shrinks to nothing.

Fix (AK/StackInfo.cpp, AK_OS_WIN95 branch): take the stack top from FS:[0x04], and get the whole
stack allocation with VirtualQuery(&stack_probe, ...); the usable bottom is
AllocationBase + 19 * 4096 (Win95/98 reserve a 16-page floor plus the 3-page NT-style guard; same
formula as OpenWatcom __init_stack_limits in stklmwnt.c). m_size = stack_top - m_base.
(Fallback to FS:[4]/FS:[8] if VirtualQuery fails.)


## 7. JS "Unexpected token Invalid" in long inline script text: Utf16StringData tail padding

After the stack-limit fix the settings/about pages loaded but every script failed to parse with
"SyntaxError: Unexpected token Invalid. Expected statement or declaration (line: 579, column: 1)"
(the inline script of about:settings) and "(in promise) ... (line: 1, column: 1)" for module scripts.

Diagnostics showed the text in the DOM already had a NUL as its first code unit: the HTMLParser
character-insertion StringBuilder view starts with 0x0a (newline) but
StringBuilder::to_utf16_string() -> Utf16StringData::from_string_builder returned a string starting
with 0x00 (length unchanged, only the first code unit). Small text nodes were fine; only long
(> ~800 char) strings were affected.

Cause: Utf16StringData has a trailing zero-length array and (on i386) OFFSETOF(=18) < SIZEOF(=20):
two bytes of tail padding. StringBuilder reserves only offsetof(Utf16StringData, m_ascii_data) as
its "prefix", and Utf16StringData::from_string_builder does a placement new of the whole object over
that prefix and keeps the buffer's data in place. In the UTF-16 storage path the compiler merges the
zero-initialization of the trailing bool members into a 4-byte store at offset 16 (covering bytes
16..19), which zeroes the first code unit at offset 18. StringData already solved this with
"alignas(SubstringData) u8 m_bytes_or_substring_data[0]"; Utf16StringData lacked the alignment.

Fix (AK/Utf16StringData.h): "alignas(size_t) char16_t m_utf16_data[0]" -> i386 sizeof == offsetof
== 20 (x86-64 32 == 32).

Verified on the OSR2 VM after the fix: about:settings scripts parse (inline 866-char script and the
1120-char module script dump start with 0x0a), no SyntaxError, and jstest.html (DOM mutation,
setInterval, click handler) and about:processes work.


## 8. WebContent exit crash after site-isolation process swap → disable site isolation on Win95

With everything else working, navigating from file:// to http:// triggered the cross-site process swap
(WebContentClient::did_request_new_process_for_navigation → ViewImplementation::
create_new_process_for_cross_site_navigation): the browser spawned a new WebContent and sent
CloseServer to the old one. The old WebContent then crashed with a Windows 95 "This program has
performed an illegal operation" dialog ("invalid page fault in module KERNEL32.DLL at 0137:bff9a5d0",
inside Win95's exception dispatcher; the faulting push happened right after
ConnectionFromClient::die() -> EventLoopPlugin::quit() returned; the new WebContent worked fine).

Temporary W95SHUT dbgln breadcrumbs showed the old process printed "quit() returned" (end of die())
and never reached the end of ConnectionBase::handle_messages() or EventLoop::exec() again.
The exact Win95 exit-path fault was not pinned further.

Workaround (Libraries/LibWebView/Application.cpp): disable site isolation by default on AK_OS_WIN95
(the same switch as --disable-site-isolation). Win95 has no job objects/sandboxing and little RAM;
all navigations now stay in one WebContent process, so no process swap (and no CloseServer) happens
during ordinary browsing.


## 9. HTTPS: OpenSSL "Insufficient randomness" -> CryptoAPI CryptAcquireContextW shim

HTTPS requests failed with CURLE_SSL_CONNECT_ERROR (35) "SSL connect error". A curl debug callback
(CURLOPT_DEBUGFUNCTION -> dbgln) showed the real message:

    TLS connect error / W95CURL: Insufficient randomness

curl's OpenSSL backend calls ossl_seed() -> RAND_status(); OpenSSL's rand_win.c only seeds from
CryptAcquireContextW(&prov, NULL, NULL, PROV_RSA_FULL, CRYPT_VERIFYCONTEXT | CRYPT_SILENT) +
CryptGenRandom. Windows 95's CryptoAPI 1.0 (advapi32) rejects CRYPT_VERIFYCONTEXT (and
CRYPT_SILENT) as unknown flags, so the acquire failed and no entropy was seeded (no RDTSC seeding
is compiled in: OPENSSL_RAND_SEED_OS only).

Fix (link layer, /workspace/port/win95crt/win95extra.c l95_CryptAcquireContextW): if the first
CryptAcquireContextA call fails, retry with CRYPT_VERIFYCONTEXT | CRYPT_SILENT stripped (then
with CRYPT_NEWKEYSET + default container). After this, TLS 1.3 + HTTP/2 to https://example.com/
works on the OSR2 VM (curl verbose: TLSv1.3 handshake, HTTP/2 stream), and /s.js loads over HTTPS.
(A CA bundle was also copied to the share as d:\cacert.pem and run2.bat passes
--certificate=d:\cacert.pem to the browser so RequestServer verifies certificates; Win95 has no
system cert store and CURLSSLOPT_NATIVE_CA is a no-op for the OpenSSL backend.)

