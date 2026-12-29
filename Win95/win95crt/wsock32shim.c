/*
 * wsock32shim.c - networking shim for Ladybird on Windows 95.
 *
 * Stock Windows 95 OSR2 has WINSOCK.DLL (wsock32.dll, Winsock 1.1) but no
 * ws2_32.dll.  The Ladybird executables are built for Winsock 2, so they
 * would import ws2_32.dll and refuse to load there.
 *
 * This object interposes every ws2_32 import the executables have:
 *
 *   - With the Microsoft "Windows Sockets 2.0 for Windows 95 Update"
 *     (w95ws2setup.exe - it installs ws2_32.dll) every call is forwarded to
 *     the real Winsock 2 implementation.  With the MSR TCP/IPv6 driver
 *     (tcpip6.386) and its WinSock 2 provider (ws2ip6.dll) installed this is
 *     what makes AF_INET6 sockets, event select and overlapped I/O work.
 *     The update's ws2_32.dll has no getaddrinfo/freeaddrinfo/getnameinfo or
 *     inet_pton/inet_ntop; those are implemented here (using ws2ip6ns.dll's
 *     resolver when it is installed).
 *
 *   - Without ws2_32.dll (stock OSR2), Winsock 1.1 exports
 *     (socket/bind/connect/.../gethostbyname/select/...) are forwarded via
 *     LoadLibraryA("wsock32.dll") + GetProcAddress, and Winsock 2-only entry
 *     points are emulated on top of Winsock 1.1:
 *       WSAStartup: asks wsock32 for 1.1 but reports the requested version.
 *       WSASocketA/W: plain socket() when no protocol info is passed.
 *       WSARecv/WSASend: recv()/send() loops (non-overlapped only).
 *       WSAEventSelect/WSAEnumNetworkEvents/WSAWaitForMultipleEvents:
 *           a small registration table + select() polling (this is what
 *           libcurl's multi interface needs on Windows).
 *       WSAIoctl: FIONBIO/FIONREAD -> ioctlsocket, SIO_KEEPALIVE_VALS ->
 *           SO_KEEPALIVE; everything else WSAEOPNOTSUPP.
 *       WSADuplicateSocketW: fails with WSAEOPNOTSUPP (Winsock 1.1 cannot
 *           duplicate sockets; LibIPC's socket passing needs a source fix).
 *
 * The backend is decided by the first WSAStartup() call and never changes.
 */
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifndef EAI_OVERFLOW
#define EAI_OVERFLOW 10040 /* WSAEMSGSIZE; mingw-w64 headers do not define it */
#endif
#ifndef AI_NUMERICSERV
#define AI_NUMERICSERV 0x00000008 /* only declared for _WIN32_WINNT >= 0x0600 */
#endif
#ifndef AI_V4MAPPED
#define AI_V4MAPPED 0x00000800
#endif
#ifndef AI_ADDRCONFIG
#define AI_ADDRCONFIG 0x00000400
#endif
#ifndef SIO_KEEPALIVE_VALS
#define SIO_KEEPALIVE_VALS 0x98000004u
#endif
#ifndef SIO_IDEAL_SEND_BACKLOG_QUERY
#define SIO_IDEAL_SEND_BACKLOG_QUERY 0x4004747Bu
#endif

/* ---- backend selection -------------------------------------------------
 *
 * On stock Windows 95 OSR2 only wsock32.dll (Winsock 1.1) exists.  Once the
 * Microsoft Windows Sockets 2.0 for Windows 95 Update has been installed,
 * ws2_32.dll is present and is the preferred backend: every call below is
 * forwarded to it (real Winsock 2 event select, overlapped I/O, and the
 * AF_INET6 provider installed by the IPv6 driver package).
 */
enum {
    L95_NET_UNCHOSEN = 0,
    L95_NET_WS1 = 1, /* wsock32.dll (Winsock 1.1) */
    L95_NET_WS2 = 2, /* ws2_32.dll (Winsock 2 for Windows 95 update) */
};

static HMODULE l95_net_module;
static int l95_net_backend;
static LONG l95_net_lock;

/* Function pointers resolved from ws2_32.dll when it is the backend.
 * All NULL on stock OSR2 (Winsock 1.1), where the fallbacks below run. */
static struct {
    SOCKET (WSAAPI* WSASocketA)(int, int, int, LPWSAPROTOCOL_INFOA, GROUP, DWORD);
    SOCKET (WSAAPI* WSASocketW)(int, int, int, LPWSAPROTOCOL_INFOW, GROUP, DWORD);
    int (WSAAPI* WSADuplicateSocketW)(SOCKET, DWORD, LPWSAPROTOCOL_INFOW);
    int (WSAAPI* WSARecv)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
    int (WSAAPI* WSASend)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
    int (WSAAPI* WSAIoctl)(SOCKET, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE);
    HANDLE (WSAAPI* WSACreateEvent)(void);
    BOOL (WSAAPI* WSACloseEvent)(HANDLE);
    BOOL (WSAAPI* WSASetEvent)(HANDLE);
    BOOL (WSAAPI* WSAResetEvent)(HANDLE);
    int (WSAAPI* WSAEventSelect)(SOCKET, HANDLE, long);
    int (WSAAPI* WSAEnumNetworkEvents)(SOCKET, HANDLE, LPWSANETWORKEVENTS);
    DWORD (WSAAPI* WSAWaitForMultipleEvents)(DWORD, const HANDLE*, BOOL, DWORD, BOOL);
    int (WSAAPI* getaddrinfo)(const char*, const char*, const struct addrinfo*, struct addrinfo**);
    void (WSAAPI* freeaddrinfo)(struct addrinfo*);
    int (WSAAPI* getnameinfo)(const struct sockaddr*, int, char*, DWORD, char*, DWORD, int);
} l95_ws2;

static LONG l95_net_cmpxchg_state(LONG volatile* target, LONG exchange, LONG comparand)
{
    LONG old = comparand;
    __asm__ __volatile__("lock; cmpxchgl %2, %1"
                         : "+a"(old), "+m"(*target)
                         : "r"(exchange)
                         : "memory");
    return old;
}

static void l95_net_acquire(void)
{
    while (l95_net_cmpxchg_state(&l95_net_lock, 1, 0) != 0)
        Sleep(0);
}

static void l95_net_release(void)
{
    l95_net_lock = 0;
}

static int l95_is_ws2(void)
{
    return l95_net_backend == L95_NET_WS2;
}

/* Diagnostics / tests: set to 1 to ignore ws2_32.dll even if it is installed
 * (forces the Winsock 1.1 fallback path). */
int l95_force_winsock1;

static int l95_force_winsock1_from_env(void)
{
    char const* value = getenv("L95_FORCE_WINSOCK1");
    return value && *value && *value != '0';
}
/* 0 = not decided yet, 1 = wsock32 (Winsock 1.1), 2 = ws2_32 (Winsock 2). */
int l95_backend_id(void)
{
    return l95_net_backend;
}

static void l95_ws2_bind_all(void)
{
    HMODULE module = l95_net_module;

    if (!module)
        return;
#define L95_WS2_BIND(field) (*(FARPROC*)&l95_ws2.field = GetProcAddress(module, #field))
    L95_WS2_BIND(WSASocketA);
    L95_WS2_BIND(WSASocketW);
    L95_WS2_BIND(WSADuplicateSocketW);
    L95_WS2_BIND(WSARecv);
    L95_WS2_BIND(WSASend);
    L95_WS2_BIND(WSAIoctl);
    L95_WS2_BIND(WSACreateEvent);
    L95_WS2_BIND(WSACloseEvent);
    L95_WS2_BIND(WSASetEvent);
    L95_WS2_BIND(WSAResetEvent);
    L95_WS2_BIND(WSAEventSelect);
    L95_WS2_BIND(WSAEnumNetworkEvents);
    L95_WS2_BIND(WSAWaitForMultipleEvents);
    L95_WS2_BIND(getaddrinfo);
    L95_WS2_BIND(freeaddrinfo);
    L95_WS2_BIND(getnameinfo);
#undef L95_WS2_BIND
}

/* Used before WSAStartup has picked a backend: prefer ws2_32.dll if present. */
static HMODULE l95_active_module(void)
{
    HMODULE module = l95_net_module;

    if (module)
        return module;

    module = LoadLibraryA("ws2_32.dll");
    if (module) {
        l95_net_backend = L95_NET_WS2;
        l95_net_module = module;
        l95_ws2_bind_all();
        return module;
    }

    module = LoadLibraryA("wsock32.dll");
    if (!module)
        return NULL;
    l95_net_backend = L95_NET_WS1;
    l95_net_module = module;
    return module;
}

static FARPROC l95_resolve(char const* name)
{
    HMODULE module = l95_active_module();

    if (!module)
        return NULL;
    return GetProcAddress(module, name);
}

#define L95_BIND(name, ptr) (*(FARPROC*)&(ptr) = l95_resolve(#name))

/* ---- socket address-family registry -----------------------------------
 *
 * Windows 95's ws2_32.dll select() fails with WSAENOTSOCK (10038) when one
 * fd_set mixes sockets from different providers (an AF_INET socket from
 * MSAFD with an AF_INET6 socket from ws2ip6.dll).  Remember the address
 * family of every socket we create so that l95_select() can split such a
 * set into one select() call per family (each single-family call works).
 */
#define L95_SOCKET_FAMILY_SLOTS 256

struct l95_socket_family {
    SOCKET sock;
    int family;
};

static struct l95_socket_family l95_socket_families[L95_SOCKET_FAMILY_SLOTS];
static LONG l95_socket_families_lock;
static int l95_socket_families_ready;

static void l95_socket_families_acquire(void)
{
    while (l95_net_cmpxchg_state(&l95_socket_families_lock, 1, 0) != 0)
        Sleep(0);
}

static void l95_socket_families_release(void)
{
    l95_socket_families_lock = 0;
}

static void l95_socket_families_init(void)
{
    int i;

    if (l95_socket_families_ready)
        return;
    for (i = 0; i < L95_SOCKET_FAMILY_SLOTS; i++)
        l95_socket_families[i].sock = INVALID_SOCKET;
    l95_socket_families_ready = 1;
}

static void l95_socket_family_add(SOCKET s, int family)
{
    int i, free_index = -1;

    if (s == INVALID_SOCKET)
        return;
    if (family != AF_INET && family != AF_INET6)
        family = AF_INET;
    l95_socket_families_acquire();
    l95_socket_families_init();
    for (i = 0; i < L95_SOCKET_FAMILY_SLOTS; i++) {
        if (l95_socket_families[i].sock == s) {
            l95_socket_families[i].family = family;
            l95_socket_families_release();
            return;
        }
        if (l95_socket_families[i].sock == INVALID_SOCKET && free_index < 0)
            free_index = i;
    }
    if (free_index >= 0) {
        l95_socket_families[free_index].sock = s;
        l95_socket_families[free_index].family = family;
    }
    l95_socket_families_release();
}

static int l95_socket_family_from_request(int af, int info_family)
{
    if (af == AF_INET6 || info_family == AF_INET6)
        return AF_INET6;
    return AF_INET;
}

static void l95_socket_family_remove(SOCKET s)
{
    int i;

    if (s == INVALID_SOCKET)
        return;
    l95_socket_families_acquire();
    if (l95_socket_families_ready) {
        for (i = 0; i < L95_SOCKET_FAMILY_SLOTS; i++) {
            if (l95_socket_families[i].sock == s) {
                l95_socket_families[i].sock = INVALID_SOCKET;
                l95_socket_families[i].family = AF_INET;
            }
        }
    }
    l95_socket_families_release();
}

static int l95_socket_family(SOCKET s)
{
    int i, family = AF_INET;

    l95_socket_families_acquire();
    if (l95_socket_families_ready) {
        for (i = 0; i < L95_SOCKET_FAMILY_SLOTS; i++) {
            if (l95_socket_families[i].sock == s) {
                family = l95_socket_families[i].family;
                break;
            }
        }
    }
    l95_socket_families_release();
    return family;
}

static void l95_netregs_remove(SOCKET s);

/* ---- forwarded Winsock 1.1 functions (exported by both backends) ------ */

int WSAAPI l95_WSAStartup(WORD version, LPWSADATA wsa)
{
    HMODULE module;
    int (WSAAPI* pfn)(WORD, LPWSADATA);
    int rc;

    if (!wsa)
        return WSAEINVAL;

    l95_net_acquire();
    if (l95_net_backend == L95_NET_UNCHOSEN) {
        /* First call: use the Windows Sockets 2 update if it is installed. */
        module = (l95_force_winsock1 || l95_force_winsock1_from_env()) ? NULL : LoadLibraryA("ws2_32.dll");
        if (module) {
            *(FARPROC*)&pfn = GetProcAddress(module, "WSAStartup");
            if (pfn) {
                /* Win95's ws2_32.dll reports 2.2 for a 2.2 request (the
                 * requested version is clamped to the 2.2 maximum). */
                rc = pfn(version, wsa);
                if (rc == 0) {
                    l95_net_module = module;
                    l95_net_backend = L95_NET_WS2;
                    l95_ws2_bind_all();
                    l95_net_release();
                    return 0;
                }
            }
            FreeLibrary(module);
        }

        /* Stock Windows 95: Winsock 1.1 only. */
        module = LoadLibraryA("wsock32.dll");
        if (module) {
            *(FARPROC*)&pfn = GetProcAddress(module, "WSAStartup");
            if (pfn) {
                rc = pfn(MAKEWORD(1, 1), wsa);
                if (rc == 0) {
                    /* Report back what the caller asked for; LibCore VERIFYs wVersion. */
                    wsa->wVersion = version;
                    wsa->wHighVersion = version;
                    l95_net_module = module;
                    l95_net_backend = L95_NET_WS1;
                    l95_net_release();
                    return 0;
                }
            }
            FreeLibrary(module);
        }
        l95_net_release();
        return WSANOTINITIALISED;
    }

    module = l95_net_module;
    if (l95_net_backend == L95_NET_WS2) {
        *(FARPROC*)&pfn = GetProcAddress(module, "WSAStartup");
        rc = pfn ? pfn(version, wsa) : WSANOTINITIALISED;
    } else {
        *(FARPROC*)&pfn = GetProcAddress(module, "WSAStartup");
        rc = pfn ? pfn(MAKEWORD(1, 1), wsa) : WSANOTINITIALISED;
        if (rc == 0) {
            wsa->wVersion = version;
            wsa->wHighVersion = version;
        }
    }
    l95_net_release();
    return rc;
}

int WSAAPI l95_WSACleanup(void)
{
    static int (WSAAPI* pfn)(void);
    if (!pfn) {
        L95_BIND(WSACleanup, pfn);
        if (!pfn)
            return WSANOTINITIALISED;
    }
    return pfn();
}

int WSAAPI l95_WSAGetLastError(void)
{
    static int (WSAAPI* pfn)(void);
    if (!pfn) {
        L95_BIND(WSAGetLastError, pfn);
        if (!pfn)
            return 0;
    }
    return pfn();
}

void WSAAPI l95_WSASetLastError(int err)
{
    static void (WSAAPI* pfn)(int);
    if (!pfn) {
        L95_BIND(WSASetLastError, pfn);
        if (!pfn)
            return;
    }
    pfn(err);
}

SOCKET WSAAPI l95_socket(int af, int type, int protocol)
{
    static SOCKET (WSAAPI* pfn)(int, int, int);
    SOCKET s;

    if (!pfn) {
        L95_BIND(socket, pfn);
        if (!pfn)
            return INVALID_SOCKET;
    }
    s = pfn(af, type, protocol);
    if (s != INVALID_SOCKET)
        l95_socket_family_add(s, af);
    return s;
}

int WSAAPI l95_bind(SOCKET s, const struct sockaddr* name, int namelen)
{
    static int (WSAAPI* pfn)(SOCKET, const struct sockaddr*, int);
    if (!pfn) {
        L95_BIND(bind, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, name, namelen);
}

int WSAAPI l95_connect(SOCKET s, const struct sockaddr* name, int namelen)
{
    static int (WSAAPI* pfn)(SOCKET, const struct sockaddr*, int);
    if (!pfn) {
        L95_BIND(connect, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, name, namelen);
}

int WSAAPI l95_listen(SOCKET s, int backlog)
{
    static int (WSAAPI* pfn)(SOCKET, int);
    if (!pfn) {
        L95_BIND(listen, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, backlog);
}

SOCKET WSAAPI l95_accept(SOCKET s, struct sockaddr* addr, int* addrlen)
{
    static SOCKET (WSAAPI* pfn)(SOCKET, struct sockaddr*, int*);
    SOCKET accepted;

    if (!pfn) {
        L95_BIND(accept, pfn);
        if (!pfn)
            return INVALID_SOCKET;
    }
    accepted = pfn(s, addr, addrlen);
    if (accepted != INVALID_SOCKET)
        l95_socket_family_add(accepted, l95_socket_family(s));
    return accepted;
}

int WSAAPI l95_closesocket(SOCKET s)
{
    static int (WSAAPI* pfn)(SOCKET);
    l95_netregs_remove(s);
    l95_socket_family_remove(s);
    if (!pfn) {
        L95_BIND(closesocket, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s);
}

int WSAAPI l95_getsockname(SOCKET s, struct sockaddr* name, int* namelen)
{
    static int (WSAAPI* pfn)(SOCKET, struct sockaddr*, int*);
    if (!pfn) {
        L95_BIND(getsockname, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, name, namelen);
}

int WSAAPI l95_getpeername(SOCKET s, struct sockaddr* name, int* namelen)
{
    static int (WSAAPI* pfn)(SOCKET, struct sockaddr*, int*);
    if (!pfn) {
        L95_BIND(getpeername, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, name, namelen);
}

int WSAAPI l95_setsockopt(SOCKET s, int level, int optname, const char* optval, int optlen)
{
    static int (WSAAPI* pfn)(SOCKET, int, int, const char*, int);
    if (!pfn) {
        L95_BIND(setsockopt, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, level, optname, optval, optlen);
}

int WSAAPI l95_getsockopt(SOCKET s, int level, int optname, char* optval, int* optlen)
{
    static int (WSAAPI* pfn)(SOCKET, int, int, char*, int*);
    if (!pfn) {
        L95_BIND(getsockopt, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, level, optname, optval, optlen);
}

int WSAAPI l95_ioctlsocket(SOCKET s, long cmd, u_long* argp)
{
    static int (WSAAPI* pfn)(SOCKET, long, u_long*);
    if (!pfn) {
        L95_BIND(ioctlsocket, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, cmd, argp);
}

int WSAAPI l95_recv(SOCKET s, char* buf, int len, int flags)
{
    static int (WSAAPI* pfn)(SOCKET, char*, int, int);
    if (!pfn) {
        L95_BIND(recv, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, buf, len, flags);
}

int WSAAPI l95_recvfrom(SOCKET s, char* buf, int len, int flags, struct sockaddr* from, int* fromlen)
{
    static int (WSAAPI* pfn)(SOCKET, char*, int, int, struct sockaddr*, int*);
    if (!pfn) {
        L95_BIND(recvfrom, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, buf, len, flags, from, fromlen);
}

int WSAAPI l95_send(SOCKET s, const char* buf, int len, int flags)
{
    static int (WSAAPI* pfn)(SOCKET, const char*, int, int);
    if (!pfn) {
        L95_BIND(send, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, buf, len, flags);
}

int WSAAPI l95_sendto(SOCKET s, const char* buf, int len, int flags, const struct sockaddr* to, int tolen)
{
    static int (WSAAPI* pfn)(SOCKET, const char*, int, int, const struct sockaddr*, int);
    if (!pfn) {
        L95_BIND(sendto, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, buf, len, flags, to, tolen);
}

int WSAAPI l95_shutdown(SOCKET s, int how)
{
    static int (WSAAPI* pfn)(SOCKET, int);
    if (!pfn) {
        L95_BIND(shutdown, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(s, how);
}

/* ---- select() over mixed address families (Win95 ws2_32 workaround) --- */

static int l95_fd_set_has_family(fd_set const* set, int family)
{
    u_int i;

    if (!set)
        return 0;
    for (i = 0; i < set->fd_count; i++) {
        if (l95_socket_family(set->fd_array[i]) == family)
            return 1;
    }
    return 0;
}

static void l95_fd_set_add_family(fd_set* dst, fd_set const* src, int family)
{
    u_int i;

    if (!src)
        return;
    for (i = 0; i < src->fd_count; i++) {
        if (l95_socket_family(src->fd_array[i]) == family)
            FD_SET(src->fd_array[i], dst);
    }
}

static void l95_fd_set_merge_ready(fd_set* dst, fd_set const* a, fd_set const* b)
{
    u_int i;

    FD_ZERO(dst);
    for (i = 0; i < a->fd_count; i++)
        FD_SET(a->fd_array[i], dst);
    for (i = 0; i < b->fd_count; i++)
        FD_SET(b->fd_array[i], dst);
}

/* Winsock select() is all-or-nothing per provider on Windows 95: a set that contains an AF_INET
 * socket and an AF_INET6 socket fails with WSAENOTSOCK.  Poll the two families separately with a
 * zero timeout (each of those works) until something is ready or the caller's timeout expires. */
static int l95_select_split(int nfds, fd_set* rfds, fd_set* wfds, fd_set* efds, const struct timeval* tv)
{
    int (WSAAPI* real_select)(int, fd_set*, fd_set*, fd_set*, const struct timeval*);
    fd_set r4, w4, e4, r6, w6, e6;
    int rc4, rc6;
    DWORD start, timeout_ms = 0;
    int infinite = (tv == NULL);

    *(FARPROC*)&real_select = l95_resolve("select");
    if (!real_select) {
        WSASetLastError(WSANOTINITIALISED);
        return SOCKET_ERROR;
    }

    if (!infinite) {
        long long ms = (long long)tv->tv_sec * 1000 + ((long long)tv->tv_usec + 999) / 1000;
        if (ms < 0)
            ms = 0;
        timeout_ms = ms > 0x7fffffffLL ? 0x7fffffffUL : (DWORD)ms;
    }
    start = GetTickCount();

    for (;;) {
        struct timeval zero;

        FD_ZERO(&r4); FD_ZERO(&w4); FD_ZERO(&e4);
        FD_ZERO(&r6); FD_ZERO(&w6); FD_ZERO(&e6);
        l95_fd_set_add_family(&r4, rfds, AF_INET);
        l95_fd_set_add_family(&w4, wfds, AF_INET);
        l95_fd_set_add_family(&e4, efds, AF_INET);
        l95_fd_set_add_family(&r6, rfds, AF_INET6);
        l95_fd_set_add_family(&w6, wfds, AF_INET6);
        l95_fd_set_add_family(&e6, efds, AF_INET6);

        zero.tv_sec = 0;
        zero.tv_usec = 0;
        rc4 = 0;
        if (r4.fd_count || w4.fd_count || e4.fd_count)
            rc4 = real_select(0, r4.fd_count ? &r4 : NULL, w4.fd_count ? &w4 : NULL, e4.fd_count ? &e4 : NULL, &zero);
        if (rc4 == SOCKET_ERROR)
            return SOCKET_ERROR;
        rc6 = 0;
        if (r6.fd_count || w6.fd_count || e6.fd_count)
            rc6 = real_select(0, r6.fd_count ? &r6 : NULL, w6.fd_count ? &w6 : NULL, e6.fd_count ? &e6 : NULL, &zero);
        if (rc6 == SOCKET_ERROR)
            return SOCKET_ERROR;

        if (rc4 > 0 || rc6 > 0) {
            if (rfds)
                l95_fd_set_merge_ready(rfds, &r4, &r6);
            if (wfds)
                l95_fd_set_merge_ready(wfds, &w4, &w6);
            if (efds)
                l95_fd_set_merge_ready(efds, &e4, &e6);
            return rc4 + rc6;
        }
        if (!infinite && (DWORD)(GetTickCount() - start) >= timeout_ms)
            break;
        Sleep(1);
    }

    if (rfds)
        FD_ZERO(rfds);
    if (wfds)
        FD_ZERO(wfds);
    if (efds)
        FD_ZERO(efds);
    return 0;
}

int WSAAPI l95_select(int nfds, fd_set* rfds, fd_set* wfds, fd_set* efds, const struct timeval* tv)
{
    static int (WSAAPI* pfn)(int, fd_set*, fd_set*, fd_set*, const struct timeval*);

    if (!pfn) {
        L95_BIND(select, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    if (l95_is_ws2()) {
        int has_v6 = l95_fd_set_has_family(rfds, AF_INET6) || l95_fd_set_has_family(wfds, AF_INET6) || l95_fd_set_has_family(efds, AF_INET6);
        int has_v4 = l95_fd_set_has_family(rfds, AF_INET) || l95_fd_set_has_family(wfds, AF_INET) || l95_fd_set_has_family(efds, AF_INET);
        if (has_v6 && has_v4)
            return l95_select_split(nfds, rfds, wfds, efds, tv);
    }
    return pfn(nfds, rfds, wfds, efds, tv);
}

struct hostent* WSAAPI l95_gethostbyname(const char* name)
{
    static struct hostent* (WSAAPI* pfn)(const char*);
    if (!pfn) {
        L95_BIND(gethostbyname, pfn);
        if (!pfn)
            return NULL;
    }
    return pfn(name);
}

struct hostent* WSAAPI l95_gethostbyaddr(const char* addr, int len, int type)
{
    static struct hostent* (WSAAPI* pfn)(const char*, int, int);
    if (!pfn) {
        L95_BIND(gethostbyaddr, pfn);
        if (!pfn)
            return NULL;
    }
    return pfn(addr, len, type);
}

int WSAAPI l95_gethostname(char* name, int namelen)
{
    static int (WSAAPI* pfn)(char*, int);
    if (!pfn) {
        L95_BIND(gethostname, pfn);
        if (!pfn)
            return SOCKET_ERROR;
    }
    return pfn(name, namelen);
}

struct servent* WSAAPI l95_getservbyname(const char* name, const char* proto)
{
    static struct servent* (WSAAPI* pfn)(const char*, const char*);
    if (!pfn) {
        L95_BIND(getservbyname, pfn);
        if (!pfn)
            return NULL;
    }
    return pfn(name, proto);
}

struct servent* WSAAPI l95_getservbyport(int port, const char* proto)
{
    static struct servent* (WSAAPI* pfn)(int, const char*);
    if (!pfn) {
        L95_BIND(getservbyport, pfn);
        if (!pfn)
            return NULL;
    }
    return pfn(port, proto);
}

unsigned long WSAAPI l95_inet_addr(const char* cp)
{
    static unsigned long (WSAAPI* pfn)(const char*);
    if (!pfn) {
        L95_BIND(inet_addr, pfn);
        if (!pfn)
            return INADDR_NONE;
    }
    return pfn(cp);
}

char* WSAAPI l95_inet_ntoa(struct in_addr in)
{
    static char* (WSAAPI* pfn)(struct in_addr);
    if (!pfn) {
        L95_BIND(inet_ntoa, pfn);
        if (!pfn)
            return NULL;
    }
    return pfn(in);
}

u_long WSAAPI l95_ntohl(u_long netlong)
{
    return ((netlong & 0x000000ffu) << 24) | ((netlong & 0x0000ff00u) << 8)
        | ((netlong & 0x00ff0000u) >> 8) | ((netlong & 0xff000000u) >> 24);
}

unsigned long WSAAPI l95_htonl(unsigned long hostlong)
{
    return l95_ntohl(hostlong);
}

unsigned short WSAAPI l95_htons(unsigned short hostshort)
{
    return (unsigned short)((hostshort << 8) | (hostshort >> 8));
}

unsigned short WSAAPI l95_ntohs(unsigned short netshort)
{
    return l95_htons(netshort);
}

int WSAAPI l95___WSAFDIsSet(SOCKET s, fd_set* set)
{
    static int (WSAAPI* pfn)(SOCKET, fd_set*);
    if (!pfn) {
        L95_BIND(__WSAFDIsSet, pfn);
        if (!pfn)
            return 0;
    }
    return pfn(s, set);
}

/* mingw's psdk_inc/_fd_types.h declares __WSAFDIsSet() without dllimport and
 * FD_ISSET() calls it under that plain name, so provide the decorated symbol
 * too (the name is the Win32 export name without the leading underscore). */
int WSAAPI l95_WSAFDIsSet_direct(SOCKET s, fd_set* set) __asm__("___WSAFDIsSet@8");
int WSAAPI l95_WSAFDIsSet_direct(SOCKET s, fd_set* set)
{
    return l95___WSAFDIsSet(s, set);
}

/* ---- Winsock 2-only entry points -------------------------------------- */

SOCKET WSAAPI l95_WSASocketW(int af, int type, int protocol, LPWSAPROTOCOL_INFOW info, GROUP group, DWORD flags)
{
    if (l95_ws2.WSASocketW) {
        SOCKET s = l95_ws2.WSASocketW(af, type, protocol, info, group, flags);
        if (s != INVALID_SOCKET)
            l95_socket_family_add(s, l95_socket_family_from_request(af, info ? info->iAddressFamily : 0));
        return s;
    }
    (void)group;
    (void)flags;
    if (info) {
        WSASetLastError(WSAEOPNOTSUPP);
        return INVALID_SOCKET;
    }
    return l95_socket(af, type, protocol);
}

SOCKET WSAAPI l95_WSASocketA(int af, int type, int protocol, LPWSAPROTOCOL_INFOA info, GROUP group, DWORD flags)
{
    if (l95_ws2.WSASocketA) {
        SOCKET s = l95_ws2.WSASocketA(af, type, protocol, info, group, flags);
        if (s != INVALID_SOCKET)
            l95_socket_family_add(s, l95_socket_family_from_request(af, info ? info->iAddressFamily : 0));
        return s;
    }
    (void)group;
    (void)flags;
    if (info) {
        WSASetLastError(WSAEOPNOTSUPP);
        return INVALID_SOCKET;
    }
    return l95_socket(af, type, protocol);
}

int WSAAPI l95_WSADuplicateSocketW(SOCKET s, DWORD pid, LPWSAPROTOCOL_INFOW info)
{
    if (l95_ws2.WSADuplicateSocketW)
        return l95_ws2.WSADuplicateSocketW(s, pid, info);
    (void)s;
    (void)pid;
    (void)info;
    WSASetLastError(WSAEOPNOTSUPP);
    return SOCKET_ERROR;
}

int WSAAPI l95_WSARecv(SOCKET s, LPWSABUF bufs, DWORD count, LPDWORD received,
                       LPDWORD flags, LPWSAOVERLAPPED ov, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr)
{
    DWORD total = 0, i;
    int f;

    if (l95_ws2.WSARecv)
        return l95_ws2.WSARecv(s, bufs, count, received, flags, ov, cr);

    f = flags ? (int)*flags : 0;

    if (ov || cr) {
        WSASetLastError(WSAEOPNOTSUPP);
        return SOCKET_ERROR;
    }
    if (!bufs || count == 0) {
        WSASetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }
    for (i = 0; i < count; i++) {
        int r;
        if (bufs[i].len == 0)
            continue;
        r = l95_recv(s, bufs[i].buf, (int)bufs[i].len, f);
        if (r == SOCKET_ERROR) {
            if (i == 0)
                return SOCKET_ERROR;
            break;
        }
        total += (DWORD)r;
        if ((DWORD)r < bufs[i].len)
            break;
    }
    if (received)
        *received = total;
    if (flags)
        *flags = 0;
    return 0;
}

int WSAAPI l95_WSASend(SOCKET s, LPWSABUF bufs, DWORD count, LPDWORD sent,
                       DWORD flags, LPWSAOVERLAPPED ov, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr)
{
    DWORD total = 0, i;

    if (l95_ws2.WSASend)
        return l95_ws2.WSASend(s, bufs, count, sent, flags, ov, cr);

    if (ov || cr) {
        WSASetLastError(WSAEOPNOTSUPP);
        return SOCKET_ERROR;
    }
    if (!bufs || count == 0) {
        WSASetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }
    for (i = 0; i < count; i++) {
        int r;
        if (bufs[i].len == 0)
            continue;
        r = l95_send(s, bufs[i].buf, (int)bufs[i].len, (int)flags);
        if (r == SOCKET_ERROR) {
            if (i == 0)
                return SOCKET_ERROR;
            break;
        }
        total += (DWORD)r;
        if ((DWORD)r < bufs[i].len)
            break;
    }
    if (sent)
        *sent = total;
    return 0;
}

int WSAAPI l95_WSAIoctl(SOCKET s, DWORD code, LPVOID inbuf, DWORD inlen,
                        LPVOID outbuf, DWORD outlen, LPDWORD returned,
                        LPWSAOVERLAPPED ov, LPWSAOVERLAPPED_COMPLETION_ROUTINE cr)
{
    if (l95_ws2.WSAIoctl) {
        int rc = l95_ws2.WSAIoctl(s, code, inbuf, inlen, outbuf, outlen, returned, ov, cr);
        if (rc == 0)
            return 0;
        if (WSAGetLastError() != WSAEOPNOTSUPP)
            return SOCKET_ERROR;
        /* Not supported by this provider: try the Winsock 1.1 fallbacks. */
    }
    (void)inlen;
    (void)outlen;
    (void)ov;
    (void)cr;
    if (returned)
        *returned = 0;

    if (code == FIONBIO) {
        if (!inbuf || inlen < sizeof(u_long)) {
            WSASetLastError(WSAEINVAL);
            return SOCKET_ERROR;
        }
        if (l95_ioctlsocket(s, FIONBIO, (u_long*)inbuf) == SOCKET_ERROR)
            return SOCKET_ERROR;
        if (returned)
            *returned = sizeof(u_long);
        return 0;
    }
    if (code == FIONREAD) {
        if (!outbuf || outlen < sizeof(u_long)) {
            WSASetLastError(WSAEINVAL);
            return SOCKET_ERROR;
        }
        if (l95_ioctlsocket(s, FIONREAD, (u_long*)outbuf) == SOCKET_ERROR)
            return SOCKET_ERROR;
        if (returned)
            *returned = sizeof(u_long);
        return 0;
    }
    if (code == SIO_KEEPALIVE_VALS) {
        /* struct tcp_keepalive { u_long onoff, keepalivetime, keepaliveinterval; } */
        const u_long* vals = (const u_long*)inbuf;
        int onoff = (vals && inlen >= 4 && vals[0]) ? 1 : 0;
        if (l95_setsockopt(s, SOL_SOCKET, SO_KEEPALIVE, (const char*)&onoff, sizeof(onoff)) == SOCKET_ERROR)
            return SOCKET_ERROR;
        return 0;
    }
    WSASetLastError(WSAEOPNOTSUPP);
    return SOCKET_ERROR;
}

/* ---- WSAEventSelect & friends over select() --------------------------- */

#define L95_NETREGS 128
typedef struct l95_netreg {
    SOCKET sock;
    HANDLE event;
    long mask;
} l95_netreg;

static l95_netreg l95_netregs[L95_NETREGS];
static LONG l95_netregs_lock;

static LONG l95_net_cmpxchg(volatile LONG* target, LONG exchange, LONG comparand)
{
    LONG old = comparand;
    __asm__ __volatile__("lock; cmpxchgl %2, %1"
                         : "+a"(old), "+m"(*target)
                         : "r"(exchange)
                         : "memory");
    return old;
}

static void l95_netregs_acquire(void)
{
    while (l95_net_cmpxchg(&l95_netregs_lock, 1, 0) != 0)
        Sleep(0);
}

static void l95_netregs_release(void)
{
    InterlockedExchange(&l95_netregs_lock, 0);
}

static void l95_netregs_remove(SOCKET s)
{
    int i;
    l95_netregs_acquire();
    for (i = 0; i < L95_NETREGS; i++) {
        if (l95_netregs[i].sock == s) {
            l95_netregs[i].sock = INVALID_SOCKET;
            l95_netregs[i].event = NULL;
            l95_netregs[i].mask = 0;
        }
    }
    l95_netregs_release();
}

static BOOL l95_netregs_find(SOCKET s, l95_netreg* out)
{
    int i;
    BOOL found = FALSE;
    l95_netregs_acquire();
    for (i = 0; i < L95_NETREGS; i++) {
        if (l95_netregs[i].sock == s) {
            *out = l95_netregs[i];
            found = TRUE;
            break;
        }
    }
    l95_netregs_release();
    return found;
}

HANDLE WSAAPI l95_WSACreateEvent(void)
{
    if (l95_ws2.WSACreateEvent)
        return l95_ws2.WSACreateEvent();
    return CreateEventA(NULL, TRUE, FALSE, NULL);
}

BOOL WSAAPI l95_WSACloseEvent(HANDLE ev)
{
    if (l95_ws2.WSACloseEvent)
        return l95_ws2.WSACloseEvent(ev);
    return CloseHandle(ev);
}

BOOL WSAAPI l95_WSASetEvent(HANDLE ev)
{
    if (l95_ws2.WSASetEvent)
        return l95_ws2.WSASetEvent(ev);
    return SetEvent(ev);
}

BOOL WSAAPI l95_WSAResetEvent(HANDLE ev)
{
    if (l95_ws2.WSAResetEvent)
        return l95_ws2.WSAResetEvent(ev);
    return ResetEvent(ev);
}

int WSAAPI l95_WSAEventSelect(SOCKET s, HANDLE ev, long mask)
{
    int i, free_i = -1;

    if (l95_ws2.WSAEventSelect)
        return l95_ws2.WSAEventSelect(s, ev, mask);

    if (mask == 0) {
        l95_netregs_remove(s);
        return 0;
    }
    if (!ev) {
        WSASetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }

    l95_netregs_acquire();
    for (i = 0; i < L95_NETREGS; i++) {
        if (l95_netregs[i].sock == s)
            break;
        if (l95_netregs[i].sock == INVALID_SOCKET && free_i < 0)
            free_i = i;
    }
    if (i == L95_NETREGS) {
        if (free_i < 0) {
            l95_netregs_release();
            WSASetLastError(WSAENOBUFS);
            return SOCKET_ERROR;
        }
        i = free_i;
    }
    l95_netregs[i].sock = s;
    l95_netregs[i].event = ev;
    l95_netregs[i].mask = mask;
    l95_netregs_release();

    {
        u_long one = 1;
        l95_ioctlsocket(s, FIONBIO, &one); /* Winsock 2 makes the socket nonblocking */
    }
    return 0;
}

/* Compute the currently pending network events for one socket (level triggered). */
static long l95_net_events(SOCKET s, long mask)
{
    fd_set rfds, wfds, efds;
    struct timeval tv;
    long ev = 0;
    int r;

    FD_ZERO(&rfds);
    FD_ZERO(&wfds);
    FD_ZERO(&efds);
    if (mask & (FD_READ | FD_ACCEPT | FD_CLOSE))
        FD_SET(s, &rfds);
    if (mask & (FD_WRITE | FD_CONNECT))
        FD_SET(s, &wfds);
    if (mask & FD_OOB)
        FD_SET(s, &efds);
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    r = l95_select(0, &rfds, &wfds, &efds, &tv);
    if (r <= 0)
        return ev;

    if (FD_ISSET(s, &rfds)) {
        if (mask & FD_CLOSE) {
            char c;
            int n = l95_recv(s, &c, 1, MSG_PEEK);
            if (n == 0) {
                ev |= (mask & FD_CLOSE);
            } else if (n > 0) {
                if (mask & FD_READ)
                    ev |= FD_READ;
                else if (mask & FD_ACCEPT)
                    ev |= FD_ACCEPT;
                else
                    ev |= (mask & FD_CLOSE);
            } else {
                /* recv() fails on a listening socket (WSAENOTCONN): readable
                 * means an incoming connection is pending. */
                if (mask & FD_ACCEPT)
                    ev |= FD_ACCEPT;
                else if (mask & FD_READ)
                    ev |= FD_READ;
            }
        } else if (mask & FD_READ) {
            ev |= FD_READ;
        } else if (mask & FD_ACCEPT) {
            ev |= FD_ACCEPT;
        }
    }
    if (FD_ISSET(s, &wfds))
        ev |= (mask & (FD_WRITE | FD_CONNECT));
    if (FD_ISSET(s, &efds))
        ev |= (mask & FD_OOB);
    return ev;
}

int WSAAPI l95_WSAEnumNetworkEvents(SOCKET s, HANDLE ev, LPWSANETWORKEVENTS ne)
{
    l95_netreg reg;

    if (l95_ws2.WSAEnumNetworkEvents)
        return l95_ws2.WSAEnumNetworkEvents(s, ev, ne);
    long events;

    if (!ne) {
        WSASetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }
    memset(ne, 0, sizeof(*ne));
    if (!l95_netregs_find(s, &reg)) {
        WSASetLastError(WSAEINVAL);
        return SOCKET_ERROR;
    }
    events = l95_net_events(s, reg.mask);
    ne->lNetworkEvents = events;
    if (ev)
        ResetEvent(ev); /* WSAEnumNetworkEvents resets the passed event */
    return 0;
}

DWORD WSAAPI l95_WSAWaitForMultipleEvents(DWORD count, const HANDLE* events, BOOL wait_all,
                                          DWORD timeout, BOOL alertable)
{
    DWORD start = GetTickCount();

    if (l95_ws2.WSAWaitForMultipleEvents)
        return l95_ws2.WSAWaitForMultipleEvents(count, events, wait_all, timeout, alertable);
    BOOL any_reg = FALSE;
    int i;

    (void)alertable;
    if (count == 0 || !events) {
        WSASetLastError(WSAEINVAL);
        return WSA_WAIT_FAILED;
    }

    for (;;) {
        BOOL all = TRUE;
        any_reg = FALSE;
        /* look for a signalled event handle (also covers non-socket events) */
        for (i = 0; i < (int)count; i++) {
            if (WaitForSingleObject(events[i], 0) == WAIT_OBJECT_0) {
                if (!wait_all)
                    return WSA_WAIT_EVENT_0 + (DWORD)i;
            } else {
                all = FALSE;
                if (wait_all)
                    break;
            }
        }
        if (wait_all && all)
            return WSA_WAIT_EVENT_0;

        /* poll all registered sockets and signal the event of any that is ready */
        {
            l95_netreg snapshot[L95_NETREGS];
            int n = 0, j;
            l95_netregs_acquire();
            for (j = 0; j < L95_NETREGS; j++) {
                if (l95_netregs[j].sock != INVALID_SOCKET) {
                    snapshot[n++] = l95_netregs[j];
                    any_reg = TRUE;
                }
            }
            l95_netregs_release();

            for (j = 0; j < n; j++) {
                long ev = l95_net_events(snapshot[j].sock, snapshot[j].mask);
                if (ev && snapshot[j].event)
                    SetEvent(snapshot[j].event);
            }
        }

        if (timeout != INFINITE && (GetTickCount() - start) >= timeout)
            return WSA_WAIT_TIMEOUT;
        if (!any_reg && count > 0) {
            /* pure handle wait with no socket registrations: block properly */
            DWORD r = WaitForMultipleObjects(count, events, wait_all, timeout);
            if (r == WAIT_TIMEOUT)
                return WSA_WAIT_TIMEOUT;
            if (r == WAIT_FAILED) {
                WSASetLastError(GetLastError());
                return WSA_WAIT_FAILED;
            }
            return r;
        }
        Sleep(1);
    }
}

/* ---- getaddrinfo / freeaddrinfo / getnameinfo / inet_pton / inet_ntop ----
 *
 * Windows 95's ws2_32.dll (the WinSock 2 update) does not export any of
 * these.  They are implemented here on top of the selected backend:
 *   - numeric IPv4/IPv6 literals are parsed locally (inet_pton),
 *   - host names go through the DLL's own getaddrinfo when it has one
 *     (NT/XP/Wine; not Win95), then through ws2ip6ns.dll (the MSR IPv6
 *     package's name-resolution helper) when installed, then through
 *     gethostbyname() (IPv4 only).
 */

static int l95_inet_pton4(char const* src, unsigned char* dst);
static int l95_inet_pton6(char const* src, unsigned char* dst);

static int l95_inet_pton4(char const* src, unsigned char* dst)
{
    unsigned char tmp[4];
    unsigned char* tp = tmp;
    int saw_digit = 0;
    int octets = 0;
    int ch;

    *tp = 0;
    while ((ch = (unsigned char)*src++) != '\0') {
        if (ch >= '0' && ch <= '9') {
            unsigned int value = (unsigned int)(*tp) * 10 + (unsigned int)(ch - '0');

            if (saw_digit && *tp == 0)
                return 0;
            if (value > 255)
                return 0;
            *tp = (unsigned char)value;
            if (!saw_digit) {
                if (++octets > 4)
                    return 0;
                saw_digit = 1;
            }
        } else if (ch == '.' && saw_digit) {
            if (octets == 4)
                return 0;
            *++tp = 0;
            saw_digit = 0;
        } else {
            return 0;
        }
    }
    if (octets < 4)
        return 0;
    memcpy(dst, tmp, 4);
    return 1;
}

static int l95_xdigit_value(int ch)
{
    if (ch >= '0' && ch <= '9')
        return ch - '0';
    if (ch >= 'a' && ch <= 'f')
        return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F')
        return ch - 'A' + 10;
    return -1;
}

static int l95_inet_pton6(char const* src, unsigned char* dst)
{
    unsigned char tmp[16];
    unsigned char* tp = tmp;
    unsigned char* endp = tmp + 16;
    unsigned char* colonp = NULL;
    char const* curtok = src;
    int seen_xdigits = 0;
    unsigned int val = 0;
    int ch;

    memset(tmp, 0, sizeof(tmp));

    /* Leading '::' needs some special handling. */
    if (*src == ':') {
        ++src;
        if (*src != ':')
            return 0;
    }

    while ((ch = (unsigned char)*src++) != '\0') {
        int digit = l95_xdigit_value(ch);

        if (digit >= 0) {
            val = (val << 4) | (unsigned int)digit;
            if (++seen_xdigits > 4)
                return 0;
            continue;
        }
        if (ch == ':') {
            curtok = src;
            if (!seen_xdigits) {
                if (colonp)
                    return 0;
                colonp = tp;
                continue;
            } else if (*src == '\0') {
                return 0;
            }
            if (tp + 2 > endp)
                return 0;
            *tp++ = (unsigned char)(val >> 8);
            *tp++ = (unsigned char)val;
            seen_xdigits = 0;
            val = 0;
            continue;
        }
        if (ch == '.' && tp + 4 <= endp && l95_inet_pton4(curtok, tp) == 1) {
            tp += 4;
            seen_xdigits = 0;
            break; /* l95_inet_pton4() saw the terminating NUL */
        }
        return 0;
    }

    if (seen_xdigits) {
        if (tp + 2 > endp)
            return 0;
        *tp++ = (unsigned char)(val >> 8);
        *tp++ = (unsigned char)val;
    }
    if (colonp) {
        int count = (int)(tp - colonp);

        if (tp == endp)
            return 0;
        /* Shift the tail right by hand (memmove is avoided for overlap). */
        while (count > 0) {
            --count;
            endp[-1] = colonp[count];
            --endp;
        }
        memset(colonp, 0, (size_t)(endp - colonp));
        tp = endp;
    }
    if (tp != endp)
        return 0;
    memcpy(dst, tmp, 16);
    return 1;
}

static char const* l95_inet_ntop4(unsigned char const* src, char* dst, size_t size)
{
    char tmp[16];
    int length = sprintf(tmp, "%u.%u.%u.%u", src[0], src[1], src[2], src[3]);

    if (length < 0 || (size_t)length + 1 > size)
        return NULL;
    memcpy(dst, tmp, (size_t)length + 1);
    return dst;
}

static char const* l95_inet_ntop6(unsigned char const* src, char* dst, size_t size)
{
    char tmp[46];
    unsigned int words[8];
    int best_base = -1, best_length = 0;
    int cur_base = -1, cur_length = 0;
    int i;
    char* tp = tmp;

    for (i = 0; i < 8; ++i)
        words[i] = ((unsigned int)src[i * 2] << 8) | (unsigned int)src[i * 2 + 1];

    /* IPv4-mapped addresses are conventionally shown as ::ffff:a.b.c.d (RFC 5952, section 5). */
    if (words[0] == 0 && words[1] == 0 && words[2] == 0 && words[3] == 0 && words[4] == 0 && words[5] == 0xffff) {
        int length = sprintf(tmp, "::ffff:%u.%u.%u.%u", src[12], src[13], src[14], src[15]);
        if (length < 0 || (size_t)length + 1 > size)
            return NULL;
        memcpy(dst, tmp, (size_t)length + 1);
        return dst;
    }

    for (i = 0; i < 8; ++i) {
        if (words[i] == 0) {
            if (cur_base == -1) {
                cur_base = i;
                cur_length = 1;
            } else {
                ++cur_length;
            }
        } else {
            if (cur_base != -1) {
                if (best_base == -1 || cur_length > best_length) {
                    best_base = cur_base;
                    best_length = cur_length;
                }
                cur_base = -1;
            }
        }
    }
    if (cur_base != -1 && (best_base == -1 || cur_length > best_length)) {
        best_base = cur_base;
        best_length = cur_length;
    }
    if (best_length < 2)
        best_base = -1;

    for (i = 0; i < 8; ++i) {
        if (best_base != -1 && i >= best_base && i < best_base + best_length) {
            if (i == best_base)
                *tp++ = ':';
            continue;
        }
        if (i != 0)
            *tp++ = ':';
        tp += sprintf(tp, "%x", words[i]);
    }
    if (best_base != -1 && best_base + best_length == 8)
        *tp++ = ':';
    *tp = '\0';

    if ((size_t)(tp - tmp) + 1 > size)
        return NULL;
    memcpy(dst, tmp, (size_t)(tp - tmp) + 1);
    return dst;
}

static int WSAAPI l95_inet_pton(int family, const char* src, void* dst)
{
    if (!src || !dst)
        return 0;
    if (family == AF_INET)
        return l95_inet_pton4(src, (unsigned char*)dst);
    if (family == AF_INET6)
        return l95_inet_pton6(src, (unsigned char*)dst);
    return -1;
}

static char const* WSAAPI l95_inet_ntop(int family, void const* src, char* dst, size_t size)
{
    if (!src || !dst)
        return NULL;
    if (family == AF_INET)
        return l95_inet_ntop4((unsigned char const*)src, dst, size);
    if (family == AF_INET6)
        return l95_inet_ntop6((unsigned char const*)src, dst, size);
    return NULL;
}

void WSAAPI l95_freeaddrinfo(struct addrinfo* ai);

static unsigned short l95_parse_port(const char* service, const char* proto, int* ok)
{
    unsigned long v;
    char* end;
    struct servent* se;

    *ok = 1;
    if (!service)
        return 0;
    v = strtoul(service, &end, 10);
    if (*service && *end == '\0' && v <= 65535)
        return l95_htons((unsigned short)v);
    se = l95_getservbyname(service, proto);
    if (!se) {
        *ok = 0;
        return 0;
    }
    return (unsigned short)se->s_port;
}

struct l95_gai_list {
    struct addrinfo* head;
    struct addrinfo* tail;
};

static int l95_gai_append(struct l95_gai_list* list, int family, int socktype, int protocol,
                          void const* address, unsigned short port, unsigned int scope_id)
{
    struct addrinfo* ai;
    struct sockaddr* sa;
    size_t salen;

    if (family == AF_INET6) {
        struct sockaddr_in6* sin6 = (struct sockaddr_in6*)calloc(1, sizeof(*sin6));
        if (!sin6)
            return 0;
        sin6->sin6_family = AF_INET6;
        sin6->sin6_port = port;
        memcpy(&sin6->sin6_addr, address, 16);
        sin6->sin6_scope_id = scope_id;
        sa = (struct sockaddr*)sin6;
        salen = sizeof(*sin6);
    } else {
        struct sockaddr_in* sin = (struct sockaddr_in*)calloc(1, sizeof(*sin));
        if (!sin)
            return 0;
        sin->sin_family = AF_INET;
        sin->sin_port = port;
        memcpy(&sin->sin_addr, address, 4);
        sa = (struct sockaddr*)sin;
        salen = sizeof(*sin);
    }
    ai = (struct addrinfo*)calloc(1, sizeof(*ai));
    if (!ai) {
        free(sa);
        return 0;
    }
    ai->ai_family = family;
    ai->ai_socktype = socktype;
    ai->ai_protocol = protocol;
    ai->ai_addrlen = salen;
    ai->ai_addr = sa;
    if (list->tail)
        list->tail->ai_next = ai;
    else
        list->head = ai;
    list->tail = ai;
    return 1;
}

static void l95_gai_discard(struct l95_gai_list* list)
{
    if (list->head)
        l95_freeaddrinfo(list->head);
    list->head = NULL;
    list->tail = NULL;
}

/* Deep-copy an addrinfo list into memory owned by this shim, so that
 * l95_freeaddrinfo() can always release it with free(). */
static int l95_gai_copy(struct addrinfo const* src, struct addrinfo** out)
{
    struct addrinfo* head = NULL;
    struct addrinfo** tail = &head;

    for (; src; src = src->ai_next) {
        struct addrinfo* ai = (struct addrinfo*)calloc(1, sizeof(*ai));
        if (!ai)
            goto fail;
        ai->ai_flags = src->ai_flags;
        ai->ai_family = src->ai_family;
        ai->ai_socktype = src->ai_socktype;
        ai->ai_protocol = src->ai_protocol;
        ai->ai_addrlen = src->ai_addrlen;
        if (src->ai_addr && src->ai_addrlen) {
            ai->ai_addr = (struct sockaddr*)malloc(src->ai_addrlen);
            if (!ai->ai_addr) {
                free(ai);
                goto fail;
            }
            memcpy(ai->ai_addr, src->ai_addr, src->ai_addrlen);
        }
        if (src->ai_canonname) {
            size_t length = strlen(src->ai_canonname) + 1;
            ai->ai_canonname = (char*)malloc(length);
            if (!ai->ai_canonname) {
                free(ai->ai_addr);
                free(ai);
                goto fail;
            }
            memcpy(ai->ai_canonname, src->ai_canonname, length);
        }
        *tail = ai;
        tail = &ai->ai_next;
    }
    *out = head;
    return 1;

fail:
    if (head)
        l95_freeaddrinfo(head);
    return 0;
}

static HMODULE l95_ns_module;
static int l95_ns_tried;

/* ws2ip6ns.dll - the MSR IPv6 Win95 package's name-resolution helper
 * (getaddrinfo/getnameinfo for Win95's ws2_32.dll, which has none). */
static HMODULE l95_name_service_module(void)
{
    if (!l95_ns_tried) {
        l95_ns_tried = 1;
        if (l95_active_module() && l95_is_ws2())
            l95_ns_module = LoadLibraryA("ws2ip6ns.dll");
    }
    return l95_ns_module;
}

/* Returns 1 when *out was filled (owned by this shim), -1 on allocation
 * failure, 0 when no helper is installed or the lookup failed. */
static int l95_gai_via_helper(char const* node, char const* service, struct addrinfo const* hints, struct addrinfo** out)
{
    struct addrinfo* theirs = NULL;
    int rc;

    if (l95_ws2.getaddrinfo) {
        /* NT/XP/Wine: ws2_32.dll has its own getaddrinfo. Win95's does not. */
        rc = l95_ws2.getaddrinfo(node, service, hints, &theirs);
        if (rc == 0 && theirs) {
            int ok = l95_gai_copy(theirs, out);
            if (l95_ws2.freeaddrinfo)
                l95_ws2.freeaddrinfo(theirs);
            return ok ? 1 : -1;
        }
    }

    {
        HMODULE ns = l95_name_service_module();
        int (WSAAPI* helper_getaddrinfo)(char const*, char const*, struct addrinfo const*, struct addrinfo**);
        void (WSAAPI* helper_freeaddrinfo)(struct addrinfo*);

        if (!ns)
            return 0;
        *(FARPROC*)&helper_getaddrinfo = GetProcAddress(ns, "getaddrinfo");
        if (!helper_getaddrinfo)
            return 0;
        rc = helper_getaddrinfo(node, service, hints, &theirs);
        if (rc != 0 || !theirs)
            return 0;
        {
            int ok = l95_gai_copy(theirs, out);
            *(FARPROC*)&helper_freeaddrinfo = GetProcAddress(ns, "freeaddrinfo");
            if (helper_freeaddrinfo)
                helper_freeaddrinfo(theirs);
            return ok ? 1 : -1;
        }
    }
}

int WSAAPI l95_getaddrinfo(const char* node, const char* service, const struct addrinfo* hints, struct addrinfo** res)
{
    struct addrinfo h;
    struct l95_gai_list list = { NULL, NULL };
    int socktype, protocol;
    char const* proto_name;
    unsigned short port;
    int port_ok = 1;
    int family;
    char host_buffer[256];
    char literal[256];
    char const* host = node;
    unsigned char address6[16];
    unsigned char address4[4];
    unsigned int scope_id = 0;
    int numeric_family = 0;

    if (!res)
        return WSAEINVAL;
    *res = NULL;

    memset(&h, 0, sizeof(h));
    if (hints)
        h = *hints;
    family = h.ai_family ? h.ai_family : AF_UNSPEC;
    if (family != AF_UNSPEC && family != AF_INET && family != AF_INET6)
        return EAI_FAMILY;
    if (!node && !service)
        return EAI_NONAME;

    socktype = h.ai_socktype ? h.ai_socktype : SOCK_STREAM;
    protocol = h.ai_protocol ? h.ai_protocol : (socktype == SOCK_DGRAM ? IPPROTO_UDP : IPPROTO_TCP);
    proto_name = (socktype == SOCK_DGRAM) ? "udp" : "tcp";

    port = l95_parse_port(service, proto_name, &port_ok);
    if (!port_ok)
        return EAI_SERVICE;

    if (host) {
        size_t length = strlen(host);
        if (length >= 2 && host[0] == '[' && host[length - 1] == ']' && length - 2 < sizeof(host_buffer)) {
            memcpy(host_buffer, host + 1, length - 2);
            host_buffer[length - 2] = '\0';
            host = host_buffer;
        }
    }

    if (host) {
        /* Numeric literals (with an optional %scope suffix) are parsed here;
         * Win95's ws2_32.dll has no inet_pton. */
        size_t length = strlen(host);

        if (length < sizeof(literal)) {
            char* percent;

            memcpy(literal, host, length + 1);
            percent = strchr(literal, '%');
            if (percent) {
                *percent = '\0';
                if (percent[1] >= '0' && percent[1] <= '9')
                    scope_id = (unsigned int)strtoul(percent + 1, NULL, 10);
            }
            if (l95_inet_pton6(literal, address6) == 1)
                numeric_family = AF_INET6;
            else if (l95_inet_pton4(literal, address4) == 1)
                numeric_family = AF_INET;
        }
    }

    if (host && numeric_family != 0) {
        if (family != AF_UNSPEC && family != numeric_family)
            return EAI_NONAME;
        if (!l95_gai_append(&list, numeric_family, socktype, protocol,
                            numeric_family == AF_INET6 ? (void const*)address6 : (void const*)address4, port, scope_id)) {
            l95_gai_discard(&list);
            return EAI_MEMORY;
        }
        *res = list.head;
        return 0;
    }

    if (host) {
        struct hostent* he;

        if (h.ai_flags & AI_NUMERICHOST)
            return EAI_NONAME;

        if (family == AF_UNSPEC || family == AF_INET6) {
            struct addrinfo helper_hints = h;
            struct addrinfo* helper_result = NULL;
            int helper_rc;

            helper_hints.ai_family = family;
            helper_hints.ai_socktype = socktype;
            helper_hints.ai_protocol = protocol;
            helper_rc = l95_gai_via_helper(host, service, &helper_hints, &helper_result);
            if (helper_rc < 0)
                return EAI_MEMORY;
            if (helper_rc > 0) {
                *res = helper_result;
                return 0;
            }
        }

        he = l95_gethostbyname(host);
        if (he && he->h_addrtype == AF_INET && he->h_length == 4 && (family == AF_INET || family == AF_UNSPEC)) {
            int i;

            for (i = 0; he->h_addr_list[i]; ++i) {
                if (!l95_gai_append(&list, AF_INET, socktype, protocol, he->h_addr_list[i], port, 0)) {
                    l95_gai_discard(&list);
                    return EAI_MEMORY;
                }
            }
        }
        if (!list.head)
            return EAI_NONAME;
        *res = list.head;
        return 0;
    }

    /* No node name: wildcard (AI_PASSIVE) or loopback. */
    if (family == AF_INET || family == AF_UNSPEC) {
        static unsigned char const any4[4] = { 0, 0, 0, 0 };
        static unsigned char const loop4[4] = { 127, 0, 0, 1 };
        if (!l95_gai_append(&list, AF_INET, socktype, protocol,
                            (h.ai_flags & AI_PASSIVE) ? (void const*)any4 : (void const*)loop4, port, 0)) {
            l95_gai_discard(&list);
            return EAI_MEMORY;
        }
    }
    if (family == AF_INET6 || family == AF_UNSPEC) {
        static unsigned char const any6[16] = { 0 };
        static unsigned char const loop6[16] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1 };
        if (!l95_gai_append(&list, AF_INET6, socktype, protocol,
                            (h.ai_flags & AI_PASSIVE) ? (void const*)any6 : (void const*)loop6, port, 0)) {
            l95_gai_discard(&list);
            return EAI_MEMORY;
        }
    }
    *res = list.head;
    return 0;
}

void WSAAPI l95_freeaddrinfo(struct addrinfo* ai)
{
    while (ai) {
        struct addrinfo* next = ai->ai_next;
        free(ai->ai_addr);
        free(ai->ai_canonname);
        free(ai);
        ai = next;
    }
}

int WSAAPI l95_getnameinfo(const struct sockaddr* sa, int salen, char* host, DWORD hostlen,
                           char* serv, DWORD servlen, int flags)
{
    unsigned short port;
    char num[64];

    if (!sa)
        return EAI_FAMILY;

    if (sa->sa_family == AF_INET6) {
        /* Win95's ws2_32.dll has no getnameinfo; ws2ip6ns.dll (MSR IPv6 package) provides one
         * (PTR lookups, numeric formatting, service names). Prefer it when installed. */
        HMODULE ns = l95_name_service_module();
        int (WSAAPI* helper_getnameinfo)(const struct sockaddr*, int, char*, DWORD, char*, DWORD, int);

        if (ns) {
            *(FARPROC*)&helper_getnameinfo = GetProcAddress(ns, "getnameinfo");
            if (helper_getnameinfo && helper_getnameinfo(sa, salen, host, hostlen, serv, servlen, flags) == 0)
                return 0;
        }
    }

    if (sa->sa_family == AF_INET) {
        const struct sockaddr_in* sin = (const struct sockaddr_in*)sa;
        port = l95_ntohs(sin->sin_port);
        if (host && hostlen > 0) {
            char const* name = NULL;
            if (!(flags & NI_NUMERICHOST)) {
                struct hostent* he = l95_gethostbyaddr((const char*)&sin->sin_addr, 4, AF_INET);
                if (he && he->h_name)
                    name = he->h_name;
            }
            if (!name) {
                name = l95_inet_ntop4((unsigned char const*)&sin->sin_addr, num, sizeof(num));
                if (!name)
                    return EAI_FAIL;
            }
            if (strlen(name) + 1 > hostlen)
                return EAI_OVERFLOW;
            strcpy(host, name);
        }
    } else if (sa->sa_family == AF_INET6) {
        const struct sockaddr_in6* sin6 = (const struct sockaddr_in6*)sa;
        port = l95_ntohs(sin6->sin6_port);
        if (host && hostlen > 0) {
            char const* name = NULL;

            if (!(flags & NI_NUMERICHOST) && l95_ws2.getnameinfo) {
                /* NT/XP/Wine only: Win95's ws2_32.dll has no getnameinfo. */
                if (l95_ws2.getnameinfo(sa, salen, host, hostlen, NULL, 0, flags) == 0)
                    name = host;
            }
            if (!name) {
                name = l95_inet_ntop6((unsigned char const*)&sin6->sin6_addr, num, sizeof(num));
                if (!name)
                    return EAI_FAIL;
                if (strlen(name) + 1 > hostlen)
                    return EAI_OVERFLOW;
                strcpy(host, name);
            }
        }
    } else {
        return EAI_FAMILY;
    }

    if (serv && servlen > 0) {
        char const* name = NULL;
        if (!(flags & NI_NUMERICSERV)) {
            struct servent* se = l95_getservbyport((int)port, NULL);
            if (se && se->s_name)
                name = se->s_name;
        }
        if (!name) {
            sprintf(num, "%u", (unsigned)port);
            name = num;
        }
        if (strlen(name) + 1 > servlen)
            return EAI_OVERFLOW;
        strcpy(serv, name);
    }
    return 0;
}

/* ---- Wspiapi* / gai_strerrorA ----------------------------------------- */
/* OpenSSL's bio_addr.c is compiled for pre-XP targets and calls the
 * WspiapiGetAddrInfo compat helpers (normally in ws2_32.dll). */
int WINAPI l95_WspiapiGetAddrInfo(const char* node, const char* service,
                                  const struct addrinfo* hints, struct addrinfo** res)
    __asm__("_WspiapiGetAddrInfo@16");
int WINAPI l95_WspiapiGetAddrInfo(const char* node, const char* service,
                                  const struct addrinfo* hints, struct addrinfo** res)
{
    return l95_getaddrinfo(node, service, hints, res);
}

void WINAPI l95_WspiapiFreeAddrInfo(struct addrinfo* ai) __asm__("_WspiapiFreeAddrInfo@4");
void WINAPI l95_WspiapiFreeAddrInfo(struct addrinfo* ai)
{
    l95_freeaddrinfo(ai);
}

int WINAPI l95_WspiapiGetNameInfo(const struct sockaddr* sa, int salen, char* host, DWORD hostlen,
                                  char* serv, DWORD servlen, int flags)
    __asm__("_WspiapiGetNameInfo@28");
int WINAPI l95_WspiapiGetNameInfo(const struct sockaddr* sa, int salen, char* host, DWORD hostlen,
                                  char* serv, DWORD servlen, int flags)
{
    return l95_getnameinfo(sa, salen, host, hostlen, serv, servlen, flags);
}

char* l95_gai_strerrorA(int ecode) __asm__("_gai_strerrorA");
char* l95_gai_strerrorA(int ecode)
{
    switch (ecode) {
    case 0: return "Success";
    case EAI_AGAIN: return "Temporary failure in name resolution";
    case EAI_BADFLAGS: return "Bad value for ai_flags";
    case EAI_FAIL: return "Non-recoverable failure in name resolution";
    case EAI_FAMILY: return "ai_family not supported";
    case EAI_MEMORY: return "Memory allocation failure";
    case EAI_NONAME: return "Name or service not known";
    case EAI_SERVICE: return "Servname not supported for ai_socktype";
    case EAI_SOCKTYPE: return "ai_socktype not supported";
    case 11004: return "No address associated with hostname";
    default: return "Unknown error";
    }
}

/* ---- dllimport pointers ------------------------------------------------ */
int (WSAAPI* const l95_imp_WSAStartup)(WORD, LPWSADATA) __asm__("__imp__WSAStartup@8") = l95_WSAStartup;
int (WSAAPI* const l95_imp_WSACleanup)(void) __asm__("__imp__WSACleanup@0") = l95_WSACleanup;
int (WSAAPI* const l95_imp_WSAGetLastError)(void) __asm__("__imp__WSAGetLastError@0") = l95_WSAGetLastError;
void (WSAAPI* const l95_imp_WSASetLastError)(int) __asm__("__imp__WSASetLastError@4") = l95_WSASetLastError;
SOCKET (WSAAPI* const l95_imp_socket)(int, int, int) __asm__("__imp__socket@12") = l95_socket;
int (WSAAPI* const l95_imp_bind)(SOCKET, const struct sockaddr*, int) __asm__("__imp__bind@12") = l95_bind;
int (WSAAPI* const l95_imp_connect)(SOCKET, const struct sockaddr*, int) __asm__("__imp__connect@12") = l95_connect;
int (WSAAPI* const l95_imp_listen)(SOCKET, int) __asm__("__imp__listen@8") = l95_listen;
SOCKET (WSAAPI* const l95_imp_accept)(SOCKET, struct sockaddr*, int*) __asm__("__imp__accept@12") = l95_accept;
int (WSAAPI* const l95_imp_closesocket)(SOCKET) __asm__("__imp__closesocket@4") = l95_closesocket;
int (WSAAPI* const l95_imp_getsockname)(SOCKET, struct sockaddr*, int*) __asm__("__imp__getsockname@12") = l95_getsockname;
int (WSAAPI* const l95_imp_getpeername)(SOCKET, struct sockaddr*, int*) __asm__("__imp__getpeername@12") = l95_getpeername;
int (WSAAPI* const l95_imp_setsockopt)(SOCKET, int, int, const char*, int) __asm__("__imp__setsockopt@20") = l95_setsockopt;
int (WSAAPI* const l95_imp_getsockopt)(SOCKET, int, int, char*, int*) __asm__("__imp__getsockopt@20") = l95_getsockopt;
int (WSAAPI* const l95_imp_ioctlsocket)(SOCKET, long, u_long*) __asm__("__imp__ioctlsocket@12") = l95_ioctlsocket;
int (WSAAPI* const l95_imp_recv)(SOCKET, char*, int, int) __asm__("__imp__recv@16") = l95_recv;
int (WSAAPI* const l95_imp_recvfrom)(SOCKET, char*, int, int, struct sockaddr*, int*) __asm__("__imp__recvfrom@24") = l95_recvfrom;
int (WSAAPI* const l95_imp_send)(SOCKET, const char*, int, int) __asm__("__imp__send@16") = l95_send;
int (WSAAPI* const l95_imp_sendto)(SOCKET, const char*, int, int, const struct sockaddr*, int) __asm__("__imp__sendto@24") = l95_sendto;
int (WSAAPI* const l95_imp_shutdown)(SOCKET, int) __asm__("__imp__shutdown@8") = l95_shutdown;
int (WSAAPI* const l95_imp_select)(int, fd_set*, fd_set*, fd_set*, const struct timeval*) __asm__("__imp__select@20") = l95_select;
struct hostent* (WSAAPI* const l95_imp_gethostbyname)(const char*) __asm__("__imp__gethostbyname@4") = l95_gethostbyname;
struct hostent* (WSAAPI* const l95_imp_gethostbyaddr)(const char*, int, int) __asm__("__imp__gethostbyaddr@12") = l95_gethostbyaddr;
int (WSAAPI* const l95_imp_gethostname)(char*, int) __asm__("__imp__gethostname@8") = l95_gethostname;
struct servent* (WSAAPI* const l95_imp_getservbyname)(const char*, const char*) __asm__("__imp__getservbyname@8") = l95_getservbyname;
struct servent* (WSAAPI* const l95_imp_getservbyport)(int, const char*) __asm__("__imp__getservbyport@8") = l95_getservbyport;
unsigned long (WSAAPI* const l95_imp_inet_addr)(const char*) __asm__("__imp__inet_addr@4") = l95_inet_addr;
char* (WSAAPI* const l95_imp_inet_ntoa)(struct in_addr) __asm__("__imp__inet_ntoa@4") = l95_inet_ntoa;
u_long (WSAAPI* const l95_imp_ntohl)(u_long) __asm__("__imp__ntohl@4") = l95_ntohl;
unsigned long (WSAAPI* const l95_imp_htonl)(unsigned long) __asm__("__imp__htonl@4") = l95_htonl;
unsigned short (WSAAPI* const l95_imp_htons)(unsigned short) __asm__("__imp__htons@4") = l95_htons;
unsigned short (WSAAPI* const l95_imp_ntohs)(unsigned short) __asm__("__imp__ntohs@4") = l95_ntohs;
int (WSAAPI* const l95_imp___WSAFDIsSet)(SOCKET, fd_set*) __asm__("__imp____WSAFDIsSet@8") = l95___WSAFDIsSet;
SOCKET (WSAAPI* const l95_imp_WSASocketW)(int, int, int, LPWSAPROTOCOL_INFOW, GROUP, DWORD) __asm__("__imp__WSASocketW@24") = l95_WSASocketW;
SOCKET (WSAAPI* const l95_imp_WSASocketA)(int, int, int, LPWSAPROTOCOL_INFOA, GROUP, DWORD) __asm__("__imp__WSASocketA@24") = l95_WSASocketA;
int (WSAAPI* const l95_imp_WSADuplicateSocketW)(SOCKET, DWORD, LPWSAPROTOCOL_INFOW) __asm__("__imp__WSADuplicateSocketW@12") = l95_WSADuplicateSocketW;
int (WSAAPI* const l95_imp_WSARecv)(SOCKET, LPWSABUF, DWORD, LPDWORD, LPDWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE) __asm__("__imp__WSARecv@28") = l95_WSARecv;
int (WSAAPI* const l95_imp_WSASend)(SOCKET, LPWSABUF, DWORD, LPDWORD, DWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE) __asm__("__imp__WSASend@28") = l95_WSASend;
int (WSAAPI* const l95_imp_WSAIoctl)(SOCKET, DWORD, LPVOID, DWORD, LPVOID, DWORD, LPDWORD, LPWSAOVERLAPPED, LPWSAOVERLAPPED_COMPLETION_ROUTINE) __asm__("__imp__WSAIoctl@36") = l95_WSAIoctl;
HANDLE (WSAAPI* const l95_imp_WSACreateEvent)(void) __asm__("__imp__WSACreateEvent@0") = l95_WSACreateEvent;
BOOL (WSAAPI* const l95_imp_WSACloseEvent)(HANDLE) __asm__("__imp__WSACloseEvent@4") = l95_WSACloseEvent;
BOOL (WSAAPI* const l95_imp_WSASetEvent)(HANDLE) __asm__("__imp__WSASetEvent@4") = l95_WSASetEvent;
BOOL (WSAAPI* const l95_imp_WSAResetEvent)(HANDLE) __asm__("__imp__WSAResetEvent@4") = l95_WSAResetEvent;
int (WSAAPI* const l95_imp_WSAEventSelect)(SOCKET, HANDLE, long) __asm__("__imp__WSAEventSelect@12") = l95_WSAEventSelect;
int (WSAAPI* const l95_imp_WSAEnumNetworkEvents)(SOCKET, HANDLE, LPWSANETWORKEVENTS) __asm__("__imp__WSAEnumNetworkEvents@12") = l95_WSAEnumNetworkEvents;
DWORD (WSAAPI* const l95_imp_WSAWaitForMultipleEvents)(DWORD, const HANDLE*, BOOL, DWORD, BOOL) __asm__("__imp__WSAWaitForMultipleEvents@20") = l95_WSAWaitForMultipleEvents;
int (WSAAPI* const l95_imp_getaddrinfo)(const char*, const char*, const struct addrinfo*, struct addrinfo**) __asm__("__imp__getaddrinfo@16") = l95_getaddrinfo;
void (WSAAPI* const l95_imp_freeaddrinfo)(struct addrinfo*) __asm__("__imp__freeaddrinfo@4") = l95_freeaddrinfo;
int (WSAAPI* const l95_imp_getnameinfo)(const struct sockaddr*, int, char*, DWORD, char*, DWORD, int) __asm__("__imp__getnameinfo@28") = l95_getnameinfo;
int (WSAAPI* const l95_imp_inet_pton)(int, const char*, void*) __asm__("__imp__inet_pton@12") = l95_inet_pton;
char const* (WSAAPI* const l95_imp_inet_ntop)(int, void const*, char*, size_t) __asm__("__imp__inet_ntop@16") = l95_inet_ntop;

