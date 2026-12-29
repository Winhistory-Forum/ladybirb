/*
 * win95extra.c - additional Windows 95 OSR2 shims for the GUI/core links.
 *
 *  kernel32: GetNativeSystemInfo, GetFileSizeEx, GetFileAttributesExW,
 *            GetThreadGroupAffinity, RegisterWaitForSingleObject/UnregisterWait
 *            (libxml2 thread-exit hooks)
 *  advapi32: CryptAcquireContextW / CryptSignHashW (W -> A) and
 *            CryptEnumProvidersW (not in Win95 advapi32)
 *  ole32:    CoInitializeEx -> CoInitialize (Win95 has no DCOM95)
 *  crypt32:  cert store APIs (absent on stock Win95; curl's OpenSSL backend
 *            probes the Windows store, so fail cleanly and let it use the
 *            bundled CA file)
 *  avrt:     AvSetMmThreadCharacteristicsW / AvRevert... (Vista MMCSS; no-op)
 *  msvcrt40: freopen_s (curl uses it; msvcrt40 only has freopen)
 */
#include <windows.h>
#include <wincrypt.h>
#include <objbase.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#define L95_STDCALL __attribute__((stdcall))
#define L95_WINAPI __attribute__((stdcall))

/* ======================================================================== */
/* kernel32                                                                 */
/* ======================================================================== */

/* --- GetNativeSystemInfo (Win2000+) ------------------------------------- */
L95_STDCALL void l95_GetNativeSystemInfo(LPSYSTEM_INFO info)
{
    if (info)
        GetSystemInfo(info);
}

/* --- GetFileSizeEx (Win2000+) ------------------------------------------- */
L95_STDCALL BOOL l95_GetFileSizeEx(HANDLE file, PLARGE_INTEGER size)
{
    DWORD high = 0;
    DWORD low;

    SetLastError(NO_ERROR);
    low = GetFileSize(file, &high);
    if (low == INVALID_FILE_SIZE && GetLastError() != NO_ERROR)
        return FALSE;
    if (size) {
        size->LowPart = low;
        size->HighPart = (LONG)high;
    }
    return TRUE;
}

/* --- GetFileAttributesExW (Win98/2000+) --------------------------------- */
/* Win95 has neither ...ExA nor usable ...ExW; FindFirstFileA gives us the
 * same WIN32_FILE_ATTRIBUTE_DATA fields.  Root directories (C:\) which
 * FindFirstFileA cannot enumerate fall back to GetFileAttributesA. */
L95_STDCALL BOOL l95_GetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID info)
{
    char aname[MAX_PATH * 2];
    WIN32_FIND_DATAA fd;
    WIN32_FILE_ATTRIBUTE_DATA* out = (WIN32_FILE_ATTRIBUTE_DATA*)info;
    DWORD attrs;
    HANDLE h;

    (void)level;
    if (!name || !info) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (WideCharToMultiByte(CP_ACP, 0, name, -1, aname, sizeof(aname), NULL, NULL) == 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }

    memset(out, 0, sizeof(*out));
    h = FindFirstFileA(aname, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        FindClose(h);
        out->dwFileAttributes = fd.dwFileAttributes;
        out->ftCreationTime = fd.ftCreationTime;
        out->ftLastAccessTime = fd.ftLastAccessTime;
        out->ftLastWriteTime = fd.ftLastWriteTime;
        out->nFileSizeHigh = fd.nFileSizeHigh;
        out->nFileSizeLow = fd.nFileSizeLow;
        return TRUE;
    }

    attrs = GetFileAttributesA(aname);
    if (attrs == 0xFFFFFFFFu)
        return FALSE; /* preserves FindFirstFileA's last error */
    out->dwFileAttributes = attrs;
    return TRUE;
}

/* --- GetThreadGroupAffinity (Win7) -------------------------------------- */
/* Win95 is uniprocessor (one group, mask 1).  dav1d uses this to count CPUs. */
L95_STDCALL BOOL l95_GetThreadGroupAffinity(HANDLE thread, PGROUP_AFFINITY affinity)
{
    (void)thread;
    if (!affinity) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    memset(affinity, 0, sizeof(*affinity));
    affinity->Mask = 1;
    return TRUE;
}

/* --- RegisterWaitForSingleObject / UnregisterWait ----------------------- */
/* libxml2 registers a wait on a duplicated thread handle so that a thread's
 * global state is freed when the thread exits.  We run a small waiter thread
 * per registration (WaitForMultipleObjects on the target + a cancel event). */
typedef struct l95_regwait {
    HANDLE target;
    HANDLE cancel;
    WAITORTIMERCALLBACK callback;
    PVOID context;
    ULONG timeout;
    volatile LONG refs;
} l95_regwait;

static DWORD L95_WINAPI l95_regwait_thread(LPVOID arg)
{
    l95_regwait* w = (l95_regwait*)arg;
    HANDLE handles[2];
    DWORD r;

    handles[0] = w->target;
    handles[1] = w->cancel;
    r = WaitForMultipleObjects(2, handles, FALSE, w->timeout);

    if (r == WAIT_OBJECT_0) {
        w->callback(w->context, FALSE);
    } else if (r == WAIT_TIMEOUT) {
        w->callback(w->context, TRUE);
    }
    CloseHandle(w->cancel);
    if (InterlockedDecrement(&w->refs) == 0)
        free(w);
    return 0;
}

L95_STDCALL BOOL l95_RegisterWaitForSingleObject(PHANDLE out, HANDLE object,
                                                 WAITORTIMERCALLBACK callback, PVOID context,
                                                 ULONG timeout, ULONG flags)
{
    l95_regwait* w;
    HANDLE thread;

    (void)flags;
    if (!out || !object || !callback) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    w = (l95_regwait*)calloc(1, sizeof(*w));
    if (!w) {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    w->target = object;
    w->callback = callback;
    w->context = context;
    w->timeout = timeout;
    w->cancel = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!w->cancel) {
        free(w);
        return FALSE;
    }
    w->refs = 2; /* one for the returned handle, one for the waiter thread */
    thread = CreateThread(NULL, 0, l95_regwait_thread, w, 0, NULL);
    if (!thread) {
        CloseHandle(w->cancel);
        free(w);
        return FALSE;
    }
    CloseHandle(thread);
    *out = (HANDLE)w;
    return TRUE;
}

L95_STDCALL BOOL l95_UnregisterWait(HANDLE wait)
{
    l95_regwait* w = (l95_regwait*)wait;

    if (!w) {
        SetLastError(ERROR_INVALID_HANDLE);
        return FALSE;
    }
    SetEvent(w->cancel);
    if (InterlockedDecrement(&w->refs) == 0)
        free(w);
    return TRUE;
}

/* ======================================================================== */
/* advapi32 cryptography                                                    */
/* ======================================================================== */

static BOOL l95_wide_to_ansi_opt(LPCWSTR w, char* buf, int cch)
{
    if (!w) {
        buf[0] = 0;
        return TRUE;
    }
    return WideCharToMultiByte(CP_ACP, 0, w, -1, buf, cch, NULL, NULL) != 0;
}

L95_STDCALL BOOL l95_CryptAcquireContextW(HCRYPTPROV* prov, LPCWSTR container,
                                          LPCWSTR provider, DWORD prov_type, DWORD flags)
{
    char acontainer[512];
    char aprovider[512];

    if (!l95_wide_to_ansi_opt(container, acontainer, sizeof(acontainer)) ||
        !l95_wide_to_ansi_opt(provider, aprovider, sizeof(aprovider))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    BOOL ok = CryptAcquireContextA(prov, container ? acontainer : NULL,
                                   provider ? aprovider : NULL, prov_type, flags);
    if (!ok) {
        DWORD first_error = GetLastError();
        DWORD second_error = 0;
        DWORD third_error = 0;
        /* Windows 95's CryptoAPI 1.0 predates CRYPT_VERIFYCONTEXT and CRYPT_SILENT and rejects
         * them (OpenSSL's rand_win.c asks for both, and without them no entropy is seeded and
         * every TLS handshake fails with "Insufficient randomness").  Retry with those flags
         * stripped and the default key container, creating one if needed. */
        DWORD retry_flags = flags & ~(DWORD)(CRYPT_VERIFYCONTEXT | CRYPT_SILENT);
        if (retry_flags != flags) {
            ok = CryptAcquireContextA(prov, container ? acontainer : NULL,
                                      provider ? aprovider : NULL, prov_type, retry_flags);
            if (!ok) {
                second_error = GetLastError();
                ok = CryptAcquireContextA(prov, NULL, provider ? aprovider : NULL,
                                          prov_type, retry_flags | CRYPT_NEWKEYSET);
                if (!ok)
                    third_error = GetLastError();
            }
        }
        fprintf(stderr, "[win95crypt] CryptAcquireContextA(container=%s, provider=%s, type=%lu, flags=%lx) failed err=%lu; stripped err=%lu; newkeyset err=%lu; ok=%d\n",
                container ? acontainer : NULL, provider ? aprovider : NULL, (unsigned long)prov_type, (unsigned long)flags,
                (unsigned long)first_error, (unsigned long)second_error, (unsigned long)third_error, (int)ok);
    }
    return ok;
}

L95_STDCALL BOOL l95_CryptSignHashW(HCRYPTHASH hash, DWORD key_spec, LPCWSTR description,
                                    DWORD flags, BYTE* sig, DWORD* sig_len)
{
    char adescription[512];

    if (!l95_wide_to_ansi_opt(description, adescription, sizeof(adescription))) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    return CryptSignHashA(hash, key_spec, description ? adescription : NULL, flags, sig, sig_len);
}

L95_STDCALL BOOL l95_CryptEnumProvidersW(DWORD index, DWORD* reserved, DWORD flags,
                                         DWORD* prov_type, LPWSTR name, DWORD* name_len)
{
    /* Win95 advapi32 has no CryptEnumProvidersA.  Only OpenSSL's optional CAPI
     * engine uses this; report "not supported". */
    (void)index;
    (void)reserved;
    (void)flags;
    (void)prov_type;
    (void)name;
    (void)name_len;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/* ======================================================================== */
/* ole32                                                                    */
/* ======================================================================== */

/* Win95 ole32 (and DCOM95) only has CoInitialize; there is no apartment
 * threading.  Report success after doing the single-threaded init. */
L95_STDCALL HRESULT l95_CoInitializeEx(LPVOID reserved, DWORD coinit)
{
    (void)reserved;
    (void)coinit;
    return CoInitialize(NULL);
}

/* ======================================================================== */
/* crypt32 (no crypt32.dll on stock Win95)                                  */
/* ======================================================================== */

L95_STDCALL HCERTSTORE l95_CertOpenStore(LPCSTR provider, DWORD encoding, HCRYPTPROV_LEGACY prov,
                                         DWORD flags, const void* para)
{
    (void)provider; (void)encoding; (void)prov; (void)flags; (void)para;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

L95_STDCALL HCERTSTORE l95_CertOpenSystemStoreA(HCRYPTPROV_LEGACY prov, LPCSTR name)
{
    (void)prov; (void)name;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

L95_STDCALL HCERTSTORE l95_CertOpenSystemStoreW(HCRYPTPROV_LEGACY prov, LPCWSTR name)
{
    (void)prov; (void)name;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return NULL;
}

L95_STDCALL BOOL l95_CertCloseStore(HCERTSTORE store, DWORD flags)
{
    (void)store; (void)flags;
    return TRUE;
}

L95_STDCALL PCCERT_CONTEXT l95_CertDuplicateCertificateContext(PCCERT_CONTEXT ctx)
{
    return ctx;
}

L95_STDCALL PCCERT_CONTEXT l95_CertEnumCertificatesInStore(HCERTSTORE store, PCCERT_CONTEXT prev)
{
    (void)store; (void)prev;
    return NULL;
}

L95_STDCALL PCCERT_CONTEXT l95_CertFindCertificateInStore(HCERTSTORE store, DWORD encoding, DWORD flags,
                                                          DWORD find_type, const void* para,
                                                          PCCERT_CONTEXT prev)
{
    (void)store; (void)encoding; (void)flags; (void)find_type; (void)para; (void)prev;
    return NULL;
}

L95_STDCALL BOOL l95_CertFreeCertificateContext(PCCERT_CONTEXT ctx)
{
    (void)ctx;
    return TRUE;
}

L95_STDCALL BOOL l95_CertGetCertificateContextProperty(PCCERT_CONTEXT ctx, DWORD prop, void* data, DWORD* len)
{
    (void)ctx; (void)prop; (void)data;
    if (len)
        *len = 0;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

L95_STDCALL BOOL l95_CertGetEnhancedKeyUsage(PCCERT_CONTEXT ctx, DWORD flags,
                                             PCERT_ENHKEY_USAGE usage, DWORD* len)
{
    (void)ctx; (void)flags; (void)usage;
    if (len)
        *len = 0;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

L95_STDCALL BOOL l95_CertGetIntendedKeyUsage(DWORD encoding, PCERT_INFO info,
                                             BYTE* usage, DWORD usage_len)
{
    (void)encoding; (void)info; (void)usage; (void)usage_len;
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return FALSE;
}

/* ======================================================================== */
/* avrt (Vista MMCSS; only LibMedia's WASAPI backend references it)         */
/* ======================================================================== */

L95_STDCALL HANDLE l95_AvSetMmThreadCharacteristicsW(LPCWSTR task_name, LPDWORD task_index)
{
    (void)task_name;
    if (task_index)
        *task_index = 0;
    return (HANDLE)(DWORD_PTR)1; /* non-NULL so callers treat it as success */
}

L95_STDCALL BOOL l95_AvRevertMmThreadCharacteristics(HANDLE handle)
{
    (void)handle;
    return TRUE;
}

/* ======================================================================== */
/* msvcrt40: freopen_s                                                      */
/* ======================================================================== */

errno_t __cdecl freopen_s(FILE** out, const char* filename, const char* mode, FILE* stream)
{
    FILE* result;

    if (!out || !filename || !mode || !stream)
        return EINVAL;
    errno = 0;
    result = freopen(filename, mode, stream);
    if (!result) {
        *out = NULL;
        return errno ? errno : EINVAL;
    }
    *out = result;
    return 0;
}

errno_t (__cdecl* const l95_imp_freopen_s)(FILE**, const char*, const char*, FILE*) __asm__("__imp__freopen_s") = freopen_s;

/* ======================================================================== */
/* ws2_32: IPv6 address-test macros (inlined by ws2tcpip.h, absent on Win95) */
/* ======================================================================== */

/* ws2tcpip.h declares IN6_IS_ADDR_V4MAPPED both as an extern function and as a
 * __CRT_INLINE (always_inline) helper.  OpenSSL's bss_dgram.o is built at -O0 and
 * emits a real call to it; Win95's WS2_32.DLL has no such export.  Same check as
 * the header inline: ::ffff:a.b.c.d has words[0..4] == 0 and words[5] == 0xffff. */
struct l95_in6_addr {
    unsigned short s6_words[8];
};

int IN6_IS_ADDR_V4MAPPED(const struct l95_in6_addr* a)
{
    return a->s6_words[0] == 0 && a->s6_words[1] == 0 && a->s6_words[2] == 0
        && a->s6_words[3] == 0 && a->s6_words[4] == 0 && a->s6_words[5] == 0xffff;
}

/* ======================================================================== */
/* dllimport pointers                                                       */
/* ======================================================================== */

void (L95_STDCALL* const l95_imp_GetNativeSystemInfo)(LPSYSTEM_INFO) __asm__("__imp__GetNativeSystemInfo@4") = l95_GetNativeSystemInfo;
BOOL (L95_STDCALL* const l95_imp_GetFileSizeEx)(HANDLE, PLARGE_INTEGER) __asm__("__imp__GetFileSizeEx@8") = l95_GetFileSizeEx;
BOOL (L95_STDCALL* const l95_imp_GetFileAttributesExW)(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID) __asm__("__imp__GetFileAttributesExW@12") = l95_GetFileAttributesExW;
BOOL (L95_STDCALL* const l95_imp_GetThreadGroupAffinity)(HANDLE, PGROUP_AFFINITY) __asm__("__imp__GetThreadGroupAffinity@8") = l95_GetThreadGroupAffinity;
BOOL (L95_STDCALL* const l95_imp_RegisterWaitForSingleObject)(PHANDLE, HANDLE, WAITORTIMERCALLBACK, PVOID, ULONG, ULONG) __asm__("__imp__RegisterWaitForSingleObject@24") = l95_RegisterWaitForSingleObject;
BOOL (L95_STDCALL* const l95_imp_UnregisterWait)(HANDLE) __asm__("__imp__UnregisterWait@4") = l95_UnregisterWait;

BOOL (L95_STDCALL* const l95_imp_CryptAcquireContextW)(HCRYPTPROV*, LPCWSTR, LPCWSTR, DWORD, DWORD) __asm__("__imp__CryptAcquireContextW@20") = l95_CryptAcquireContextW;
BOOL (L95_STDCALL* const l95_imp_CryptSignHashW)(HCRYPTHASH, DWORD, LPCWSTR, DWORD, BYTE*, DWORD*) __asm__("__imp__CryptSignHashW@24") = l95_CryptSignHashW;
BOOL (L95_STDCALL* const l95_imp_CryptEnumProvidersW)(DWORD, DWORD*, DWORD, DWORD*, LPWSTR, DWORD*) __asm__("__imp__CryptEnumProvidersW@24") = l95_CryptEnumProvidersW;

HRESULT (L95_STDCALL* const l95_imp_CoInitializeEx)(LPVOID, DWORD) __asm__("__imp__CoInitializeEx@8") = l95_CoInitializeEx;

HCERTSTORE (L95_STDCALL* const l95_imp_CertOpenStore)(LPCSTR, DWORD, HCRYPTPROV_LEGACY, DWORD, const void*) __asm__("__imp__CertOpenStore@20") = l95_CertOpenStore;
HCERTSTORE (L95_STDCALL* const l95_imp_CertOpenSystemStoreA)(HCRYPTPROV_LEGACY, LPCSTR) __asm__("__imp__CertOpenSystemStoreA@8") = l95_CertOpenSystemStoreA;
HCERTSTORE (L95_STDCALL* const l95_imp_CertOpenSystemStoreW)(HCRYPTPROV_LEGACY, LPCWSTR) __asm__("__imp__CertOpenSystemStoreW@8") = l95_CertOpenSystemStoreW;
BOOL (L95_STDCALL* const l95_imp_CertCloseStore)(HCERTSTORE, DWORD) __asm__("__imp__CertCloseStore@8") = l95_CertCloseStore;
PCCERT_CONTEXT (L95_STDCALL* const l95_imp_CertDuplicateCertificateContext)(PCCERT_CONTEXT) __asm__("__imp__CertDuplicateCertificateContext@4") = l95_CertDuplicateCertificateContext;
PCCERT_CONTEXT (L95_STDCALL* const l95_imp_CertEnumCertificatesInStore)(HCERTSTORE, PCCERT_CONTEXT) __asm__("__imp__CertEnumCertificatesInStore@8") = l95_CertEnumCertificatesInStore;
PCCERT_CONTEXT (L95_STDCALL* const l95_imp_CertFindCertificateInStore)(HCERTSTORE, DWORD, DWORD, DWORD, const void*, PCCERT_CONTEXT) __asm__("__imp__CertFindCertificateInStore@24") = l95_CertFindCertificateInStore;
BOOL (L95_STDCALL* const l95_imp_CertFreeCertificateContext)(PCCERT_CONTEXT) __asm__("__imp__CertFreeCertificateContext@4") = l95_CertFreeCertificateContext;
BOOL (L95_STDCALL* const l95_imp_CertGetCertificateContextProperty)(PCCERT_CONTEXT, DWORD, void*, DWORD*) __asm__("__imp__CertGetCertificateContextProperty@16") = l95_CertGetCertificateContextProperty;
BOOL (L95_STDCALL* const l95_imp_CertGetEnhancedKeyUsage)(PCCERT_CONTEXT, DWORD, PCERT_ENHKEY_USAGE, DWORD*) __asm__("__imp__CertGetEnhancedKeyUsage@16") = l95_CertGetEnhancedKeyUsage;
BOOL (L95_STDCALL* const l95_imp_CertGetIntendedKeyUsage)(DWORD, PCERT_INFO, BYTE*, DWORD) __asm__("__imp__CertGetIntendedKeyUsage@16") = l95_CertGetIntendedKeyUsage;

HANDLE (L95_STDCALL* const l95_imp_AvSetMmThreadCharacteristicsW)(LPCWSTR, LPDWORD) __asm__("__imp__AvSetMmThreadCharacteristicsW@8") = l95_AvSetMmThreadCharacteristicsW;
BOOL (L95_STDCALL* const l95_imp_AvRevertMmThreadCharacteristics)(HANDLE) __asm__("__imp__AvRevertMmThreadCharacteristics@4") = l95_AvRevertMmThreadCharacteristics;

