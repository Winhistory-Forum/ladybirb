/* Win95 shims for SQLite's Win32 layer (SRW locks and GetTickCount64 are Vista+). */
#ifndef WIN95_SQLITE_SHIM_H
#define WIN95_SQLITE_SHIM_H
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#define InitializeSRWLock(p)              InitializeCriticalSection((LPCRITICAL_SECTION)(p))
#define AcquireSRWLockExclusive(p)        EnterCriticalSection((LPCRITICAL_SECTION)(p))
#define ReleaseSRWLockExclusive(p)        LeaveCriticalSection((LPCRITICAL_SECTION)(p))
#define TryAcquireSRWLockExclusive(p)    (EnterCriticalSection((LPCRITICAL_SECTION)(p)), TRUE)

static __inline unsigned __int64 GetTickCount64(void)
{
    return (unsigned __int64)GetTickCount();
}
#endif
