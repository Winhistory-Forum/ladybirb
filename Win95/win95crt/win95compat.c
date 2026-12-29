/*
 * win95compat.c - Windows 95 OSR2 compatibility shims for the link layer.
 *
 * The i686 Ladybird build (GCC 16, static libgcc/libstdc++/winpthreads) plus
 * ICU 78 and LibCore import a number of kernel32 entry points that Windows 95
 * OSR2 does not export (verified against the export tables of the VM's own
 * kernel32.dll: /workspace/port/win95-exports).
 *
 * As in ladybird95's win95compat.c, each shim is exported through the __imp_
 * pointer the dllimport'ed declaration uses, so the linker never pulls the
 * (missing) kernel32 import stub in.
 *
 * Groups:
 *   1. MinGW runtime: GetModuleHandleExW, SetProcessAffinityMask,
 *      TryEnterCriticalSection, IsProcessorFeaturePresent
 *   2. Ladybird LibCore: FindFirstFileExW/FindNextFileW (tronkko dirent),
 *      SetFilePointerEx, GlobalMemoryStatusEx, IsDebuggerPresent, GetProcessId
 *   3. ICU: GetLocaleInfoEx, GetDateFormatEx, GetTimeFormatEx,
 *      GetNumberFormatEx, GetCurrencyFormatEx, LCIDToLocaleName,
 *      LocaleNameToLCID, ResolveLocaleName, GetDynamicTimeZoneInformation,
 *      GetGeoInfoW, GetUserGeoID
 */
#include <windows.h>
#include <stdint.h>
#include <string.h>

#define L95_STDCALL __attribute__((stdcall))

/* ======================================================================== */
/* 1. MinGW runtime                                                        */
/* ======================================================================== */

/* --- GetModuleHandleExW (libstdc++.a atexit_thread.o) ------------------- */
L95_STDCALL BOOL l95_GetModuleHandleExW(DWORD flags, LPCWSTR name, HMODULE* module)
{
    (void)flags;
    (void)name; /* only used with FROM_ADDRESS by libstdc++'s atexit_thread */
    if (!module)
        return FALSE;
    *module = GetModuleHandleA(NULL);
    return *module != NULL;
}

/* --- SetProcessAffinityMask (libwinpthread.a thread.o) ------------------ */
L95_STDCALL BOOL l95_SetProcessAffinityMask(HANDLE process, DWORD_PTR mask)
{
    (void)process;
    (void)mask;
    return TRUE; /* Win95 is uniprocessor; only referenced by pthread API code */
}

/* --- TryEnterCriticalSection (libwinpthread.a cond.o) ------------------- */
/* Windows 95 has no TryEnterCriticalSection, and its CRITICAL_SECTION does NOT
 * use the NT layout (LockCount/RecursionCount/OwningThread): those fields are
 * untouched NT leftovers.  Windows 95's kernel32 keeps its own object:
 *
 *   cs+0x00  DWORD type, 4 once InitializeCriticalSection ran
 *   cs+0x0c  pointer to a 32-byte internal object:
 *              obj+0x00 DWORD type (4)
 *              obj+0x04 DWORD recursion count
 *              obj+0x08 DWORD owner token (an opaque per-thread handle, not the
 *                            value GetCurrentThreadId() returns)
 *              obj+0x10 LONG  lock count: 1 when free, 0 or below when held
 *              obj+0x1c DWORD back pointer to the CRITICAL_SECTION
 *
 * This is read off KERNEL32.DLL 4.00.950's EnterCriticalSection/LeaveCriticalSection
 * (see SOURCE-FIXES-i686.md).  winpthreads' cond.c calls TryEnterCriticalSection
 * while holding an internal semaphore token; FALSE is handled by a retry loop,
 * blocking is not (it would deadlock every pthread_cond_wait), which is why the
 * old NT-layout shim hung the renderer thread.
 *
 * Emulate the uncontended fast path of Win95's EnterCriticalSection (lock
 * count 1 -> 0, set owner + recursion) and recursion by the owning thread.
 * Win95 has no InterlockedCompareExchange, so use cmpxchg directly. */
static LONG l95_interlocked_cmpxchg(volatile LONG* target, LONG exchange, LONG comparand)
{
    LONG old = comparand;
    __asm__ __volatile__("lock; cmpxchgl %2, %1"
                         : "+a"(old), "+m"(*target)
                         : "r"(exchange)
                         : "memory");
    return old;
}

/* Ask Win95's EnterCriticalSection what owner token it stores for this thread
 * by entering a scratch critical section and reading its internal object.
 * (The token is an opaque handle; GetCurrentThreadId() returns a scrambled id.) */
static DWORD l95_current_owner_token(void)
{
    CRITICAL_SECTION probe;
    DWORD token = 0;
    InitializeCriticalSection(&probe);
    EnterCriticalSection(&probe);
    DWORD* raw = (DWORD*)&probe;
    DWORD* object = (DWORD*)(DWORD_PTR)raw[3];
    if (object)
        token = object[2];
    LeaveCriticalSection(&probe);
    DeleteCriticalSection(&probe);
    return token;
}

L95_STDCALL BOOL l95_TryEnterCriticalSection(LPCRITICAL_SECTION cs)
{
    if (!cs)
        return FALSE;
    volatile DWORD* raw = (volatile DWORD*)cs;
    if (raw[0] != 4)
        return FALSE; /* not initialized (Win95 raises STATUS_ACCESS_VIOLATION on Enter) */
    volatile DWORD* object = (volatile DWORD*)(DWORD_PTR)raw[3];
    if (!object)
        return FALSE;

    DWORD const token = l95_current_owner_token();

    /* Fast path: the section is free (lock count 1): 1 -> 0 and take it. */
    if (l95_interlocked_cmpxchg((volatile LONG*)&object[4], 0, 1) == 1) {
        object[2] = token;
        object[1] = 1;
        return TRUE;
    }

    /* Already owned by this thread: mirror EnterCriticalSection's recursive path. */
    if (object[2] == token) {
        InterlockedDecrement((volatile LONG*)&object[4]);
        object[1] = object[1] + 1;
        return TRUE;
    }

    return FALSE;
}

/* --- GetHandleInformation ------------------------------------------------
 * Win95 exports it as a stub that always fails, which makes winpthreads'
 * pthread_join()/pthread_detach() return ESRCH (and std::thread::join()
 * throw).  Win95 has no NT handle table to validate against, so say yes. */
L95_STDCALL BOOL l95_GetHandleInformation(HANDLE object, LPDWORD flags)
{
    (void)object;
    if (flags)
        *flags = 0;
    return TRUE;
}

/* --- IsProcessorFeaturePresent (libmingwex.a stack_chk_fail.o) ---------- */
/* Called directly by symbol name (_IsProcessorFeaturePresent@4), not via
 * an imp pointer, so give the function that exact assembler name. */
L95_STDCALL BOOL l95_IsProcessorFeaturePresent(DWORD feature) __asm__("_IsProcessorFeaturePresent@4");
L95_STDCALL BOOL l95_IsProcessorFeaturePresent(DWORD feature)
{
    (void)feature;
    return FALSE;
}

/* ======================================================================== */
/* 2. Ladybird LibCore                                                     */
/* ======================================================================== */

/* --- FindFirstFileExW / FindNextFileW (tronkko dirent.h in DirIterator) -- */
/* Win95's wide file APIs are stubs; back them with the ANSI ones. */
static void l95_find_data_a_to_w(const WIN32_FIND_DATAA* a, WIN32_FIND_DATAW* w)
{
    w->dwFileAttributes = a->dwFileAttributes;
    w->ftCreationTime = a->ftCreationTime;
    w->ftLastAccessTime = a->ftLastAccessTime;
    w->ftLastWriteTime = a->ftLastWriteTime;
    w->nFileSizeHigh = a->nFileSizeHigh;
    w->nFileSizeLow = a->nFileSizeLow;
    w->dwReserved0 = a->dwReserved0;
    w->dwReserved1 = a->dwReserved1;
    MultiByteToWideChar(CP_ACP, 0, a->cFileName, -1, w->cFileName, MAX_PATH);
    MultiByteToWideChar(CP_ACP, 0, a->cAlternateFileName, -1, w->cAlternateFileName, 14);
}

L95_STDCALL HANDLE l95_FindFirstFileExW(LPCWSTR name, FINDEX_INFO_LEVELS level, LPVOID data,
                                        FINDEX_SEARCH_OPS op, LPVOID filter, DWORD flags)
{
    char aname[MAX_PATH * 2];
    WIN32_FIND_DATAA da;
    HANDLE h;

    (void)level;
    (void)op;
    (void)filter;
    (void)flags;
    if (!name || !data) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return INVALID_HANDLE_VALUE;
    }
    if (WideCharToMultiByte(CP_ACP, 0, name, -1, aname, sizeof(aname), NULL, NULL) == 0) {
        SetLastError(ERROR_FILE_NOT_FOUND);
        return INVALID_HANDLE_VALUE;
    }
    h = FindFirstFileA(aname, &da);
    if (h == INVALID_HANDLE_VALUE)
        return h;
    l95_find_data_a_to_w(&da, (WIN32_FIND_DATAW*)data);
    return h;
}

L95_STDCALL BOOL l95_FindNextFileW(HANDLE h, LPVOID data)
{
    WIN32_FIND_DATAA da;

    if (!FindNextFileA(h, &da))
        return FALSE;
    l95_find_data_a_to_w(&da, (WIN32_FIND_DATAW*)data);
    return TRUE;
}

/* --- GetModuleFileNameW (LibCore::Process::get_name) --------------------- */
/* Win95's W file APIs are stubs that fail; back them with the ANSI ones. */
L95_STDCALL DWORD l95_GetModuleFileNameW(HMODULE module, LPWSTR buf, DWORD size)
{
    char abuf[MAX_PATH * 4];
    DWORD n;
    int w;

    if (!buf || size == 0) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    n = GetModuleFileNameA(module, abuf, sizeof(abuf));
    if (n == 0)
        return 0;
    w = MultiByteToWideChar(CP_ACP, 0, abuf, (int)n, buf, (int)size);
    if (w == 0)
        return 0;
    if ((DWORD)w < size)
        buf[w] = 0;
    return (DWORD)w;
}

/* --- GetFullPathNameW (tronkko dirent.h opendir) ------------------------ */
L95_STDCALL DWORD l95_GetFullPathNameW(LPCWSTR name, DWORD size, LPWSTR buf, LPWSTR* filepart)
{
    char aname[MAX_PATH * 2];
    char abuf[MAX_PATH * 2];
    char* apart = NULL;
    DWORD n;
    int needed, w;

    if (!name) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    if (WideCharToMultiByte(CP_ACP, 0, name, -1, aname, sizeof(aname), NULL, NULL) == 0)
        return 0;
    n = GetFullPathNameA(aname, sizeof(abuf), abuf, &apart);
    if (n == 0)
        return 0;
    needed = MultiByteToWideChar(CP_ACP, 0, abuf, (int)n + 1, NULL, 0);
    if (!buf || size < (DWORD)needed)
        return (DWORD)needed; /* required size, including the NUL */
    w = MultiByteToWideChar(CP_ACP, 0, abuf, (int)n + 1, buf, (int)size);
    if (w == 0)
        return 0;
    if (filepart)
        *filepart = apart ? buf + (apart - abuf) : NULL;
    return n;
}

/* --- CreateFileMappingW (ICU umapfile.cpp) ------------------------------ */
L95_STDCALL HANDLE l95_CreateFileMappingW(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect,
                                          DWORD maxhigh, DWORD maxlow, LPCWSTR name)
{
    char aname[MAX_PATH];
    const char* pname = NULL;

    if (name) {
        if (WideCharToMultiByte(CP_ACP, 0, name, -1, aname, sizeof(aname), NULL, NULL) == 0) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return NULL;
        }
        pname = aname;
    }
    return CreateFileMappingA(file, sa, protect, maxhigh, maxlow, pname);
}

/* --- SetFilePointerEx (LibCore::System::seek_file) ---------------------- */
L95_STDCALL BOOL l95_SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, PLARGE_INTEGER newpos, DWORD method)
{
    LONG high = distance.HighPart;
    DWORD low;

    SetLastError(NO_ERROR);
    low = SetFilePointer(h, distance.LowPart, &high, method);
    if (low == INVALID_SET_FILE_POINTER && GetLastError() != NO_ERROR)
        return FALSE;
    if (newpos) {
        newpos->LowPart = low;
        newpos->HighPart = high;
    }
    return TRUE;
}

/* --- GlobalMemoryStatusEx (LibCore::System::physical_memory_size) ------- */
L95_STDCALL BOOL l95_GlobalMemoryStatusEx(MEMORYSTATUSEX* ms)
{
    MEMORYSTATUS m;

    if (!ms)
        return FALSE;
    m.dwLength = sizeof(m);
    GlobalMemoryStatus(&m);
    ms->dwLength = sizeof(*ms);
    ms->dwMemoryLoad = m.dwMemoryLoad;
    ms->ullTotalPhys = m.dwTotalPhys;
    ms->ullAvailPhys = m.dwAvailPhys;
    ms->ullTotalPageFile = m.dwTotalPageFile;
    ms->ullAvailPageFile = m.dwAvailPageFile;
    ms->ullTotalVirtual = m.dwTotalVirtual;
    ms->ullAvailVirtual = m.dwAvailVirtual;
    ms->ullAvailExtendedVirtual = 0;
    return TRUE;
}

/* --- IsDebuggerPresent / GetProcessId (LibCore::Process) ---------------- */
L95_STDCALL BOOL l95_IsDebuggerPresent(void)
{
    return FALSE;
}

L95_STDCALL DWORD l95_GetProcessId(HANDLE process)
{
    (void)process;
    return GetCurrentProcessId();
}

/* ======================================================================== */
/* 3. ICU 78 Windows platform APIs                                         */
/* ======================================================================== */

/* --- GetLocaleInfoEx ---------------------------------------------------- */
/* LOCALE_RETURN_NUMBER calls pass a byte count and get a DWORD back, all
 * other calls pass a WCHAR count and get a string. */
L95_STDCALL int l95_GetLocaleInfoEx(const WCHAR* locale, LCTYPE lctype, WCHAR* data, int cch)
{
    (void)locale; /* Win95 only has the user default locale */
    if (!data || cch <= 0)
        return 0;
    if (lctype & LOCALE_RETURN_NUMBER)
        return GetLocaleInfoA(LOCALE_USER_DEFAULT, lctype, (LPSTR)data, cch);
    {
        char buf[256];
        int n = GetLocaleInfoA(LOCALE_USER_DEFAULT, lctype, buf, sizeof(buf));
        if (n <= 0)
            return 0;
        return MultiByteToWideChar(CP_ACP, 0, buf, n, data, cch);
    }
}

/* --- GetDateFormatEx ---------------------------------------------------- */
L95_STDCALL int l95_GetDateFormatEx(const WCHAR* locale, DWORD flags, const SYSTEMTIME* date,
                                    const WCHAR* format, WCHAR* out, int cch, const WCHAR* calendar)
{
    char afmt[128];
    char abuf[256];
    const char* pfmt = NULL;
    int n;

    (void)locale;
    (void)calendar;
    if (format) {
        WideCharToMultiByte(CP_ACP, 0, format, -1, afmt, sizeof(afmt), NULL, NULL);
        pfmt = afmt;
    }
    n = GetDateFormatA(LOCALE_USER_DEFAULT, flags, date, pfmt, abuf, sizeof(abuf));
    if (n <= 0)
        return 0;
    return MultiByteToWideChar(CP_ACP, 0, abuf, n, out, cch);
}

/* --- GetTimeFormatEx ---------------------------------------------------- */
L95_STDCALL int l95_GetTimeFormatEx(const WCHAR* locale, DWORD flags, const SYSTEMTIME* tm,
                                    const WCHAR* format, WCHAR* out, int cch)
{
    char afmt[128];
    char abuf[256];
    const char* pfmt = NULL;
    int n;

    (void)locale;
    if (format) {
        WideCharToMultiByte(CP_ACP, 0, format, -1, afmt, sizeof(afmt), NULL, NULL);
        pfmt = afmt;
    }
    n = GetTimeFormatA(LOCALE_USER_DEFAULT, flags, tm, pfmt, abuf, sizeof(abuf));
    if (n <= 0)
        return 0;
    return MultiByteToWideChar(CP_ACP, 0, abuf, n, out, cch);
}

/* --- GetNumberFormatEx / GetCurrencyFormatEx ---------------------------- */
L95_STDCALL int l95_GetNumberFormatEx(const WCHAR* locale, DWORD flags, const WCHAR* value,
                                      const NUMBERFMTW* fmt, WCHAR* out, int cch)
{
    NUMBERFMTA fa;
    char sep1[8], sep2[8];
    char avalue[128];
    char abuf[256];
    int n;

    (void)locale;
    if (!value || !out || cch <= 0)
        return 0;
    WideCharToMultiByte(CP_ACP, 0, value, -1, avalue, sizeof(avalue), NULL, NULL);
    if (fmt) {
        memset(&fa, 0, sizeof(fa));
        fa.NumDigits = fmt->NumDigits;
        fa.LeadingZero = fmt->LeadingZero;
        fa.Grouping = fmt->Grouping;
        fa.NegativeOrder = fmt->NegativeOrder;
        WideCharToMultiByte(CP_ACP, 0, fmt->lpDecimalSep, -1, sep1, sizeof(sep1), NULL, NULL);
        WideCharToMultiByte(CP_ACP, 0, fmt->lpThousandSep, -1, sep2, sizeof(sep2), NULL, NULL);
        fa.lpDecimalSep = sep1;
        fa.lpThousandSep = sep2;
    }
    n = GetNumberFormatA(LOCALE_USER_DEFAULT, flags, avalue, fmt ? &fa : NULL, abuf, sizeof(abuf));
    if (n <= 0)
        return 0;
    return MultiByteToWideChar(CP_ACP, 0, abuf, n, out, cch);
}

L95_STDCALL int l95_GetCurrencyFormatEx(const WCHAR* locale, DWORD flags, const WCHAR* value,
                                        const CURRENCYFMTW* fmt, WCHAR* out, int cch)
{
    CURRENCYFMTA fa;
    char sep1[8], sep2[8], sym[16];
    char avalue[128];
    char abuf[256];
    int n;

    (void)locale;
    if (!value || !out || cch <= 0)
        return 0;
    WideCharToMultiByte(CP_ACP, 0, value, -1, avalue, sizeof(avalue), NULL, NULL);
    if (fmt) {
        memset(&fa, 0, sizeof(fa));
        fa.NumDigits = fmt->NumDigits;
        fa.LeadingZero = fmt->LeadingZero;
        fa.Grouping = fmt->Grouping;
        fa.NegativeOrder = fmt->NegativeOrder;
        fa.PositiveOrder = fmt->PositiveOrder;
        WideCharToMultiByte(CP_ACP, 0, fmt->lpDecimalSep, -1, sep1, sizeof(sep1), NULL, NULL);
        WideCharToMultiByte(CP_ACP, 0, fmt->lpThousandSep, -1, sep2, sizeof(sep2), NULL, NULL);
        WideCharToMultiByte(CP_ACP, 0, fmt->lpCurrencySymbol, -1, sym, sizeof(sym), NULL, NULL);
        fa.lpDecimalSep = sep1;
        fa.lpThousandSep = sep2;
        fa.lpCurrencySymbol = sym;
    }
    n = GetCurrencyFormatA(LOCALE_USER_DEFAULT, flags, avalue, fmt ? &fa : NULL, abuf, sizeof(abuf));
    if (n <= 0)
        return 0;
    return MultiByteToWideChar(CP_ACP, 0, abuf, n, out, cch);
}

/* --- LCIDToLocaleName / LocaleNameToLCID / ResolveLocaleName ------------ */
/* Returning 0 makes ICU fall back to its own built-in locale tables. */
L95_STDCALL int l95_LCIDToLocaleName(LCID lcid, WCHAR* name, int cch, DWORD flags)
{
    (void)lcid;
    (void)name;
    (void)cch;
    (void)flags;
    return 0;
}

L95_STDCALL LCID l95_LocaleNameToLCID(const WCHAR* name, DWORD flags)
{
    (void)name;
    (void)flags;
    return 0;
}

L95_STDCALL int l95_ResolveLocaleName(const WCHAR* name, WCHAR* out, int cch)
{
    (void)name;
    (void)out;
    (void)cch;
    return 0;
}

/* --- GetDynamicTimeZoneInformation / GetGeoInfoW / GetUserGeoID -------- */
/* Win95 only has the pre-Vista GetTimeZoneInformation (ANSI names). */
typedef struct {
    LONG Bias;
    CHAR StandardName[32];
    SYSTEMTIME StandardDate;
    LONG StandardBias;
    CHAR DaylightName[32];
    SYSTEMTIME DaylightDate;
    LONG DaylightBias;
} l95_time_zone_information_a;

L95_STDCALL DWORD l95_GetDynamicTimeZoneInformation(DYNAMIC_TIME_ZONE_INFORMATION* out)
{
    l95_time_zone_information_a tz;
    DWORD r;

    if (!out)
        return TIME_ZONE_ID_INVALID;
    memset(&tz, 0, sizeof(tz));
    r = GetTimeZoneInformation((LPTIME_ZONE_INFORMATION)&tz);
    memset(out, 0, sizeof(*out));
    out->Bias = tz.Bias;
    out->StandardDate = tz.StandardDate;
    out->StandardBias = tz.StandardBias;
    out->DaylightDate = tz.DaylightDate;
    out->DaylightBias = tz.DaylightBias;
    MultiByteToWideChar(CP_ACP, 0, tz.StandardName, -1, out->StandardName, 32);
    MultiByteToWideChar(CP_ACP, 0, tz.DaylightName, -1, out->DaylightName, 32);
    return r;
}

L95_STDCALL int l95_GetGeoInfoW(int geoid, int type, WCHAR* data, int cch, WORD lang)
{
    (void)geoid;
    (void)type;
    (void)data;
    (void)cch;
    (void)lang;
    return 0;
}

L95_STDCALL int l95_GetUserGeoID(int type)
{
    (void)type;
    return -1; /* GEOID_NOT_AVAILABLE */
}

/* ======================================================================== */
/* dllimport pointers: the linker resolves calls through these.            */
/* ======================================================================== */
BOOL (L95_STDCALL* const l95_imp_GetModuleHandleExW)(DWORD, LPCWSTR, HMODULE*) __asm__("__imp__GetModuleHandleExW@12") = l95_GetModuleHandleExW;
BOOL (L95_STDCALL* const l95_imp_SetProcessAffinityMask)(HANDLE, DWORD_PTR) __asm__("__imp__SetProcessAffinityMask@8") = l95_SetProcessAffinityMask;
BOOL (L95_STDCALL* const l95_imp_TryEnterCriticalSection)(LPCRITICAL_SECTION) __asm__("__imp__TryEnterCriticalSection@4") = l95_TryEnterCriticalSection;
BOOL (L95_STDCALL* const l95_imp_IsProcessorFeaturePresent)(DWORD) __asm__("__imp__IsProcessorFeaturePresent@4") = l95_IsProcessorFeaturePresent;
BOOL (L95_STDCALL* const l95_imp_GetHandleInformation)(HANDLE, LPDWORD) __asm__("__imp__GetHandleInformation@8") = l95_GetHandleInformation;
DWORD (L95_STDCALL* const l95_imp_GetModuleFileNameW)(HMODULE, LPWSTR, DWORD) __asm__("__imp__GetModuleFileNameW@12") = l95_GetModuleFileNameW;
DWORD (L95_STDCALL* const l95_imp_GetFullPathNameW)(LPCWSTR, DWORD, LPWSTR, LPWSTR*) __asm__("__imp__GetFullPathNameW@16") = l95_GetFullPathNameW;
HANDLE (L95_STDCALL* const l95_imp_CreateFileMappingW)(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR) __asm__("__imp__CreateFileMappingW@24") = l95_CreateFileMappingW;

HANDLE (L95_STDCALL* const l95_imp_FindFirstFileExW)(LPCWSTR, FINDEX_INFO_LEVELS, LPVOID, FINDEX_SEARCH_OPS, LPVOID, DWORD) __asm__("__imp__FindFirstFileExW@24") = l95_FindFirstFileExW;
BOOL (L95_STDCALL* const l95_imp_FindNextFileW)(HANDLE, LPVOID) __asm__("__imp__FindNextFileW@8") = l95_FindNextFileW;
BOOL (L95_STDCALL* const l95_imp_SetFilePointerEx)(HANDLE, LARGE_INTEGER, PLARGE_INTEGER, DWORD) __asm__("__imp__SetFilePointerEx@20") = l95_SetFilePointerEx;
BOOL (L95_STDCALL* const l95_imp_GlobalMemoryStatusEx)(MEMORYSTATUSEX*) __asm__("__imp__GlobalMemoryStatusEx@4") = l95_GlobalMemoryStatusEx;
BOOL (L95_STDCALL* const l95_imp_IsDebuggerPresent)(void) __asm__("__imp__IsDebuggerPresent@0") = l95_IsDebuggerPresent;
DWORD (L95_STDCALL* const l95_imp_GetProcessId)(HANDLE) __asm__("__imp__GetProcessId@4") = l95_GetProcessId;

int (L95_STDCALL* const l95_imp_GetLocaleInfoEx)(const WCHAR*, LCTYPE, WCHAR*, int) __asm__("__imp__GetLocaleInfoEx@16") = l95_GetLocaleInfoEx;
int (L95_STDCALL* const l95_imp_GetDateFormatEx)(const WCHAR*, DWORD, const SYSTEMTIME*, const WCHAR*, WCHAR*, int, const WCHAR*) __asm__("__imp__GetDateFormatEx@28") = l95_GetDateFormatEx;
int (L95_STDCALL* const l95_imp_GetTimeFormatEx)(const WCHAR*, DWORD, const SYSTEMTIME*, const WCHAR*, WCHAR*, int) __asm__("__imp__GetTimeFormatEx@24") = l95_GetTimeFormatEx;
int (L95_STDCALL* const l95_imp_GetNumberFormatEx)(const WCHAR*, DWORD, const WCHAR*, const NUMBERFMTW*, WCHAR*, int) __asm__("__imp__GetNumberFormatEx@24") = l95_GetNumberFormatEx;
int (L95_STDCALL* const l95_imp_GetCurrencyFormatEx)(const WCHAR*, DWORD, const WCHAR*, const CURRENCYFMTW*, WCHAR*, int) __asm__("__imp__GetCurrencyFormatEx@24") = l95_GetCurrencyFormatEx;
int (L95_STDCALL* const l95_imp_LCIDToLocaleName)(LCID, WCHAR*, int, DWORD) __asm__("__imp__LCIDToLocaleName@16") = l95_LCIDToLocaleName;
LCID (L95_STDCALL* const l95_imp_LocaleNameToLCID)(const WCHAR*, DWORD) __asm__("__imp__LocaleNameToLCID@8") = l95_LocaleNameToLCID;
int (L95_STDCALL* const l95_imp_ResolveLocaleName)(const WCHAR*, WCHAR*, int) __asm__("__imp__ResolveLocaleName@12") = l95_ResolveLocaleName;
DWORD (L95_STDCALL* const l95_imp_GetDynamicTimeZoneInformation)(DYNAMIC_TIME_ZONE_INFORMATION*) __asm__("__imp__GetDynamicTimeZoneInformation@4") = l95_GetDynamicTimeZoneInformation;
int (L95_STDCALL* const l95_imp_GetGeoInfoW)(int, int, WCHAR*, int, WORD) __asm__("__imp__GetGeoInfoW@20") = l95_GetGeoInfoW;
int (L95_STDCALL* const l95_imp_GetUserGeoID)(int) __asm__("__imp__GetUserGeoID@4") = l95_GetUserGeoID;
