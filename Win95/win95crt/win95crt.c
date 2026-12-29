/*
 * win95crt.c - CRT compatibility shims for the i686 Ladybird build on MSVCRT40.
 *
 * Windows 95 OSR2 ships MSVCRT40.DLL (the Visual C++ 4.x CRT), not msvcrt.dll.
 * The import library (/workspace/port/win95crt/libmsvcrt.a) is generated from
 * msvcrt40.def so every CRT import resolves against MSVCRT40.  MinGW-w64's
 * libmsvcrt.a normally also carries C99/UCRT fallbacks (trunc, strnlen, ...);
 * those live in libmsvcrtfb.a (extracted from libmsvcrt.a).
 *
 * This file only provides the handful of entry points neither MSVCRT40 nor
 * libmsvcrtfb.a exports, but which the Ladybird code references:
 *   - _mkgmtime32  (AK::Time uses timegm -> _mkgmtime -> _mkgmtime32)
 *   - _putenv_s    (LibCore::Environment::set/unset)
 */
#include <windows.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern int __cdecl _putenv(const char*);

/* --- _mkgmtime32 -------------------------------------------------------
 * Convert a UTC struct tm to time_t.  MSVCRT40 only has _mktime32 (local
 * time); the gmtime counterpart was added in VC5 (msvcrt.dll). */
static long long win95_days_from_civil(long long y, unsigned m, unsigned d)
{
    long long era;
    unsigned yoe, doy, doe;

    y -= m <= 2;
    era = (y >= 0 ? y : y - 399) / 400;
    yoe = (unsigned)(y - era * 400);
    doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + (long long)doe - 719468;
}

time_t _mkgmtime32(struct tm* tm)
{
    long long year, mon, yadjust, days, secs;

    if (!tm)
        return (time_t)-1;

    /* Normalise out-of-range months the same way mktime does. */
    mon = tm->tm_mon;
    yadjust = mon / 12;
    if (mon % 12 < 0)
        yadjust--;
    mon -= yadjust * 12;
    year = (long long)tm->tm_year + 1900 + yadjust;

    days = win95_days_from_civil(year, (unsigned)(mon + 1), 1);
    days += tm->tm_mday - 1;
    secs = days * 86400LL + (long long)tm->tm_hour * 3600 + (long long)tm->tm_min * 60 + tm->tm_sec;

    /* timegm() also normalises the struct; fill it back in from the result. */
    {
        __time32_t t32 = (__time32_t)secs;
        struct tm* g = _gmtime32(&t32);
        if (g)
            *tm = *g;
    }

    if (secs < (long long)LONG_MIN || secs > (long long)LONG_MAX)
        return (time_t)-1;
    return (time_t)secs;
}

/* --- _putenv_s --------------------------------------------------------- */
int _putenv_s(const char* varname, const char* value)
{
    size_t n, m;
    char* buf;
    int rc;

    if (!varname || !*varname || strchr(varname, '='))
        return EINVAL;
    n = strlen(varname);
    m = value ? strlen(value) : 0;
    buf = (char*)malloc(n + 1 + m + 1);
    if (!buf)
        return ENOMEM;
    memcpy(buf, varname, n);
    buf[n] = '=';
    if (m)
        memcpy(buf + n + 1, value, m);
    buf[n + 1 + m] = 0;
    rc = _putenv(buf);
    free(buf);
    if (rc != 0)
        return errno ? errno : EINVAL;
    return 0;
}

/* --- _i64toa / _ui64toa ------------------------------------------------
 * SDL3's SDL_string.c uses these (MSVCRT40 only has the 32-bit _ltoa). */
char* _ui64toa(unsigned __int64 value, char* buffer, int radix)
{
    static const char digits[] = "0123456789abcdefghijklmnopqrstuvwxyz";
    char tmp[72];
    int i = 0, j = 0;

    if (radix < 2 || radix > 36)
        radix = 10;
    if (value == 0)
        tmp[i++] = '0';
    while (value) {
        tmp[i++] = digits[value % radix];
        value /= radix;
    }
    while (i > 0)
        buffer[j++] = tmp[--i];
    buffer[j] = 0;
    return buffer;
}

char* _i64toa(__int64 value, char* buffer, int radix)
{
    if (radix == 10 && value < 0) {
        /* negate without overflow for INT64_MIN */
        unsigned __int64 u = (unsigned __int64)(-(value + 1)) + 1;
        buffer[0] = '-';
        _ui64toa(u, buffer + 1, radix);
        return buffer;
    }
    return _ui64toa((unsigned __int64)value, buffer, radix);
}

/* --- rand_s --------------------------------------------------------------
 * libstdc++'s std::random_device uses rand_s.  MinGW's fallback loads
 * advapi32's SystemFunction036 (NT only), so it fails on Win95.  Use a
 * simple seeded LCG instead (same approach as ladybird95). */
int rand_s(unsigned int* value)
{
    static unsigned int state = 0;

    if (!value)
        return 22;
    if (state == 0)
        state = (unsigned int)GetTickCount() ^ ((unsigned int)GetCurrentProcessId() << 16) | 1u;
    state = state * 1664525u + 1013904223u;
    *value = state ^ (state >> 16);
    return 0;
}

/* --- _lock / _unlock ---------------------------------------------------
 * MSVCRT40 has no stream locking (VC5+); MinGW's stdio helpers call these. */
static CRITICAL_SECTION l95_stdio_lock;
static LONG l95_stdio_lock_ready;

void _lock(FILE* f)
{
    (void)f;
    if (InterlockedIncrement(&l95_stdio_lock_ready) == 1)
        InitializeCriticalSection(&l95_stdio_lock);
    EnterCriticalSection(&l95_stdio_lock);
}

void _unlock(FILE* f)
{
    (void)f;
    LeaveCriticalSection(&l95_stdio_lock);
}

/* --- isprint ----------------------------------------------------------
 * mingw-w64's msvcrt40.def drops isprint (MSVCRT40's version mishandles
 * TAB, 0x09); the comment there says it is "replaced by emu".  This is
 * that emulation. */
int __cdecl isprint(int c)
{
    return c >= 0x20 && c <= 0x7e;
}

/* Import pointers: MinGW headers declare these __declspec(dllimport). */
int (__cdecl* const win95_imp_putenv_s)(const char*, const char*) __asm__("__imp___putenv_s") = _putenv_s;
__time32_t (__cdecl* const win95_imp_mkgmtime32)(struct tm*) __asm__("__imp___mkgmtime32") = _mkgmtime32;
char* (__cdecl* const win95_imp_i64toa)(__int64, char*, int) __asm__("__imp___i64toa") = _i64toa;
char* (__cdecl* const win95_imp_ui64toa)(unsigned __int64, char*, int) __asm__("__imp___ui64toa") = _ui64toa;
int (__cdecl* const win95_imp_rand_s)(unsigned int*) __asm__("__imp__rand_s") = rand_s;
int (__cdecl* const win95_imp_isprint)(int) __asm__("__imp__isprint") = isprint;
