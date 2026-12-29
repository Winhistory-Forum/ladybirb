# Windows 95 OSR2 runtime-link of all Ladybird executables — report

Status: **all 11 executables relinked and audited CLEAN** against the VM's own
Win95 OSR2 DLL export tables (no unknown DLLs, 0 missing exports).

Installed into `/workspace/build-win95/bin/`; copies + script in
`/workspace/port/win95crt/`.

## Command

    python3 /workspace/port/win95crt/relink-win95.py [--install] [target ...]

`--install` copies the relinked outputs into `/workspace/build-win95/bin/`.
**Run this again after any `ninja` relink** (the CMake link line still produces
the MSVCRT.dll / libstdc++-6.dll binaries).  The relinked exes are newer than
the objects, so ninja leaves them alone until an object changes.

## Exact link recipe / flags

For each target, the objects and `LINK_LIBRARIES` are read from
`/workspace/build-win95/build.ninja` and re-linked as:

    /usr/bin/i686-w64-mingw32-g++-posix -fuse-ld=lld \
        -static -static-libgcc -static-libstdc++ \
        -fstack-protector-strong -pthread -L/workspace/port/win95crt \
        <target objects...> \
        /workspace/port/win95crt/win95crt.o \
        /workspace/port/win95crt/win95compat.o \
        /workspace/port/win95crt/win95sync.o \
        /workspace/port/win95crt/win95extra.o \
        /workspace/port/win95crt/win95direct.o \
        /workspace/port/win95crt/wsock32shim.o \
        -o <out.exe> \
        -Wl,--start-group \
          <LINK_LIBRARIES minus -lws2_32 -lntdll -lcrypt32 -lavrt
             (also minus the explicit /usr/.../libws2_32.a paths)> \
          -lksguid \
          -lmsvcrtfb -lstdc++ -lmingwex -lmingw32 -lgcc -lgcc_eh -lmsvcrt -lpthread \
        -Wl,--end-group \
        -lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 \
        -luuid -lcomdlg32 -ladvapi32

Notes:
- `-static -static-libgcc -static-libstdc++` replaces libgcc_s_dw2-1.dll,
  libstdc++-6.dll, libwinpthread-1.dll and libssp-0.dll.
- `-L/workspace/port/win95crt` makes `-lmsvcrt` resolve to the MSVCRT40 import
  library (`libmsvcrt.a`), and `libmsvcrtfb.a` supplies MinGW's C99/UCRT
  fallback objects.
- The `--start-group` is required because gcc appends its runtime archives
  after the user libraries; everything (including the runtime archives) is in
  one group.
- `-lksguid` is a static GUID library (KSDATAFORMAT_* for LibMedia's WASAPI
  object); it adds no DLL import.
- `-lws2_32 -lntdll -lcrypt32 -lavrt` are dropped: those DLLs do not exist on
  stock Win95 OSR2, and their symbols are now provided by the shims below.
- Linker is lld (same as CMake's -fuse-ld=lld).  Resulting PEs keep
  MajorOSVersion 4.0 / MajorSubsystemVersion 4.0 and the same subsystem (CUI)
  as the original ninja link.

## What the shims cover

`port/win95crt/build.sh` builds all of these; all C, all compiled with
`-march=pentium -mno-sse -mno-sse2 -mno-mmx` (verified 0 SSE instructions):

- `win95compat.c` (existing): kernel32 shims from the js.exe work —
  GetModuleHandleExW, SetProcessAffinityMask, TryEnterCriticalSection,
  IsProcessorFeaturePresent, GetHandleInformation, FindFirstFileExW/FindNextFileW,
  GetModuleFileNameW, GetFullPathNameW, CreateFileMappingW, SetFilePointerEx,
  GlobalMemoryStatusEx, IsDebuggerPresent, GetProcessId, GetLocaleInfoEx,
  GetDateFormatEx, GetTimeFormatEx, GetNumberFormatEx, GetCurrencyFormatEx,
  LCIDToLocaleName, LocaleNameToLCID, ResolveLocaleName,
  GetDynamicTimeZoneInformation, GetGeoInfoW, GetUserGeoID.
- `win95sync.c` (new): SRW locks (Initialize/Acquire/Release Exclusive+Shared,
  TryAcquire*), condition variables (Initialize/SleepCS/SleepSRW/Wake/WakeAll),
  INIT_ONCE (InitOnceBeginInitialize/InitOnceComplete), fibers
  (CreateFiberEx/ConvertThreadToFiberEx/ConvertFiberToThread/SwitchToFiber/
  DeleteFiber).  SRW/CONDITION_VARIABLE/INIT_ONCE are lazily-allocated pointers
  to CRITICAL_SECTION/event state (single-word structs on i386; lock/cmpxchg
  since Win95 has no InterlockedCompareExchange).  Shared SRW acquisitions are
  backed by the same recursive CS (serialised), condition-variable waiters are
  per-waiter events.  Fibers use an assembly context switch that saves
  ebx/esi/edi/ebp/esp/eip plus the x87 state (FNSAVE/FRSTOR) on an allocated
  stack; this is used by OpenSSL's ASYNC dispatcher.
- `win95extra.c` (new):
  - kernel32: GetNativeSystemInfo, GetFileSizeEx, GetFileAttributesExW
    (FindFirstFileA-backed), GetThreadGroupAffinity (returns mask 1),
    RegisterWaitForSingleObject/UnregisterWait (waiter thread + cancel event
    for libxml2's thread-exit hooks);
  - advapi32: CryptAcquireContextW/CryptSignHashW -> A versions;
    CryptEnumProvidersW -> ERROR_CALL_NOT_IMPLEMENTED (not in Win95 advapi32);
  - ole32: CoInitializeEx -> CoInitialize (no DCOM95 on stock OSR2);
  - crypt32: CertOpenStore/CertOpenSystemStoreA+W/CertCloseStore/
    CertDuplicateCertificateContext/CertEnumCertificatesInStore/
    CertFindCertificateInStore/CertFreeCertificateContext/
    CertGetCertificateContextProperty/CertGetEnhancedKeyUsage/
    CertGetIntendedKeyUsage -> fail cleanly (no crypt32.dll; curl's OpenSSL
    backend then uses its bundled CA file instead of the Windows store);
  - avrt: AvSetMmThreadCharacteristicsW (returns dummy non-NULL handle) /
    AvRevertMmThreadCharacteristics (LibMedia's WASAPI backend; note the
    source-fix branch plans to drop the WASAPI backend on Win95);
  - msvcrt40: freopen_s (curl).
- `win95direct.c` (new): plain decorated-symbol aliases for shims that some
  objects reference without dllimport (Acquire/ReleaseSRWLock*,
  GetFileAttributesExW, GetFileSizeEx, CreateFileMappingW, GetFullPathNameW,
  SetFilePointerEx, AvSetMmThreadCharacteristicsW, AvRevertMmThreadCharacteristics).
  Without these the linker pulls the same-named member out of libkernel32.a /
  libavrt.a and reports a duplicate symbol against our __imp_ pointer.
- `wsock32shim.c` (extended): all 49 ws2_32 imports of the executables are
  interposed and forwarded to wsock32.dll (Winsock 1.1) via GetProcAddress, or
  emulated where Winsock 1.1 has no equivalent:
  - forwards: WSAStartup (reports requested 2.2 back to the caller), WSACleanup,
    WSAGetLastError/WSASetLastError, socket, bind, connect, listen, accept,
    closesocket, getsockname, getpeername, setsockopt, getsockopt, ioctlsocket,
    recv, recvfrom, send, sendto, shutdown, select, gethostbyname,
    gethostbyaddr, gethostname, getservbyname, getservbyport, inet_addr,
    inet_ntoa, htonl/htons/ntohl/ntohs, __WSAFDIsSet;
  - WSARecv/WSASend -> recv/send (non-overlapped only; overlapped returns
    WSAEOPNOTSUPP);
  - WSASocketA/WSASocketW -> socket() when lpProtocolInfo is NULL, else fails;
  - WSAIoctl: FIONBIO/FIONREAD -> ioctlsocket, SIO_KEEPALIVE_VALS ->
    SO_KEEPALIVE, everything else WSAEOPNOTSUPP;
  - WSAEventSelect / WSAEnumNetworkEvents / WSAWaitForMultipleEvents /
    WSACreateEvent/CloseEvent/SetEvent/ResetEvent: a 128-entry socket
    registration table polled with select() (level-triggered).  This is what
    libcurl's multi interface needs; WSAWaitForMultipleEvents also honours
    ordinary signalled event handles and timeouts.  closesocket() removes any
    registration for the socket;
  - getaddrinfo/freeaddrinfo/getnameinfo over inet_addr/gethostbyname/
    gethostbyaddr/getservbyname/getservbyport;
  - WspiapiGetAddrInfo/WspiapiFreeAddrInfo/WspiapiGetNameInfo/gai_strerrorA
    (OpenSSL's pre-XP compat calls);
  - WSADuplicateSocketW -> WSAEOPNOTSUPP (see residuals).
- `win95crt.c`: existing CRT shims (_mkgmtime32, _putenv_s, _i64toa, _ui64toa,
  rand_s, _lock/_unlock) plus an `isprint` emulation (msvcrt40.def's
  "replaced by emu") and its __imp__ pointer.
- `msvcrt40.def`: re-enabled plain `iswctype` export (the upstream
  msvcrt40.def.in line was mangled; libstdc++'s ctype_members needs
  __imp__iswctype).

## Audit result (after relink)

    ImageDecoder.exe  : advapi32(7) kernel32(102) msvcrt40(127) ole32(1) user32(3)
    Ladybird.exe      : advapi32(20) comdlg32(2) gdi32(14) kernel32(167)
                        msvcrt40(171) ole32(4) shell32(2) user32(75) winmm(2)
    RequestServer.exe : advapi32(22) kernel32(137) msvcrt40(135) ole32(1) user32(6)
    WebContent.exe    : advapi32(20) gdi32(5) kernel32(146) msvcrt40(171)
                        ole32(4) shell32(2) user32(18) winmm(2)
    WebDriver.exe     : advapi32(20) gdi32(5) kernel32(147) msvcrt40(172)
                        ole32(4) shell32(2) user32(18) winmm(2)
    WebWorker.exe     : advapi32(20) gdi32(5) kernel32(146) msvcrt40(171)
                        ole32(4) shell32(2) user32(18) winmm(2)
    dns.exe           : advapi32(15) kernel32(101) msvcrt40(109) ole32(1) user32(6)
    image.exe         : advapi32(7) kernel32(102) msvcrt40(125) ole32(1) user32(3)
    js.exe            : advapi32(7) kernel32(95) msvcrt40(99) ole32(1) user32(3)
    wasm.exe          : advapi32(7) kernel32(95) msvcrt40(97) ole32(1) user32(3)
    xml.exe           : advapi32(7) kernel32(93) msvcrt40(103) ole32(1) user32(3)

`check_pe.py`: **CLEAN** for all 11 (0 missing, no unknown DLLs).  No msvcrt.dll,
no libgcc_s/libstdc++-6/libwinpthread-1/libssp-0, no ws2_32/crypt32/avrt/ntdll.
(ole32 appears in every exe because win95extra.o's CoInitializeEx shim calls
CoInitialize; Win95 has ole32.dll.)

## Residual / known limitations

1. `WSADuplicateSocketW` cannot work on Winsock 1.1: the shim returns
   WSAEOPNOTSUPP.  LibCore/LibIPC socket passing (WebContent <-> RequestServer,
   WebDriver, WebWorker) needs the DuplicateHandle-based replacement — the
   source-fix branch is working on that.
2. WSAEventSelect family is a select()-polling emulation (level-triggered), not
   true Winsock 2 network events; adequate for libcurl's multi loop.
3. crypt32 is absent: no Windows root certificate store (curl uses its bundled
   CA file).  advapi32 CryptEnumProvidersW unsupported; CryptAcquireContextW /
   CryptSignHashW map to the A exports Win95 has (CSP availability depends on
   the Win95 install having the RSA base provider).
4. Fibers are a custom implementation; nothing in Ladybird calls
   ASYNC_start_job, so this path is only exercised if OpenSSL async is used.
   Not yet runtime-tested on the Win95 VM.
5. SRW shared locks are serialised (correct, less parallel).
6. RegisterWaitForSingleObject spawns one waiter thread per registration
   (libxml2 thread-exit cleanup).
7. Win95 runtime smoke test of the full GUI has not been done here (the VM was
   busy with the networking test); all validation so far is the export-table
   audit + real export-table check.

## Changed/added files

- `/workspace/port/win95crt/win95sync.c`, `win95extra.c`, `win95direct.c` (new)
- `/workspace/port/win95crt/wsock32shim.c` (extended to all 49 ws2_32 imports)
- `/workspace/port/win95crt/win95crt.c` (isprint emu), `msvcrt40.def` (iswctype)
- `/workspace/port/win95crt/build.sh` (compiles new shims; -fno-strict-aliasing)
- `/workspace/port/win95crt/relink-win95.py` (new: relinks all/selected exes + audit)
- `/workspace/port/win95crt/out/*.exe` and `/workspace/build-win95/bin/*.exe`

## Session note

The final full relink + `--install` was done at 23:29-23:35 UTC while the
source-fix/font branches were mid-rebuild (a concurrent skia rebuild briefly
made `SkFontMgr_New_Custom_Empty` undefined; after that settled all 11 linked
and audited CLEAN again).  The exes currently in `/workspace/build-win95/bin`
are the relinked Win95-clean ones.  If a later `ninja` invocation recreates
them (mtime newer than the objects -> ninja leaves them alone unless objects
change), re-run `python3 /workspace/port/win95crt/relink-win95.py --install`.
