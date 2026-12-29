/*
 * win95sync.c - post-Win95 synchronization primitives for the Windows 95
 * OSR2 build of Ladybird.
 *
 * The Ladybird binaries pull these in from OpenSSL (SRW locks, CONDITION_VARIABLE,
 * fibers for ASYNC jobs), dav1d (SRW + CONDITION_VARIABLE + INIT_ONCE), ffmpeg
 * (SRW + CONDITION_VARIABLE + INIT_ONCE), SDL3 (SRW rwlocks) and sqlite3
 * (SRWLOCK mutexes).  Windows 95 kernel32 exports none of them, so we build
 * them out of what Win95 has: CRITICAL_SECTION, events, TLS and VirtualAlloc.
 *
 * SRWLOCK / CONDITION_VARIABLE / INIT_ONCE are single-word (4-byte) structs on
 * i386.  We store a lazily allocated pointer to our own state in that word,
 * using an inline lock/cmpxchg (Win95 has no InterlockedCompareExchange).
 * Shared SRW acquisitions are treated as exclusive (correct, just serialised).
 */
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#define L95_STDCALL __attribute__((stdcall))

/* Win95 has no InterlockedCompareExchange. */
static LONG l95_cmpxchg(volatile LONG* target, LONG exchange, LONG comparand)
{
    LONG old = comparand;
    __asm__ __volatile__("lock; cmpxchgl %2, %1"
                         : "+a"(old), "+m"(*target)
                         : "r"(exchange)
                         : "memory");
    return old;
}

extern BOOL L95_STDCALL l95_TryEnterCriticalSection(LPCRITICAL_SECTION cs);

/* ======================================================================== */
/* Slim reader/writer locks                                                 */
/* ======================================================================== */

typedef struct l95_srw_lock {
    CRITICAL_SECTION cs;
} l95_srw_lock;

static l95_srw_lock* l95_srw_get(PSRWLOCK lock)
{
    LONG v = *(volatile LONG*)lock;
    l95_srw_lock* s;
    LONG old;

    if (v != 0)
        return (l95_srw_lock*)(DWORD_PTR)v;

    s = (l95_srw_lock*)malloc(sizeof(*s));
    if (!s)
        return NULL;
    InitializeCriticalSection(&s->cs);
    old = l95_cmpxchg((volatile LONG*)lock, (LONG)(DWORD_PTR)s, 0);
    if (old != 0) {
        DeleteCriticalSection(&s->cs);
        free(s);
        return (l95_srw_lock*)(DWORD_PTR)old;
    }
    return s;
}

L95_STDCALL void l95_InitializeSRWLock(PSRWLOCK lock)
{
    if (lock)
        *(volatile LONG*)lock = 0;
}

L95_STDCALL void l95_AcquireSRWLockExclusive(PSRWLOCK lock)
{
    l95_srw_lock* s = l95_srw_get(lock);
    if (s)
        EnterCriticalSection(&s->cs);
}

L95_STDCALL void l95_AcquireSRWLockShared(PSRWLOCK lock)
{
    l95_srw_lock* s = l95_srw_get(lock);
    if (s)
        EnterCriticalSection(&s->cs);
}

L95_STDCALL void l95_ReleaseSRWLockExclusive(PSRWLOCK lock)
{
    l95_srw_lock* s = l95_srw_get(lock);
    if (s)
        LeaveCriticalSection(&s->cs);
}

L95_STDCALL void l95_ReleaseSRWLockShared(PSRWLOCK lock)
{
    l95_srw_lock* s = l95_srw_get(lock);
    if (s)
        LeaveCriticalSection(&s->cs);
}

L95_STDCALL BOOLEAN l95_TryAcquireSRWLockExclusive(PSRWLOCK lock)
{
    l95_srw_lock* s = l95_srw_get(lock);
    if (!s)
        return FALSE;
    return l95_TryEnterCriticalSection(&s->cs) ? TRUE : FALSE;
}

L95_STDCALL BOOLEAN l95_TryAcquireSRWLockShared(PSRWLOCK lock)
{
    return l95_TryAcquireSRWLockExclusive(lock);
}

/* ======================================================================== */
/* Condition variables                                                      */
/* ======================================================================== */

typedef struct l95_cv_waiter {
    HANDLE event;
    struct l95_cv_waiter* next;
} l95_cv_waiter;

typedef struct l95_cv_state {
    CRITICAL_SECTION cs;
    l95_cv_waiter* head;
} l95_cv_state;

static l95_cv_state* l95_cv_get(PCONDITION_VARIABLE cv)
{
    LONG v = *(volatile LONG*)cv;
    l95_cv_state* s;
    LONG old;

    if (v != 0)
        return (l95_cv_state*)(DWORD_PTR)v;

    s = (l95_cv_state*)calloc(1, sizeof(*s));
    if (!s)
        return NULL;
    InitializeCriticalSection(&s->cs);
    old = l95_cmpxchg((volatile LONG*)cv, (LONG)(DWORD_PTR)s, 0);
    if (old != 0) {
        DeleteCriticalSection(&s->cs);
        free(s);
        return (l95_cv_state*)(DWORD_PTR)old;
    }
    return s;
}

L95_STDCALL void l95_InitializeConditionVariable(PCONDITION_VARIABLE cv)
{
    if (cv)
        *(volatile LONG*)cv = 0;
}

static void l95_cv_unlink_locked(l95_cv_state* cv, l95_cv_waiter* w)
{
    l95_cv_waiter** pp = &cv->head;
    while (*pp) {
        if (*pp == w) {
            *pp = w->next;
            return;
        }
        pp = &(*pp)->next;
    }
}

static BOOL l95_cv_wait(PCONDITION_VARIABLE cvp, PCRITICAL_SECTION leave_cs, PSRWLOCK leave_srw, DWORD timeout)
{
    l95_cv_state* cv = l95_cv_get(cvp);
    l95_srw_lock* srw = NULL;
    l95_cv_waiter w;
    DWORD r;

    if (!cv) {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    if (leave_srw) {
        srw = l95_srw_get(leave_srw);
        if (!srw) {
            SetLastError(ERROR_OUTOFMEMORY);
            return FALSE;
        }
    }

    w.event = CreateEventA(NULL, FALSE, FALSE, NULL);
    if (!w.event) {
        SetLastError(ERROR_OUTOFMEMORY);
        return FALSE;
    }
    w.next = NULL;

    EnterCriticalSection(&cv->cs);
    w.next = cv->head;
    cv->head = &w;
    LeaveCriticalSection(&cv->cs);

    if (leave_cs)
        LeaveCriticalSection(leave_cs);
    else if (srw)
        LeaveCriticalSection(&srw->cs);

    r = WaitForSingleObject(w.event, timeout);

    EnterCriticalSection(&cv->cs);
    l95_cv_unlink_locked(cv, &w);
    LeaveCriticalSection(&cv->cs);
    CloseHandle(w.event);

    if (leave_cs)
        EnterCriticalSection(leave_cs);
    else if (srw)
        EnterCriticalSection(&srw->cs);

    if (r == WAIT_OBJECT_0)
        return TRUE;
    if (r == WAIT_TIMEOUT) {
        SetLastError(ERROR_TIMEOUT);
        return FALSE;
    }
    SetLastError(ERROR_INVALID_HANDLE);
    return FALSE;
}

L95_STDCALL BOOL l95_SleepConditionVariableCS(PCONDITION_VARIABLE cv, PCRITICAL_SECTION cs, DWORD timeout)
{
    return l95_cv_wait(cv, cs, NULL, timeout);
}

L95_STDCALL BOOL l95_SleepConditionVariableSRW(PCONDITION_VARIABLE cv, PSRWLOCK srw, DWORD timeout, ULONG flags)
{
    (void)flags; /* shared and exclusive are both backed by one recursive CS */
    return l95_cv_wait(cv, NULL, srw, timeout);
}

L95_STDCALL void l95_WakeConditionVariable(PCONDITION_VARIABLE cvp)
{
    l95_cv_state* cv = l95_cv_get(cvp);
    l95_cv_waiter* w;

    if (!cv)
        return;
    EnterCriticalSection(&cv->cs);
    w = cv->head;
    if (w) {
        cv->head = w->next;
        SetEvent(w->event); /* while holding cv->cs so the waiter cannot close it */
    }
    LeaveCriticalSection(&cv->cs);
}

L95_STDCALL void l95_WakeAllConditionVariable(PCONDITION_VARIABLE cvp)
{
    l95_cv_state* cv = l95_cv_get(cvp);
    l95_cv_waiter* w;

    if (!cv)
        return;
    EnterCriticalSection(&cv->cs);
    while ((w = cv->head) != NULL) {
        cv->head = w->next;
        SetEvent(w->event);
    }
    LeaveCriticalSection(&cv->cs);
}

/* ======================================================================== */
/* INIT_ONCE                                                                */
/* ======================================================================== */

typedef struct l95_once_state {
    volatile LONG state; /* 0 = initialising, 1 = done */
    LPVOID context;
    HANDLE event;        /* manual-reset, signalled when complete */
    CRITICAL_SECTION cs;
} l95_once_state;

static l95_once_state* l95_once_get(LPINIT_ONCE once)
{
    for (;;) {
        LONG v = *(volatile LONG*)once;
        l95_once_state* s;
        LONG old;

        if (v == -1) { /* another thread is allocating the state */
            Sleep(0);
            continue;
        }
        if (v != 0)
            return (l95_once_state*)(DWORD_PTR)v;

        if (l95_cmpxchg((volatile LONG*)once, -1, 0) != 0)
            continue;

        s = (l95_once_state*)calloc(1, sizeof(*s));
        if (!s) {
            *(volatile LONG*)once = 0;
            return NULL;
        }
        InitializeCriticalSection(&s->cs);
        s->event = CreateEventA(NULL, TRUE, FALSE, NULL);
        s->state = 0;
        old = l95_cmpxchg((volatile LONG*)once, (LONG)(DWORD_PTR)s, -1);
        if (old != -1) { /* should not happen */
            DeleteCriticalSection(&s->cs);
            free(s);
            if (old != 0 && old != -1)
                return (l95_once_state*)(DWORD_PTR)old;
            continue;
        }
        return s;
    }
}

L95_STDCALL BOOL l95_InitOnceBeginInitialize(LPINIT_ONCE once, DWORD flags, PBOOL pending, LPVOID* context)
{
    for (;;) {
        LONG v;
        l95_once_state* s;

        if (!once || !pending) {
            SetLastError(ERROR_INVALID_PARAMETER);
            return FALSE;
        }

        v = *(volatile LONG*)once;
        if (v == 0 || v == -1) {
            if (flags & INIT_ONCE_CHECK_ONLY) {
                *pending = TRUE;
                return TRUE;
            }
        }

        s = l95_once_get(once);
        if (!s) {
            SetLastError(ERROR_OUTOFMEMORY);
            return FALSE;
        }

        if (flags & INIT_ONCE_CHECK_ONLY) {
            if (s->state == 1) {
                *pending = FALSE;
                if (context)
                    *context = s->context;
            } else {
                *pending = TRUE;
            }
            return TRUE;
        }

        if (l95_cmpxchg(&s->state, -1, 0) == 0) {
            *pending = TRUE; /* caller runs the init routine, then InitOnceComplete */
            return TRUE;
        }
        if (s->state == 1) {
            *pending = FALSE;
            if (context)
                *context = s->context;
            return TRUE;
        }
        /* another thread is initialising right now */
        WaitForSingleObject(s->event, INFINITE);
    }
}

L95_STDCALL BOOL l95_InitOnceComplete(LPINIT_ONCE once, DWORD flags, LPVOID context)
{
    l95_once_state* s;

    (void)flags;
    if (!once) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    s = (l95_once_state*)(DWORD_PTR)*(volatile LONG*)once;
    if (!s) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    if (l95_cmpxchg(&s->state, 1, -1) != -1) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    s->context = context;
    InterlockedExchange(&s->state, 1);
    SetEvent(s->event);
    return TRUE;
}

/* ======================================================================== */
/* Fibers (OpenSSL ASYNC dispatcher uses them; Win95 has none)              */
/* ======================================================================== */

typedef struct l95_fiber {
    void* regs[6];              /* ebx, esi, edi, ebp, esp, eip */
    unsigned char fpu[112];     /* fnsave area (108 bytes) */
    void* stack_base;
    SIZE_T stack_size;
    LPFIBER_START_ROUTINE start;
    PVOID param;
    int converted;              /* created by ConvertThreadToFiberEx */
} l95_fiber;

static DWORD l95_fiber_tls = TLS_OUT_OF_INDEXES;

static DWORD l95_fiber_get_tls(void)
{
    DWORD idx;
    if (l95_fiber_tls != TLS_OUT_OF_INDEXES)
        return l95_fiber_tls;
    idx = TlsAlloc();
    if (idx == TLS_OUT_OF_INDEXES)
        return TLS_OUT_OF_INDEXES;
    if (l95_cmpxchg((volatile LONG*)&l95_fiber_tls, (LONG)idx, (LONG)TLS_OUT_OF_INDEXES) != (LONG)TLS_OUT_OF_INDEXES) {
        TlsFree(idx);
        return l95_fiber_tls;
    }
    return idx;
}

static l95_fiber* l95_fiber_current(void)
{
    DWORD idx = l95_fiber_tls;
    if (idx == TLS_OUT_OF_INDEXES)
        return NULL;
    return (l95_fiber*)TlsGetValue(idx);
}

static void l95_fpu_save(void* buf)
{
    __asm__ __volatile__("fnsave (%0)" : : "r"(buf) : "memory");
}

static void l95_fpu_restore(const void* buf)
{
    __asm__ __volatile__("frstor (%0)" : : "r"(buf) : "memory");
}

static void l95_fpu_capture(void* buf)
{
    unsigned char tmp[112];
    l95_fpu_save(tmp);
    l95_fpu_restore(tmp);
    memcpy(buf, tmp, 108);
}

/* Save callee-saved registers + stack pointer + return address of this call
 * into from[0..5], then restore to[] and jump into it.  esp is saved already
 * popped (caller's esp), so resuming simply jumps to the saved return address. */
extern void l95_fiber_switch(void** from, void* to) __attribute__((naked));
void l95_fiber_switch(void** from, void* to)
{
    __asm__(
        "movl 4(%esp), %eax\n\t"
        "movl %ebx, 0(%eax)\n\t"
        "movl %esi, 4(%eax)\n\t"
        "movl %edi, 8(%eax)\n\t"
        "movl %ebp, 12(%eax)\n\t"
        "leal 4(%esp), %ecx\n\t"
        "movl %ecx, 16(%eax)\n\t"
        "movl (%esp), %ecx\n\t"
        "movl %ecx, 20(%eax)\n\t"
        "movl 8(%esp), %eax\n\t"
        "movl 0(%eax), %ebx\n\t"
        "movl 4(%eax), %esi\n\t"
        "movl 8(%eax), %edi\n\t"
        "movl 12(%eax), %ebp\n\t"
        "movl 20(%eax), %ecx\n\t"
        "movl 16(%eax), %esp\n\t"
        "jmp *%ecx\n\t");
}

static void CALLBACK l95_fiber_entry(void* arg)
{
    l95_fiber* f = (l95_fiber*)arg;
    f->start(f->param);
    ExitThread(0);
}

L95_STDCALL LPVOID l95_CreateFiberEx(SIZE_T commit, SIZE_T reserve, DWORD flags, LPFIBER_START_ROUTINE start, LPVOID param)
{
    l95_fiber* f;
    SIZE_T size;
    DWORD* sp;

    (void)flags;
    if (!start) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return NULL;
    }
    size = reserve ? reserve : (commit ? commit : (256 * 1024));
    if (size < 64 * 1024)
        size = 64 * 1024;
    size &= ~15u;

    f = (l95_fiber*)calloc(1, sizeof(*f));
    if (!f) {
        SetLastError(ERROR_OUTOFMEMORY);
        return NULL;
    }
    f->stack_base = VirtualAlloc(NULL, size, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    if (!f->stack_base) {
        free(f);
        return NULL;
    }
    f->stack_size = size;
    f->start = start;
    f->param = param;
    l95_fpu_capture(f->fpu);

    sp = (DWORD*)(((DWORD_PTR)f->stack_base + size - 16) & ~(DWORD_PTR)15) - 3;
    sp[0] = 0;                                 /* dummy return address */
    sp[1] = (DWORD)(DWORD_PTR)f;               /* parameter */
    f->regs[4] = (void*)sp;                    /* esp at l95_fiber_entry */
    f->regs[5] = (void*)&l95_fiber_entry;      /* eip */
    return f;
}

L95_STDCALL LPVOID l95_ConvertThreadToFiberEx(LPVOID param, DWORD flags)
{
    DWORD idx;
    l95_fiber* f;

    (void)param;
    (void)flags;
    idx = l95_fiber_get_tls();
    if (idx == TLS_OUT_OF_INDEXES)
        return NULL;
    if (TlsGetValue(idx))
        return NULL; /* already a fiber */

    f = (l95_fiber*)calloc(1, sizeof(*f));
    if (!f)
        return NULL;
    f->converted = 1;
    l95_fpu_capture(f->fpu);
    TlsSetValue(idx, f);
    return f;
}

L95_STDCALL BOOL l95_ConvertFiberToThread(void)
{
    l95_fiber* f = l95_fiber_current();
    DWORD idx = l95_fiber_tls;

    if (!f || !f->converted) {
        SetLastError(ERROR_INVALID_PARAMETER);
        return FALSE;
    }
    TlsSetValue(idx, NULL);
    free(f);
    return TRUE;
}

L95_STDCALL void l95_SwitchToFiber(LPVOID target)
{
    l95_fiber* to = (l95_fiber*)target;
    l95_fiber* cur = l95_fiber_current();
    DWORD idx = l95_fiber_tls;

    if (!to)
        return;
    if (!cur) {
        /* Thread was never converted; convert it on the fly like Win32 would fail. */
        SetLastError(ERROR_INVALID_PARAMETER);
        return;
    }
    if (cur == to)
        return;

    l95_fpu_save(cur->fpu);
    TlsSetValue(idx, to); /* no x87-using call after frstor */
    l95_fpu_restore(to->fpu);
    l95_fiber_switch(cur->regs, to->regs);
    /* Control returns here when another fiber switches back to cur.  The
     * switching code restored cur's FPU state before jumping, so nothing
     * more to do. */
}

L95_STDCALL void l95_DeleteFiber(LPVOID fiber)
{
    l95_fiber* f = (l95_fiber*)fiber;
    l95_fiber* cur = l95_fiber_current();

    if (!f)
        return;
    if (f == cur) {
        DWORD idx = l95_fiber_tls;
        TlsSetValue(idx, NULL);
        if (f->stack_base)
            VirtualFree(f->stack_base, 0, MEM_RELEASE);
        free(f);
        ExitThread(0);
        return;
    }
    if (f->stack_base)
        VirtualFree(f->stack_base, 0, MEM_RELEASE);
    free(f);
}

/* ======================================================================== */
/* dllimport pointers                                                       */
/* ======================================================================== */

void (L95_STDCALL* const l95_imp_InitializeSRWLock)(PSRWLOCK) __asm__("__imp__InitializeSRWLock@4") = l95_InitializeSRWLock;
void (L95_STDCALL* const l95_imp_AcquireSRWLockExclusive)(PSRWLOCK) __asm__("__imp__AcquireSRWLockExclusive@4") = l95_AcquireSRWLockExclusive;
void (L95_STDCALL* const l95_imp_AcquireSRWLockShared)(PSRWLOCK) __asm__("__imp__AcquireSRWLockShared@4") = l95_AcquireSRWLockShared;
void (L95_STDCALL* const l95_imp_ReleaseSRWLockExclusive)(PSRWLOCK) __asm__("__imp__ReleaseSRWLockExclusive@4") = l95_ReleaseSRWLockExclusive;
void (L95_STDCALL* const l95_imp_ReleaseSRWLockShared)(PSRWLOCK) __asm__("__imp__ReleaseSRWLockShared@4") = l95_ReleaseSRWLockShared;
BOOLEAN (L95_STDCALL* const l95_imp_TryAcquireSRWLockExclusive)(PSRWLOCK) __asm__("__imp__TryAcquireSRWLockExclusive@4") = l95_TryAcquireSRWLockExclusive;
BOOLEAN (L95_STDCALL* const l95_imp_TryAcquireSRWLockShared)(PSRWLOCK) __asm__("__imp__TryAcquireSRWLockShared@4") = l95_TryAcquireSRWLockShared;
void (L95_STDCALL* const l95_imp_InitializeConditionVariable)(PCONDITION_VARIABLE) __asm__("__imp__InitializeConditionVariable@4") = l95_InitializeConditionVariable;
BOOL (L95_STDCALL* const l95_imp_SleepConditionVariableCS)(PCONDITION_VARIABLE, PCRITICAL_SECTION, DWORD) __asm__("__imp__SleepConditionVariableCS@12") = l95_SleepConditionVariableCS;
BOOL (L95_STDCALL* const l95_imp_SleepConditionVariableSRW)(PCONDITION_VARIABLE, PSRWLOCK, DWORD, ULONG) __asm__("__imp__SleepConditionVariableSRW@16") = l95_SleepConditionVariableSRW;
void (L95_STDCALL* const l95_imp_WakeConditionVariable)(PCONDITION_VARIABLE) __asm__("__imp__WakeConditionVariable@4") = l95_WakeConditionVariable;
void (L95_STDCALL* const l95_imp_WakeAllConditionVariable)(PCONDITION_VARIABLE) __asm__("__imp__WakeAllConditionVariable@4") = l95_WakeAllConditionVariable;
BOOL (L95_STDCALL* const l95_imp_InitOnceBeginInitialize)(LPINIT_ONCE, DWORD, PBOOL, LPVOID*) __asm__("__imp__InitOnceBeginInitialize@16") = l95_InitOnceBeginInitialize;
BOOL (L95_STDCALL* const l95_imp_InitOnceComplete)(LPINIT_ONCE, DWORD, LPVOID) __asm__("__imp__InitOnceComplete@12") = l95_InitOnceComplete;
LPVOID (L95_STDCALL* const l95_imp_CreateFiberEx)(SIZE_T, SIZE_T, DWORD, LPFIBER_START_ROUTINE, LPVOID) __asm__("__imp__CreateFiberEx@20") = l95_CreateFiberEx;
LPVOID (L95_STDCALL* const l95_imp_ConvertThreadToFiberEx)(LPVOID, DWORD) __asm__("__imp__ConvertThreadToFiberEx@8") = l95_ConvertThreadToFiberEx;
BOOL (L95_STDCALL* const l95_imp_ConvertFiberToThread)(void) __asm__("__imp__ConvertFiberToThread@0") = l95_ConvertFiberToThread;
void (L95_STDCALL* const l95_imp_SwitchToFiber)(LPVOID) __asm__("__imp__SwitchToFiber@4") = l95_SwitchToFiber;
void (L95_STDCALL* const l95_imp_DeleteFiber)(LPVOID) __asm__("__imp__DeleteFiber@4") = l95_DeleteFiber;
