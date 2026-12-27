/*
 * Copyright (c) 2020, the SerenityOS developers.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Assertions.h>
#include <AK/Platform.h>
#include <AK/StackInfo.h>
#include <stdio.h>
#include <string.h>

#ifdef AK_OS_SERENITY
#    include <serenity.h>
#elif defined(AK_OS_LINUX) || defined(AK_LIBC_GLIBC) || defined(AK_OS_MACOS) || defined(AK_OS_IOS) || defined(AK_OS_NETBSD) || defined(AK_OS_SOLARIS) || defined(AK_OS_HAIKU)
#    include <pthread.h>
#    include <sys/resource.h>
#elif defined(AK_OS_FREEBSD) || defined(AK_OS_OPENBSD)
#    include <pthread.h>
#    include <pthread_np.h>
#elif defined(AK_OS_WINDOWS)
#    include <Windows.h>
// NOTE: Prevent clang-format from re-ordering this header order
#    include <Processthreadsapi.h>
#endif

namespace AK {

StackInfo::StackInfo()
{
#ifdef AK_OS_SERENITY
    if (get_stack_bounds(&m_base, &m_size) < 0) {
        perror("get_stack_bounds");
        VERIFY_NOT_REACHED();
    }
#elif defined(AK_OS_LINUX) or defined(AK_LIBC_GLIBC) or defined(AK_OS_FREEBSD) or defined(AK_OS_NETBSD) or defined(AK_OS_SOLARIS) or defined(AK_OS_HAIKU)
    int rc;
    pthread_attr_t attr;
    pthread_attr_init(&attr);

#    if defined(AK_OS_LINUX) or defined(AK_LIBC_GLIBC) or defined(AK_OS_HAIKU)
    if ((rc = pthread_getattr_np(pthread_self(), &attr)) != 0) {
        fprintf(stderr, "pthread_getattr_np: %s\n", strerror(rc));
        VERIFY_NOT_REACHED();
    }
#    else
    if ((rc = pthread_attr_get_np(pthread_self(), &attr)) != 0) {
        fprintf(stderr, "pthread_attr_get_np: %s\n", strerror(rc));
        VERIFY_NOT_REACHED();
    }
#    endif

    if ((rc = pthread_attr_getstack(&attr, (void**)&m_base, &m_size)) != 0) {
        fprintf(stderr, "pthread_attr_getstack: %s\n", strerror(rc));
        VERIFY_NOT_REACHED();
    }
    pthread_attr_destroy(&attr);
#elif defined(AK_OS_MACOS) || defined(AK_OS_IOS)
    // NOTE: !! On MacOS, pthread_get_stackaddr_np gives the TOP of the stack, not the bottom!
    FlatPtr top_of_stack = (FlatPtr)pthread_get_stackaddr_np(pthread_self());
    m_size = (size_t)pthread_get_stacksize_np(pthread_self());
    // https://github.com/rust-lang/rust/issues/43347#issuecomment-316783599
    // https://developer.apple.com/library/archive/qa/qa1419/_index.html
    //
    // MacOS seems inconsistent on what stack size is given for the main thread.
    // According to the Apple docs, default for main thread is 8MB, and default for
    // other threads is 512KB
    if (pthread_main_np() == 1) {
        // Apparently the main thread's stack size is not reported correctly on macOS
        // but we can use getrlimit to get the correct value.
        rlimit limit {};
        getrlimit(RLIMIT_STACK, &limit);
        if (limit.rlim_cur == RLIM_INFINITY) {
            m_size = 8 * MiB;
        } else {
            m_size = limit.rlim_cur;
        }
    }
    m_base = top_of_stack - m_size;
#elif defined(AK_OS_OPENBSD)
    int rc;
    stack_t thread_stack;
    if ((rc = pthread_stackseg_np(pthread_self(), &thread_stack)) != 0) {
        fprintf(stderr, "pthread_stackseg_np: %s\n", strerror(rc));
        VERIFY_NOT_REACHED();
    }
    FlatPtr top_of_stack = (FlatPtr)thread_stack.ss_sp;
    m_size = (size_t)thread_stack.ss_size;
    m_base = top_of_stack - m_size;
#elif defined(AK_OS_WINDOWS)
#    if defined(_WIN32_WINNT) && _WIN32_WINNT >= 0x0602
    ULONG_PTR low_limit = 0;
    ULONG_PTR high_limit = 0;
    GetCurrentThreadStackLimits(&low_limit, &high_limit);

    m_base = static_cast<FlatPtr>(low_limit);
    m_size = static_cast<size_t>(high_limit - low_limit);
#    elif defined(AK_OS_WIN95)
    // Windows 95: the TEB holds the stack top at FS:[0x04] ("Stack Base") and the current
    // growth boundary at FS:[0x08] ("Stack Limit"). The latter moves down as the stack commits
    // more pages (it was 16 KiB below the top when the VM was created and had moved another
    // 12 KiB down later), so it cannot be used to measure how much stack is left: doing so made
    // JS::VM::did_reach_stack_space_limit() fire with only ~12 KiB "free" on a 2 MiB stack.
    // Ask VirtualQuery() for the whole stack allocation instead; the lowest 16+3 pages of it
    // are a reserved floor the stack never grows into (same as OpenWatcom's
    // __init_stack_limits, which adds 4096 * (16 + 3) on Win95).
    unsigned long stack_top = 0;
    __asm__ __volatile__("movl %%fs:0x04, %0" : "=r"(stack_top));
    MEMORY_BASIC_INFORMATION mbi;
    char stack_probe = 0;
    if (VirtualQuery(static_cast<void const*>(&stack_probe), &mbi, sizeof(mbi)) != 0 && mbi.AllocationBase != nullptr) {
        auto allocation_base = reinterpret_cast<FlatPtr>(mbi.AllocationBase);
        m_base = allocation_base + 19 * 4096;
        if (m_base >= stack_top) // Pathological (tiny thread stack): fall back to the allocation base.
            m_base = allocation_base;
        m_size = static_cast<size_t>(stack_top - m_base);
    } else {
        unsigned long stack_limit = 0;
        __asm__ __volatile__("movl %%fs:0x08, %0" : "=r"(stack_limit));
        m_base = static_cast<FlatPtr>(stack_limit);
        m_size = static_cast<size_t>(stack_top - stack_limit);
    }
#    else
    // Windows NT 4 / 2000 / XP: the TEB holds the stack bounds at FS:[0x04] (base) and FS:[0x08] (limit).
    unsigned long stack_base = 0;
    unsigned long stack_limit = 0;
    __asm__ __volatile__("movl %%fs:0x04, %0" : "=r"(stack_base));
    __asm__ __volatile__("movl %%fs:0x08, %0" : "=r"(stack_limit));
    m_base = static_cast<FlatPtr>(stack_limit);
    m_size = static_cast<size_t>(stack_base - stack_limit);
#    endif
#else
#    pragma message "StackInfo not supported on this platform! Recursion checks and stack scans may not work properly"
    m_size = (size_t)~0;
    m_base = 0;
#endif

    m_top = m_base + m_size;

#if defined(AK_OS_LINUX) && !defined(AK_OS_ANDROID) && !defined(AK_LIBC_GLIBC)
    // Note: musl libc always gives the initial size of the main thread's stack
    if (getpid() == static_cast<pid_t>(gettid())) {
        rlimit limit;
        getrlimit(RLIMIT_STACK, &limit);
        rlim_t size = limit.rlim_cur;
        if (size == RLIM_INFINITY)
            size = 8 * 0x10000;
        // account for a guard page
        size -= static_cast<rlim_t>(sysconf(_SC_PAGESIZE));
        m_size = static_cast<size_t>(size);
        m_base = m_top - m_size;
    }
#endif
}

}
