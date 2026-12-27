/*
 * Copyright (c) 2023, Andreas Kling <andreas@ladybird.org>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 *
 * Windows 95 event loop: Winsock select() for notifiers, a loopback socketpair for wake(),
 * and MonotonicTime-based timers. Replaces the Windows 10 IOCP/Nt wait-completion-packet loop.
 */

#include <AK/EnumBits.h>
#include <AK/HashMap.h>
#include <AK/NonnullOwnPtr.h>
#include <AK/Optional.h>
#include <AK/Time.h>
#include <AK/Vector.h>
#include <AK/WeakPtr.h>
#include <LibCore/Event.h>
#include <LibCore/EventLoopImplementationWindows.h>
#include <LibCore/EventReceiver.h>
#include <LibCore/Notifier.h>
#include <LibCore/SocketAddress.h>
#include <LibCore/System.h>
#include <LibCore/ThreadEventQueue.h>

#include <winsock2.h>
#include <windows.h>

namespace Core {

namespace {

struct TimerEntry {
    TimerEntry(WeakPtr<EventReceiver> owner, MonotonicTime due, AK::Duration interval, bool should_reload)
        : owner(move(owner))
        , due(due)
        , interval(interval)
        , should_reload(should_reload)
    {
    }

    WeakPtr<EventReceiver> owner;
    MonotonicTime due;
    AK::Duration interval;
    bool should_reload { false };
};

struct ThreadData {
    static ThreadData& the()
    {
        static thread_local OwnPtr<ThreadData> data;
        if (!data)
            data = make<ThreadData>();
        return *data;
    }

    ThreadData()
    {
        int sv[2] = { -1, -1 };
        auto result = Core::System::socketpair(AF_LOCAL, SOCK_STREAM, 0, sv);
        if (result.is_error()) {
            dbgln("Failed to create event loop wake socketpair: {}", result.error());
            VERIFY_NOT_REACHED();
        }
        wake_read = sv[0];
        wake_write = sv[1];

        // Both ends are used with non-blocking semantics: pump() drains wake_read until it would
        // block, and wake() must never block a thread that just wants to poke the event loop.
        u_long enabled = 1;
        (void)::ioctlsocket(static_cast<SOCKET>(wake_read), FIONBIO, &enabled);
        (void)::ioctlsocket(static_cast<SOCKET>(wake_write), FIONBIO, &enabled);
    }

    HashMap<intptr_t, NonnullOwnPtr<TimerEntry>> timers;
    Vector<Notifier*> notifiers;
    int wake_read { -1 };
    int wake_write { -1 };
};

}

EventLoopImplementationWindows::EventLoopImplementationWindows() = default;
EventLoopImplementationWindows::~EventLoopImplementationWindows() = default;

int EventLoopImplementationWindows::exec()
{
    for (;;) {
        if (m_exit_requested)
            return m_exit_code;
        pump(PumpMode::WaitForEvents);
    }
    VERIFY_NOT_REACHED();
}

size_t EventLoopImplementationWindows::pump(PumpMode pump_mode)
{
    auto& event_queue = ThreadEventQueue::current();
    auto& thread_data = ThreadData::the();

    bool has_pending_events = event_queue.has_pending_events();

    // Work out how long select() may block.
    bool wait_forever = false;
    i64 timeout_ms = 0;
    if (pump_mode == PumpMode::WaitForEvents && !has_pending_events) {
        auto now = MonotonicTime::now_coarse();
        bool has_timer = false;
        MonotonicTime next_due { now };
        for (auto const& it : thread_data.timers) {
            auto const& timer = *it.value;
            if (!has_timer || timer.due < next_due) {
                next_due = timer.due;
                has_timer = true;
            }
        }
        if (!has_timer) {
            wait_forever = true;
        } else {
            auto delta = next_due - now;
            if (delta.is_negative())
                delta = AK::Duration::zero();
            timeout_ms = delta.to_milliseconds();
            if (timeout_ms > 0x7fffffffLL)
                timeout_ms = 0x7fffffffLL;
        }
    }

    fd_set read_fds;
    fd_set write_fds;
    fd_set except_fds;
    FD_ZERO(&read_fds);
    FD_ZERO(&write_fds);
    FD_ZERO(&except_fds);

    FD_SET((SOCKET)thread_data.wake_read, &read_fds);

    for (auto* notifier : thread_data.notifiers) {
        if (!notifier)
            continue;
        int fd = notifier->fd();
        if (fd < 0)
            continue;
        auto type = notifier->type();
        if (has_flag(type, NotificationType::Read))
            FD_SET((SOCKET)fd, &read_fds);
        if (has_flag(type, NotificationType::Write)) {
            FD_SET((SOCKET)fd, &write_fds);
            FD_SET((SOCKET)fd, &except_fds);
        }
    }

    struct timeval timeout;
    struct timeval* timeout_ptr = nullptr;
    if (!wait_forever) {
        timeout.tv_sec = (long)(timeout_ms / 1000);
        timeout.tv_usec = (long)((timeout_ms % 1000) * 1000);
        timeout_ptr = &timeout;
    }

    int rc = ::select(0, &read_fds, &write_fds, &except_fds, timeout_ptr);
    if (rc == SOCKET_ERROR) {
        int error = WSAGetLastError();
        if (error != WSAEINTR)
            dbgln("EventLoopImplementationWindows::pump: select failed: {}", error);
    } else if (rc > 0) {
        if (FD_ISSET((SOCKET)thread_data.wake_read, &read_fds)) {
            char buffer[64];
            for (;;) {
                int n = ::recv((SOCKET)thread_data.wake_read, buffer, sizeof(buffer), 0);
                if (n <= 0)
                    break;
            }
        }

        for (auto* notifier : thread_data.notifiers) {
            if (!notifier)
                continue;
            int fd = notifier->fd();
            if (fd < 0)
                continue;
            if (FD_ISSET((SOCKET)fd, &read_fds) || FD_ISSET((SOCKET)fd, &write_fds) || FD_ISSET((SOCKET)fd, &except_fds))
                event_queue.post_event(notifier, Event::Type::NotifierActivation);
        }
    }

    // Fire expired timers.
    auto now = MonotonicTime::now();
    Vector<intptr_t> expired_timers;
    for (auto& it : thread_data.timers) {
        auto& timer = *it.value;
        if (timer.due <= now) {
            if (auto owner = timer.owner.strong_ref())
                event_queue.post_event(owner.ptr(), Event::Type::Timer);
            if (timer.should_reload) {
                auto next_due = timer.due + timer.interval;
                if (next_due <= now)
                    next_due = now + timer.interval;
                timer.due = next_due;
            } else {
                expired_timers.append(it.key);
            }
        }
    }
    for (auto timer_id : expired_timers)
        thread_data.timers.remove(timer_id);

    return event_queue.process();
}

void EventLoopImplementationWindows::quit(int code)
{
    m_exit_requested = true;
    m_exit_code = code;
}

void EventLoopImplementationWindows::wake()
{
    auto& thread_data = ThreadData::the();
    char byte = 0;
    ::send((SOCKET)thread_data.wake_write, &byte, 1, 0);
}

intptr_t EventLoopManagerWindows::register_timer(EventReceiver& object, int milliseconds, bool should_reload)
{
    VERIFY(milliseconds >= 0);
    auto& thread_data = ThreadData::the();

    auto interval = AK::Duration::from_milliseconds(milliseconds);
    auto entry = make<TimerEntry>(object.make_weak_ptr(), MonotonicTime::now() + interval, interval, should_reload);

    auto timer_id = reinterpret_cast<intptr_t>(entry.ptr());
    thread_data.timers.set(timer_id, move(entry));
    return timer_id;
}

void EventLoopManagerWindows::unregister_timer(intptr_t timer_id)
{
    auto& thread_data = ThreadData::the();
    thread_data.timers.remove(timer_id);
}

void EventLoopManagerWindows::register_notifier(Notifier& notifier)
{
    auto& thread_data = ThreadData::the();
    if (thread_data.notifiers.contains_slow(&notifier))
        return;
    thread_data.notifiers.append(&notifier);
}

void EventLoopManagerWindows::unregister_notifier(Notifier& notifier)
{
    auto& thread_data = ThreadData::the();
    thread_data.notifiers.remove_first_matching([&](Notifier* candidate) { return candidate == &notifier; });
}

int EventLoopManagerWindows::register_signal(int, Function<void(int)>)
{
    // Signals do not exist on Windows.
    return -1;
}

void EventLoopManagerWindows::unregister_signal(int)
{
}

void EventLoopManagerWindows::did_post_event()
{
}

NonnullOwnPtr<EventLoopImplementation> EventLoopManagerWindows::make_implementation()
{
    return make<EventLoopImplementationWindows>();
}

}
