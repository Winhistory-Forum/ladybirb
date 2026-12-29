/*
 * win95direct.c - direct-symbol aliases for Win95 shims.
 *
 * MinGW's import libraries define both the import pointer (__imp__Foo@N) and a
 * plain jump thunk (_Foo@N) for every exported Win32 function.  When another
 * object references the plain decorated name (as some OpenSSL/dav1d/sqlite/
 * LibMedia code does) the linker would pull the import-library member from
 * libkernel32.a etc. and then report a duplicate symbol against our __imp_
 * pointer.
 *
 * Defining the plain decorated name here (forwarding to the l95_* shim) keeps
 * the import library member from being pulled, so the executable imports
 * nothing that Windows 95 lacks.
 */
#include <windows.h>

#define L95_STDCALL __attribute__((stdcall))

/* kernel32: win95sync.c */
extern void L95_STDCALL l95_AcquireSRWLockExclusive(PSRWLOCK);
extern void L95_STDCALL l95_AcquireSRWLockShared(PSRWLOCK);
extern void L95_STDCALL l95_ReleaseSRWLockExclusive(PSRWLOCK);
extern void L95_STDCALL l95_ReleaseSRWLockShared(PSRWLOCK);

void L95_STDCALL l95_d_AcquireSRWLockExclusive(PSRWLOCK) __asm__("_AcquireSRWLockExclusive@4");
void L95_STDCALL l95_d_AcquireSRWLockExclusive(PSRWLOCK lock) { l95_AcquireSRWLockExclusive(lock); }
void L95_STDCALL l95_d_AcquireSRWLockShared(PSRWLOCK) __asm__("_AcquireSRWLockShared@4");
void L95_STDCALL l95_d_AcquireSRWLockShared(PSRWLOCK lock) { l95_AcquireSRWLockShared(lock); }
void L95_STDCALL l95_d_ReleaseSRWLockExclusive(PSRWLOCK) __asm__("_ReleaseSRWLockExclusive@4");
void L95_STDCALL l95_d_ReleaseSRWLockExclusive(PSRWLOCK lock) { l95_ReleaseSRWLockExclusive(lock); }
void L95_STDCALL l95_d_ReleaseSRWLockShared(PSRWLOCK) __asm__("_ReleaseSRWLockShared@4");
void L95_STDCALL l95_d_ReleaseSRWLockShared(PSRWLOCK lock) { l95_ReleaseSRWLockShared(lock); }

/* kernel32: win95extra.c */
extern BOOL L95_STDCALL l95_GetFileAttributesExW(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID);
extern BOOL L95_STDCALL l95_GetFileSizeEx(HANDLE, PLARGE_INTEGER);

BOOL L95_STDCALL l95_d_GetFileAttributesExW(LPCWSTR, GET_FILEEX_INFO_LEVELS, LPVOID) __asm__("_GetFileAttributesExW@12");
BOOL L95_STDCALL l95_d_GetFileAttributesExW(LPCWSTR name, GET_FILEEX_INFO_LEVELS level, LPVOID info)
{
    return l95_GetFileAttributesExW(name, level, info);
}
BOOL L95_STDCALL l95_d_GetFileSizeEx(HANDLE, PLARGE_INTEGER) __asm__("_GetFileSizeEx@8");
BOOL L95_STDCALL l95_d_GetFileSizeEx(HANDLE file, PLARGE_INTEGER size)
{
    return l95_GetFileSizeEx(file, size);
}

/* kernel32: win95compat.c */
extern HANDLE L95_STDCALL l95_CreateFileMappingW(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR);
extern DWORD L95_STDCALL l95_GetFullPathNameW(LPCWSTR, DWORD, LPWSTR, LPWSTR*);
extern BOOL L95_STDCALL l95_SetFilePointerEx(HANDLE, LARGE_INTEGER, PLARGE_INTEGER, DWORD);

HANDLE L95_STDCALL l95_d_CreateFileMappingW(HANDLE, LPSECURITY_ATTRIBUTES, DWORD, DWORD, DWORD, LPCWSTR) __asm__("_CreateFileMappingW@24");
HANDLE L95_STDCALL l95_d_CreateFileMappingW(HANDLE file, LPSECURITY_ATTRIBUTES sa, DWORD protect,
                                            DWORD maxhigh, DWORD maxlow, LPCWSTR name)
{
    return l95_CreateFileMappingW(file, sa, protect, maxhigh, maxlow, name);
}
DWORD L95_STDCALL l95_d_GetFullPathNameW(LPCWSTR, DWORD, LPWSTR, LPWSTR*) __asm__("_GetFullPathNameW@16");
DWORD L95_STDCALL l95_d_GetFullPathNameW(LPCWSTR name, DWORD size, LPWSTR buf, LPWSTR* filepart)
{
    return l95_GetFullPathNameW(name, size, buf, filepart);
}
BOOL L95_STDCALL l95_d_SetFilePointerEx(HANDLE, LARGE_INTEGER, PLARGE_INTEGER, DWORD) __asm__("_SetFilePointerEx@20");
BOOL L95_STDCALL l95_d_SetFilePointerEx(HANDLE h, LARGE_INTEGER distance, PLARGE_INTEGER newpos, DWORD method)
{
    return l95_SetFilePointerEx(h, distance, newpos, method);
}

/* avrt: win95extra.c (LibMedia's WASAPI backend calls these directly) */
extern HANDLE L95_STDCALL l95_AvSetMmThreadCharacteristicsW(LPCWSTR, LPDWORD);
extern BOOL L95_STDCALL l95_AvRevertMmThreadCharacteristics(HANDLE);

HANDLE L95_STDCALL l95_d_AvSetMmThreadCharacteristicsW(LPCWSTR, LPDWORD) __asm__("_AvSetMmThreadCharacteristicsW@8");
HANDLE L95_STDCALL l95_d_AvSetMmThreadCharacteristicsW(LPCWSTR name, LPDWORD index)
{
    return l95_AvSetMmThreadCharacteristicsW(name, index);
}
BOOL L95_STDCALL l95_d_AvRevertMmThreadCharacteristics(HANDLE) __asm__("_AvRevertMmThreadCharacteristics@4");
BOOL L95_STDCALL l95_d_AvRevertMmThreadCharacteristics(HANDLE handle)
{
    return l95_AvRevertMmThreadCharacteristics(handle);
}


/* kernel32: win95wide.c (sqlite's syscall table references the plain names) */
extern int L95_STDCALL l95_MultiByteToWideChar(UINT, DWORD, LPCSTR, int, LPWSTR, int);
extern int L95_STDCALL l95_WideCharToMultiByte(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL);
extern HANDLE L95_STDCALL l95_CreateFileW(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
extern BOOL L95_STDCALL l95_DeleteFileW(LPCWSTR);
extern DWORD L95_STDCALL l95_GetFileAttributesW(LPCWSTR);
extern DWORD L95_STDCALL l95_GetTempPathW(DWORD, LPWSTR);
extern UINT L95_STDCALL l95_GetDriveTypeW(LPCWSTR);
extern HMODULE L95_STDCALL l95_LoadLibraryW(LPCWSTR);
extern DWORD L95_STDCALL l95_FormatMessageW(DWORD, LPCVOID, DWORD, DWORD, LPWSTR, DWORD, void*);

int L95_STDCALL l95_d_MultiByteToWideChar(UINT, DWORD, LPCSTR, int, LPWSTR, int) __asm__("_MultiByteToWideChar@24");
int L95_STDCALL l95_d_MultiByteToWideChar(UINT cp, DWORD flags, LPCSTR src, int srclen, LPWSTR dst, int dstlen) { return l95_MultiByteToWideChar(cp, flags, src, srclen, dst, dstlen); }
int L95_STDCALL l95_d_WideCharToMultiByte(UINT, DWORD, LPCWSTR, int, LPSTR, int, LPCSTR, LPBOOL) __asm__("_WideCharToMultiByte@32");
int L95_STDCALL l95_d_WideCharToMultiByte(UINT cp, DWORD flags, LPCWSTR src, int srclen, LPSTR dst, int dstlen, LPCSTR defchar, LPBOOL used) { return l95_WideCharToMultiByte(cp, flags, src, srclen, dst, dstlen, defchar, used); }
HANDLE L95_STDCALL l95_d_CreateFileW(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE) __asm__("_CreateFileW@28");
HANDLE L95_STDCALL l95_d_CreateFileW(LPCWSTR n, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD d, DWORD f, HANDLE t) { return l95_CreateFileW(n, a, s, sa, d, f, t); }
BOOL L95_STDCALL l95_d_DeleteFileW(LPCWSTR) __asm__("_DeleteFileW@4");
BOOL L95_STDCALL l95_d_DeleteFileW(LPCWSTR n) { return l95_DeleteFileW(n); }
DWORD L95_STDCALL l95_d_GetFileAttributesW(LPCWSTR) __asm__("_GetFileAttributesW@4");
DWORD L95_STDCALL l95_d_GetFileAttributesW(LPCWSTR n) { return l95_GetFileAttributesW(n); }
DWORD L95_STDCALL l95_d_GetTempPathW(DWORD, LPWSTR) __asm__("_GetTempPathW@8");
DWORD L95_STDCALL l95_d_GetTempPathW(DWORD n, LPWSTR b) { return l95_GetTempPathW(n, b); }
UINT L95_STDCALL l95_d_GetDriveTypeW(LPCWSTR) __asm__("_GetDriveTypeW@4");
UINT L95_STDCALL l95_d_GetDriveTypeW(LPCWSTR r) { return l95_GetDriveTypeW(r); }
HMODULE L95_STDCALL l95_d_LoadLibraryW(LPCWSTR) __asm__("_LoadLibraryW@4");
HMODULE L95_STDCALL l95_d_LoadLibraryW(LPCWSTR n) { return l95_LoadLibraryW(n); }
DWORD L95_STDCALL l95_d_FormatMessageW(DWORD, LPCVOID, DWORD, DWORD, LPWSTR, DWORD, void*) __asm__("_FormatMessageW@28");
DWORD L95_STDCALL l95_d_FormatMessageW(DWORD f, LPCVOID s, DWORD id, DWORD l, LPWSTR b, DWORD sz, void* a) { return l95_FormatMessageW(f, s, id, l, b, sz, a); }

/* kernel32: win95wide.c I/O shims (sqlite's syscall table references the plain names) */
extern BOOL L95_STDCALL l95_ReadFile(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
extern BOOL L95_STDCALL l95_WriteFile(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED);
extern BOOL L95_STDCALL l95_LockFileEx(HANDLE, DWORD, DWORD, DWORD, DWORD, LPOVERLAPPED);
extern BOOL L95_STDCALL l95_UnlockFileEx(HANDLE, DWORD, DWORD, DWORD, LPOVERLAPPED);

BOOL L95_STDCALL l95_d_ReadFile(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED) __asm__("_ReadFile@20");
BOOL L95_STDCALL l95_d_ReadFile(HANDLE h, LPVOID b, DWORD n, LPDWORD nr, LPOVERLAPPED ov) { return l95_ReadFile(h, b, n, nr, ov); }
BOOL L95_STDCALL l95_d_WriteFile(HANDLE, LPCVOID, DWORD, LPDWORD, LPOVERLAPPED) __asm__("_WriteFile@20");
BOOL L95_STDCALL l95_d_WriteFile(HANDLE h, LPCVOID b, DWORD n, LPDWORD nw, LPOVERLAPPED ov) { return l95_WriteFile(h, b, n, nw, ov); }
BOOL L95_STDCALL l95_d_LockFileEx(HANDLE, DWORD, DWORD, DWORD, DWORD, LPOVERLAPPED) __asm__("_LockFileEx@24");
BOOL L95_STDCALL l95_d_LockFileEx(HANDLE h, DWORD f, DWORD r, DWORD lo, DWORD hi, LPOVERLAPPED ov) { return l95_LockFileEx(h, f, r, lo, hi, ov); }
BOOL L95_STDCALL l95_d_UnlockFileEx(HANDLE, DWORD, DWORD, DWORD, LPOVERLAPPED) __asm__("_UnlockFileEx@20");
BOOL L95_STDCALL l95_d_UnlockFileEx(HANDLE h, DWORD r, DWORD lo, DWORD hi, LPOVERLAPPED ov) { return l95_UnlockFileEx(h, r, lo, hi, ov); }
