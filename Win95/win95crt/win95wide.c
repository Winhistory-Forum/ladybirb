/*
 * win95wide.c - Windows 95 shims for Unicode ("W") kernel32 entry points that
 * exist in Win95's kernel32 but are stubs returning ERROR_CALL_NOT_IMPLEMENTED,
 * plus CP_UTF8 support for MultiByteToWideChar / WideCharToMultiByte.
 *
 * SQLite's Win32 layer is Unicode-only: winUtf8ToUnicode() uses
 * MultiByteToWideChar(CP_UTF8, ...), and the VFS calls CreateFileW, DeleteFileW,
 * GetFileAttributesW, GetTempPathW, GetDriveTypeW, FormatMessageW, LoadLibraryW.
 * On Windows 95 CP_UTF8 is not a valid code page (conversion returns 0) and the
 * W file APIs fail at runtime, so sqlite3_open() used to fail with
 * SQLITE_NOMEM ("out of memory") before touching the disk.
 *
 * Everything here is the ANSI-backed Win32 implementation plus a small UTF-8
 * <-> UTF-16 converter.  Other code pages are forwarded to the real kernel32
 * functions.
 */
#include <windows.h>
#include <string.h>
#include <wchar.h>

#define L95_STDCALL __attribute__((stdcall))

/* ======================================================================== */
/* UTF-8 <-> UTF-16 (Windows 95 has no CP_UTF8 code page)                   */
/* ======================================================================== */

static int l95_decode_utf8(const unsigned char* s, int avail, unsigned* out_cp)
{
    unsigned char b = s[0];
    unsigned cp;

    if (b < 0x80) {
        *out_cp = b;
        return 1;
    }
    if ((b & 0xE0) == 0xC0) {
        if (avail < 2 || (s[1] & 0xC0) != 0x80)
            return 0;
        cp = ((unsigned)(b & 0x1F) << 6) | (s[1] & 0x3F);
        if (cp < 0x80)
            return 0;
        *out_cp = cp;
        return 2;
    }
    if ((b & 0xF0) == 0xE0) {
        if (avail < 3 || (s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80)
            return 0;
        cp = ((unsigned)(b & 0x0F) << 12) | ((unsigned)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        if (cp < 0x800 || (cp >= 0xD800 && cp <= 0xDFFF))
            return 0;
        *out_cp = cp;
        return 3;
    }
    if ((b & 0xF8) == 0xF0) {
        if (avail < 4 || (s[1] & 0xC0) != 0x80 || (s[2] & 0xC0) != 0x80 || (s[3] & 0xC0) != 0x80)
            return 0;
        cp = ((unsigned)(b & 0x07) << 18) | ((unsigned)(s[1] & 0x3F) << 12) | ((unsigned)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        if (cp < 0x10000 || cp > 0x10FFFF)
            return 0;
        *out_cp = cp;
        return 4;
    }
    return 0;
}

static int l95_utf8_to_wide(LPCSTR src, int srclen, LPWSTR dst, int dstlen)
{
    const unsigned char* p = (const unsigned char*)src;
    int len;
    int total = 0;
    int i, w = 0;

    if (!src) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    len = srclen < 0 ? (int)strlen(src) : srclen;

    for (i = 0; i < len;) {
        unsigned cp;
        int used = l95_decode_utf8(p + i, len - i, &cp);
        if (!used) {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return 0;
        }
        total += cp >= 0x10000 ? 2 : 1;
        i += used;
    }
    if (srclen < 0)
        total += 1;
    if (!dst || dstlen == 0)
        return total;
    if (dstlen < total) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    for (i = 0; i < len;) {
        unsigned cp;
        int used = l95_decode_utf8(p + i, len - i, &cp);
        if (cp >= 0x10000) {
            cp -= 0x10000;
            dst[w++] = (WCHAR)(0xD800 | (cp >> 10));
            dst[w++] = (WCHAR)(0xDC00 | (cp & 0x3FF));
        } else {
            dst[w++] = (WCHAR)cp;
        }
        i += used;
    }
    if (srclen < 0)
        dst[w++] = 0;
    return w;
}

static int l95_utf16_to_utf8(LPCWSTR src, int srclen, LPSTR dst, int dstlen)
{
    int len;
    int total = 0;
    int i, o = 0;

    if (!src) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return 0;
    }
    len = srclen < 0 ? (int)wcslen(src) : srclen;

    for (i = 0; i < len; i++) {
        unsigned cp = src[i];
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            unsigned lo;
            if (i + 1 >= len) {
                SetLastError(ERROR_NO_UNICODE_TRANSLATION);
                return 0;
            }
            lo = src[i + 1];
            if (lo < 0xDC00 || lo > 0xDFFF) {
                SetLastError(ERROR_NO_UNICODE_TRANSLATION);
                return 0;
            }
            cp = 0x10000 + (((cp - 0xD800) << 10) | (lo - 0xDC00));
            i++;
        } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
            SetLastError(ERROR_NO_UNICODE_TRANSLATION);
            return 0;
        }
        total += cp < 0x80 ? 1 : cp < 0x800 ? 2 : cp < 0x10000 ? 3 : 4;
    }
    if (srclen < 0)
        total += 1;
    if (!dst || dstlen == 0)
        return total;
    if (dstlen < total) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    for (i = 0; i < len; i++) {
        unsigned cp = src[i];
        if (cp >= 0xD800 && cp <= 0xDBFF) {
            cp = 0x10000 + (((cp - 0xD800) << 10) | (src[i + 1] - 0xDC00));
            i++;
        }
        if (cp < 0x80) {
            dst[o++] = (char)cp;
        } else if (cp < 0x800) {
            dst[o++] = (char)(0xC0 | (cp >> 6));
            dst[o++] = (char)(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            dst[o++] = (char)(0xE0 | (cp >> 12));
            dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            dst[o++] = (char)(0x80 | (cp & 0x3F));
        } else {
            dst[o++] = (char)(0xF0 | (cp >> 18));
            dst[o++] = (char)(0x80 | ((cp >> 12) & 0x3F));
            dst[o++] = (char)(0x80 | ((cp >> 6) & 0x3F));
            dst[o++] = (char)(0x80 | (cp & 0x3F));
        }
    }
    if (srclen < 0)
        dst[o++] = 0;
    return o;
}

typedef int (L95_STDCALL* pfn_mbtwc_t)(UINT, DWORD, LPCSTR, int, LPWSTR, int);
typedef int (L95_STDCALL* pfn_wctmb_t)(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);

static pfn_mbtwc_t l95_real_mbtwc(void)
{
    static pfn_mbtwc_t fn;
    if (!fn)
        fn = (pfn_mbtwc_t)GetProcAddress(GetModuleHandleA("kernel32.dll"), "MultiByteToWideChar");
    return fn;
}

static pfn_wctmb_t l95_real_wctmb(void)
{
    static pfn_wctmb_t fn;
    if (!fn)
        fn = (pfn_wctmb_t)GetProcAddress(GetModuleHandleA("kernel32.dll"), "WideCharToMultiByte");
    return fn;
}

int L95_STDCALL l95_MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR src, int srclen, LPWSTR dst, int dstlen)
{
    pfn_mbtwc_t real;

    if (cp == CP_UTF8)
        return l95_utf8_to_wide(src, srclen, dst, dstlen);
    real = l95_real_mbtwc();
    if (real)
        return real(cp, flags, src, srclen, dst, dstlen);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}

int L95_STDCALL l95_WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR src, int srclen, LPSTR dst, int dstlen, LPCSTR defchar, LPBOOL useddefault)
{
    pfn_wctmb_t real;

    if (cp == CP_UTF8)
        return l95_utf16_to_utf8(src, srclen, dst, dstlen);
    real = l95_real_wctmb();
    if (real)
        return real(cp, flags, src, srclen, dst, dstlen, defchar, useddefault);
    SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
    return 0;
}

/* ANSI conversions for the W -> A shims below. */
static int l95_wide_to_ansi(LPCWSTR w, char* out, int cap)
{
    pfn_wctmb_t real;
    int n = 0;

    if (!w)
        w = L"";
    real = l95_real_wctmb();
    if (real)
        n = real(CP_ACP, 0, w, -1, out, cap, NULL, NULL);
    if (n > 0)
        return n;
    /* Best effort fallback when the ANSI code page cannot represent a character. */
    if (cap > 0) {
        int i = 0;
        for (; w[i] && i < cap - 1; i++)
            out[i] = w[i] < 0x80 ? (char)w[i] : '?';
        out[i] = 0;
        n = i + 1;
    }
    return n;
}

/* ======================================================================== */
/* kernel32 W -> A shims                                                    */
/* ======================================================================== */

HANDLE L95_STDCALL l95_CreateFileW(LPCWSTR name, DWORD access, DWORD share, LPSECURITY_ATTRIBUTES sa, DWORD disposition, DWORD flags, HANDLE templ)
{
    char path[1024];
    if (!l95_wide_to_ansi(name, path, sizeof(path))) {
        SetLastError(ERROR_INVALID_NAME);
        return INVALID_HANDLE_VALUE;
    }
    return CreateFileA(path, access, share, sa, disposition, flags, templ);
}

BOOL L95_STDCALL l95_DeleteFileW(LPCWSTR name)
{
    char path[1024];
    l95_wide_to_ansi(name, path, sizeof(path));
    return DeleteFileA(path);
}

DWORD L95_STDCALL l95_GetFileAttributesW(LPCWSTR name)
{
    char path[1024];
    l95_wide_to_ansi(name, path, sizeof(path));
    return GetFileAttributesA(path);
}

DWORD L95_STDCALL l95_GetTempPathW(DWORD size, LPWSTR buf)
{
    char tmp[1024];
    DWORD len = GetTempPathA(sizeof(tmp), tmp);
    int n;

    if (len == 0 || len >= sizeof(tmp)) {
        SetLastError(ERROR_FILENAME_EXCED_RANGE);
        return 0;
    }
    n = l95_MultiByteToWideChar(CP_ACP, 0, tmp, (int)len + 1, buf, (int)size);
    if (n == 0)
        return 0;
    return (DWORD)(n - 1);
}

UINT L95_STDCALL l95_GetDriveTypeW(LPCWSTR root)
{
    char path[64];
    l95_wide_to_ansi(root, path, sizeof(path));
    return GetDriveTypeA(path);
}

DWORD L95_STDCALL l95_GetCurrentDirectoryW(DWORD size, LPWSTR buf)
{
    char tmp[1024];
    DWORD len = GetCurrentDirectoryA(sizeof(tmp), tmp);
    int need;

    if (len == 0 || len >= sizeof(tmp)) {
        if (len == 0)
            return 0;
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return len;
    }
    need = l95_MultiByteToWideChar(CP_ACP, 0, tmp, (int)len + 1, NULL, 0);
    if (size < (DWORD)need) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return (DWORD)need;
    }
    l95_MultiByteToWideChar(CP_ACP, 0, tmp, (int)len + 1, buf, (int)size);
    return len;
}

DWORD L95_STDCALL l95_GetEnvironmentVariableW(LPCWSTR name, LPWSTR buf, DWORD size)
{
    char aname[512];
    char value[4096];
    DWORD len;
    int need;

    l95_wide_to_ansi(name, aname, sizeof(aname));
    len = GetEnvironmentVariableA(aname, value, sizeof(value));
    if (len == 0 || len >= sizeof(value))
        return len;
    need = l95_MultiByteToWideChar(CP_ACP, 0, value, (int)len + 1, NULL, 0);
    if (size < (DWORD)need) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return (DWORD)need;
    }
    l95_MultiByteToWideChar(CP_ACP, 0, value, (int)len + 1, buf, (int)size);
    return len;
}

BOOL L95_STDCALL l95_CreateDirectoryW(LPCWSTR name, LPSECURITY_ATTRIBUTES sa)
{
    char path[1024];
    l95_wide_to_ansi(name, path, sizeof(path));
    return CreateDirectoryA(path, sa);
}

BOOL L95_STDCALL l95_RemoveDirectoryW(LPCWSTR name)
{
    char path[1024];
    l95_wide_to_ansi(name, path, sizeof(path));
    return RemoveDirectoryA(path);
}

BOOL L95_STDCALL l95_CopyFileW(LPCWSTR src, LPCWSTR dst, BOOL fail_if_exists)
{
    char asrc[1024], adst[1024];
    l95_wide_to_ansi(src, asrc, sizeof(asrc));
    l95_wide_to_ansi(dst, adst, sizeof(adst));
    return CopyFileA(asrc, adst, fail_if_exists);
}

BOOL L95_STDCALL l95_MoveFileExW(LPCWSTR src, LPCWSTR dst, DWORD flags)
{
    char asrc[1024], adst[1024];
    l95_wide_to_ansi(src, asrc, sizeof(asrc));
    l95_wide_to_ansi(dst, adst, sizeof(adst));
    return MoveFileExA(asrc, adst, flags);
}

HMODULE L95_STDCALL l95_LoadLibraryW(LPCWSTR name)
{
    char path[1024];
    l95_wide_to_ansi(name, path, sizeof(path));
    return LoadLibraryA(path);
}

HMODULE L95_STDCALL l95_LoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags)
{
    char path[1024];
    l95_wide_to_ansi(name, path, sizeof(path));
    return LoadLibraryExA(path, file, flags);
}

HMODULE L95_STDCALL l95_GetModuleHandleW(LPCWSTR name)
{
    char path[1024];
    if (!name)
        return GetModuleHandleA(NULL);
    l95_wide_to_ansi(name, path, sizeof(path));
    return GetModuleHandleA(path);
}

void L95_STDCALL l95_OutputDebugStringW(LPCWSTR text)
{
    char ansi[1024];
    l95_wide_to_ansi(text, ansi, sizeof(ansi));
    OutputDebugStringA(ansi);
}

HANDLE L95_STDCALL l95_CreateEventW(LPSECURITY_ATTRIBUTES sa, BOOL manual_reset, BOOL initial_state, LPCWSTR name)
{
    char aname[512];
    if (name)
        l95_wide_to_ansi(name, aname, sizeof(aname));
    return CreateEventA(sa, manual_reset, initial_state, name ? aname : NULL);
}

HANDLE L95_STDCALL l95_CreateSemaphoreW(LPSECURITY_ATTRIBUTES sa, LONG initial_count, LONG maximum_count, LPCWSTR name)
{
    char aname[512];
    if (name)
        l95_wide_to_ansi(name, aname, sizeof(aname));
    return CreateSemaphoreA(sa, initial_count, maximum_count, name ? aname : NULL);
}

HANDLE L95_STDCALL l95_FindFirstFileW(LPCWSTR name, LPWIN32_FIND_DATAW data)
{
    char path[1024];
    WIN32_FIND_DATAA adata;
    HANDLE result;

    l95_wide_to_ansi(name, path, sizeof(path));
    result = FindFirstFileA(path, &adata);
    if (result != INVALID_HANDLE_VALUE && data) {
        memset(data, 0, sizeof(*data));
        data->dwFileAttributes = adata.dwFileAttributes;
        data->ftCreationTime = adata.ftCreationTime;
        data->ftLastAccessTime = adata.ftLastAccessTime;
        data->ftLastWriteTime = adata.ftLastWriteTime;
        data->nFileSizeHigh = adata.nFileSizeHigh;
        data->nFileSizeLow = adata.nFileSizeLow;
        MultiByteToWideChar(CP_ACP, 0, adata.cFileName, -1, data->cFileName, MAX_PATH);
        MultiByteToWideChar(CP_ACP, 0, adata.cAlternateFileName, -1, data->cAlternateFileName, 14);
    }
    return result;
}

DWORD L95_STDCALL l95_FormatMessageW(DWORD flags, LPCVOID source, DWORD message_id, DWORD lang_id, LPWSTR buffer, DWORD size, void* arguments)
{
    char tmp[1024];
    DWORD n;
    int need;

    (void)arguments;
    /* Only the FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS case is
     * used (sqlite error strings); ALLOCATE_BUFFER / arguments forms are not. */
    if (flags & FORMAT_MESSAGE_ALLOCATE_BUFFER)
        return 0;
    n = FormatMessageA(flags | FORMAT_MESSAGE_IGNORE_INSERTS, source, message_id, lang_id, tmp, sizeof(tmp), NULL);
    if (n == 0)
        return 0;
    need = l95_MultiByteToWideChar(CP_ACP, 0, tmp, (int)n, NULL, 0);
    if (size < (DWORD)need) {
        SetLastError(ERROR_INSUFFICIENT_BUFFER);
        return 0;
    }
    return (DWORD)l95_MultiByteToWideChar(CP_ACP, 0, tmp, (int)n, buffer, (int)size);
}

/* ======================================================================== */
/* ReadFile / WriteFile with OVERLAPPED on a synchronous handle             */
/* ======================================================================== */
/*
 * Windows NT allows ReadFile/WriteFile with a non-NULL lpOverlapped on a handle
 * that was NOT opened with FILE_FLAG_OVERLAPPED: the operation starts at
 * OVERLAPPED.Offset/OffsetHigh and completes synchronously.  Windows 95 rejects
 * that combination with ERROR_INVALID_PARAMETER (87) - probed on OSR2.  SQLite's
 * win32 VFS always passes an OVERLAPPED to position the I/O, so emulate the NT
 * behaviour with SetFilePointerEx() + a plain ReadFile/WriteFile.
 */
typedef BOOL (L95_STDCALL* pfn_rw_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);

static pfn_rw_t l95_real_rw(char const* name)
{
    return (pfn_rw_t)GetProcAddress(GetModuleHandleA("kernel32.dll"), name);
}

static BOOL L95_STDCALL l95_read_write_overlapped(BOOL is_read, HANDLE h, LPVOID buf, DWORD n, LPDWORD nread, LPOVERLAPPED ov)
{
    pfn_rw_t real = l95_real_rw(is_read ? "ReadFile" : "WriteFile");
    LARGE_INTEGER off;
    DWORD dummy;

    if (!real) {
        SetLastError(ERROR_CALL_NOT_IMPLEMENTED);
        return FALSE;
    }
    if (ov == NULL)
        return real(h, buf, n, nread ? nread : &dummy, NULL);

    off.LowPart = ov->Offset;
    off.HighPart = ov->OffsetHigh;
    if (!SetFilePointerEx(h, off, NULL, FILE_BEGIN))
        return FALSE;
    return real(h, buf, n, nread ? nread : &dummy, NULL);
}

BOOL L95_STDCALL l95_ReadFile(HANDLE h, LPVOID buf, DWORD n, LPDWORD nread, LPOVERLAPPED ov)
{
    return l95_read_write_overlapped(TRUE, h, buf, n, nread, ov);
}

BOOL L95_STDCALL l95_WriteFile(HANDLE h, LPCVOID buf, DWORD n, LPDWORD nwritten, LPOVERLAPPED ov)
{
    return l95_read_write_overlapped(FALSE, h, (LPVOID)buf, n, nwritten, ov);
}

/* ======================================================================== */
/* LockFileEx / UnlockFileEx                                                */
/* ======================================================================== */
/*
 * Win95 kernel32 exports LockFileEx/UnlockFileEx but they fail with
 * ERROR_CALL_NOT_IMPLEMENTED (120).  Forwarding them to LockFile() does not
 * work either: on Win95 a LockFile() byte-range lock makes a later
 * SetEndOfFile() on the same file fail with ERROR_LOCK_VIOLATION (33) - which
 * SQLite hits when it truncates a database/WAL file while holding its locks
 * (SQLITE_IOERR_TRUNCATE).  Windows 95 is single-user and its FAT filesystem
 * has no inter-process byte-range locking to speak of, so emulate the locks
 * as always-successful no-ops.  SQLite still tracks its own lock state.
 */
BOOL L95_STDCALL l95_LockFileEx(HANDLE h, DWORD flags, DWORD reserved, DWORD bytes_low, DWORD bytes_high, LPOVERLAPPED ov)
{
    (void)h;
    (void)flags;
    (void)reserved;
    (void)bytes_low;
    (void)bytes_high;
    (void)ov;
    return TRUE;
}

BOOL L95_STDCALL l95_UnlockFileEx(HANDLE h, DWORD reserved, DWORD bytes_low, DWORD bytes_high, LPOVERLAPPED ov)
{
    (void)h;
    (void)reserved;
    (void)bytes_low;
    (void)bytes_high;
    (void)ov;
    return TRUE;
}

/* ======================================================================== */
/* dllimport pointers                                                       */
/* ======================================================================== */

int (L95_STDCALL* const l95_imp_MultiByteToWideChar)(UINT, DWORD, LPCSTR, int, LPWSTR, int) __asm__("__imp__MultiByteToWideChar@24") = l95_MultiByteToWideChar;
int (L95_STDCALL* const l95_imp_WideCharToMultiByte)(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL) __asm__("__imp__WideCharToMultiByte@32") = l95_WideCharToMultiByte;
HANDLE (L95_STDCALL* const l95_imp_CreateFileW)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE) __asm__("__imp__CreateFileW@28") = l95_CreateFileW;
BOOL (L95_STDCALL* const l95_imp_DeleteFileW)(LPCWSTR) __asm__("__imp__DeleteFileW@4") = l95_DeleteFileW;
DWORD (L95_STDCALL* const l95_imp_GetFileAttributesW)(LPCWSTR) __asm__("__imp__GetFileAttributesW@4") = l95_GetFileAttributesW;
DWORD (L95_STDCALL* const l95_imp_GetTempPathW)(DWORD, LPWSTR) __asm__("__imp__GetTempPathW@8") = l95_GetTempPathW;
UINT (L95_STDCALL* const l95_imp_GetDriveTypeW)(LPCWSTR) __asm__("__imp__GetDriveTypeW@4") = l95_GetDriveTypeW;
DWORD (L95_STDCALL* const l95_imp_GetCurrentDirectoryW)(DWORD, LPWSTR) __asm__("__imp__GetCurrentDirectoryW@8") = l95_GetCurrentDirectoryW;
DWORD (L95_STDCALL* const l95_imp_GetEnvironmentVariableW)(LPCWSTR, LPWSTR, DWORD) __asm__("__imp__GetEnvironmentVariableW@12") = l95_GetEnvironmentVariableW;
BOOL (L95_STDCALL* const l95_imp_CreateDirectoryW)(LPCWSTR, LPSECURITY_ATTRIBUTES) __asm__("__imp__CreateDirectoryW@8") = l95_CreateDirectoryW;
BOOL (L95_STDCALL* const l95_imp_RemoveDirectoryW)(LPCWSTR) __asm__("__imp__RemoveDirectoryW@4") = l95_RemoveDirectoryW;
BOOL (L95_STDCALL* const l95_imp_CopyFileW)(LPCWSTR, LPCWSTR, BOOL) __asm__("__imp__CopyFileW@12") = l95_CopyFileW;
BOOL (L95_STDCALL* const l95_imp_MoveFileExW)(LPCWSTR, LPCWSTR, DWORD) __asm__("__imp__MoveFileExW@12") = l95_MoveFileExW;
HMODULE (L95_STDCALL* const l95_imp_LoadLibraryW)(LPCWSTR) __asm__("__imp__LoadLibraryW@4") = l95_LoadLibraryW;
HMODULE (L95_STDCALL* const l95_imp_LoadLibraryExW)(LPCWSTR, HANDLE, DWORD) __asm__("__imp__LoadLibraryExW@12") = l95_LoadLibraryExW;
HMODULE (L95_STDCALL* const l95_imp_GetModuleHandleW)(LPCWSTR) __asm__("__imp__GetModuleHandleW@4") = l95_GetModuleHandleW;
void (L95_STDCALL* const l95_imp_OutputDebugStringW)(LPCWSTR) __asm__("__imp__OutputDebugStringW@4") = l95_OutputDebugStringW;
HANDLE (L95_STDCALL* const l95_imp_CreateEventW)(LPSECURITY_ATTRIBUTES, BOOL, BOOL, LPCWSTR) __asm__("__imp__CreateEventW@16") = l95_CreateEventW;
HANDLE (L95_STDCALL* const l95_imp_CreateSemaphoreW)(LPSECURITY_ATTRIBUTES, LONG, LONG, LPCWSTR) __asm__("__imp__CreateSemaphoreW@16") = l95_CreateSemaphoreW;
HANDLE (L95_STDCALL* const l95_imp_FindFirstFileW)(LPCWSTR, LPWIN32_FIND_DATAW) __asm__("__imp__FindFirstFileW@8") = l95_FindFirstFileW;
DWORD (L95_STDCALL* const l95_imp_FormatMessageW)(DWORD, LPCVOID, DWORD, DWORD, LPWSTR, DWORD, void*) __asm__("__imp__FormatMessageW@28") = l95_FormatMessageW;
BOOL (L95_STDCALL* const l95_imp_ReadFile)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED) __asm__("__imp__ReadFile@20") = l95_ReadFile;
BOOL (L95_STDCALL* const l95_imp_WriteFile)(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED) __asm__("__imp__WriteFile@20") = l95_WriteFile;
BOOL (L95_STDCALL* const l95_imp_LockFileEx)(HANDLE, DWORD, DWORD, DWORD, DWORD, LPOVERLAPPED) __asm__("__imp__LockFileEx@24") = l95_LockFileEx;
BOOL (L95_STDCALL* const l95_imp_UnlockFileEx)(HANDLE, DWORD, DWORD, DWORD, LPOVERLAPPED) __asm__("__imp__UnlockFileEx@20") = l95_UnlockFileEx;
