/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Assertions.h>
#include <AK/ByteString.h>
#include <AK/Format.h>
#include <AK/LexicalPath.h>
#include <AK/StringBuilder.h>
#include <AK/Utf16String.h>
#include <LibCore/EventLoop.h>
#include <LibCore/Timer.h>
#include <LibGfx/Color.h>
#include <LibWeb/Clipboard/SystemClipboard.h>
#include <LibWeb/HTML/ActivateTab.h>
#include <LibWebView/Application.h>
#include <LibWebView/Settings.h>
#include <LibWebView/ViewImplementation.h>
#include <UI/Win32/Application.h>
#include <UI/Win32/Commands.h>
#include <UI/Win32/StringUtils.h>
#include <UI/Win32/Tab.h>
#include <UI/Win32/WebContentView.h>

#include <commdlg.h>
#include <string.h>

namespace Ladybird {

// Decouple Win32 message latency from how long the LibCore event loop would otherwise block in select().
static constexpr int event_loop_pump_interval_ms = 10;

static HWND top_level_window_for_message(HWND hwnd)
{
    if (!hwnd)
        return nullptr;
    for (;;) {
        HWND parent = GetParent(hwnd);
        if (!parent)
            return hwnd;
        hwnd = parent;
    }
}

Application::Application()
{
    create_accelerator_table();
}

Application::~Application()
{
    if (m_accelerators)
        DestroyAcceleratorTable(m_accelerators);
}

void Application::create_accelerator_table()
{
    static ACCEL const accelerators[] = {
        { FVIRTKEY | FCONTROL, 'L', ID_FOCUS_ADDRESS },
        { FVIRTKEY | FALT, 'D', ID_FOCUS_ADDRESS },
        { FVIRTKEY, VK_F5, ID_RELOAD },
        { FVIRTKEY | FCONTROL, 'R', ID_RELOAD },
        { FVIRTKEY | FALT, VK_LEFT, ID_NAVIGATE_BACK },
        { FVIRTKEY | FALT, VK_RIGHT, ID_NAVIGATE_FORWARD },
        { FVIRTKEY | FCONTROL, 'T', ID_NEW_TAB },
        { FVIRTKEY | FCONTROL, 'W', ID_CLOSE_TAB },
        { FVIRTKEY | FCONTROL, 'N', ID_NEW_WINDOW },
        { FVIRTKEY | FCONTROL, 'O', ID_OPEN_FILE },
        { FVIRTKEY | FCONTROL, VK_TAB, ID_NEXT_TAB },
        { FVIRTKEY | FCONTROL | FSHIFT, VK_TAB, ID_PREVIOUS_TAB },
        { FVIRTKEY | FCONTROL, 'C', ID_EDIT_COPY },
        { FVIRTKEY | FCONTROL, 'V', ID_EDIT_PASTE },
        { FVIRTKEY | FCONTROL, 'A', ID_EDIT_SELECT_ALL },
        { FVIRTKEY | FCONTROL, VK_ADD, ID_ZOOM_IN },
        { FVIRTKEY | FCONTROL, VK_OEM_PLUS, ID_ZOOM_IN },
        { FVIRTKEY | FCONTROL, VK_SUBTRACT, ID_ZOOM_OUT },
        { FVIRTKEY | FCONTROL, VK_OEM_MINUS, ID_ZOOM_OUT },
        { FVIRTKEY | FCONTROL, '0', ID_RESET_ZOOM },
        { FVIRTKEY, VK_F6, ID_FOCUS_TOGGLE },
        { FVIRTKEY | FCONTROL, '1', ID_SELECT_TAB_1 },
        { FVIRTKEY | FCONTROL, '2', ID_SELECT_TAB_2 },
        { FVIRTKEY | FCONTROL, '3', ID_SELECT_TAB_3 },
        { FVIRTKEY | FCONTROL, '4', ID_SELECT_TAB_4 },
        { FVIRTKEY | FCONTROL, '5', ID_SELECT_TAB_5 },
        { FVIRTKEY | FCONTROL, '6', ID_SELECT_TAB_6 },
        { FVIRTKEY | FCONTROL, '7', ID_SELECT_TAB_7 },
        { FVIRTKEY | FCONTROL, '8', ID_SELECT_TAB_8 },
        { FVIRTKEY | FCONTROL, '9', ID_SELECT_TAB_9 },
    };

    m_accelerators = CreateAcceleratorTableA(const_cast<ACCEL*>(accelerators), static_cast<int>(sizeof(accelerators) / sizeof(accelerators[0])));
    if (!m_accelerators)
        dbgln("Failed to create the accelerator table");
}

BrowserWindow& Application::create_window(Vector<URL::URL> const& initial_urls)
{
    return new_window(initial_urls);
}

BrowserWindow& Application::new_window(Vector<URL::URL> const& initial_urls, Tab* parent_tab, Optional<u64> page_index, Optional<Gfx::IntRect> window_rect)
{
    auto window = BrowserWindow::create(*this);
    m_windows.append(move(window));
    auto& new_window = *m_windows.last();

    if (window_rect.has_value())
        new_window.set_window_rect(*window_rect);

    if (parent_tab) {
        new_window.create_new_tab(Web::HTML::ActivateTab::Yes, *parent_tab, page_index);
    } else if (initial_urls.is_empty()) {
        new_window.new_tab_from_url(settings().new_tab_page_url(), Web::HTML::ActivateTab::Yes);
    } else {
        for (size_t i = 0; i < initial_urls.size(); ++i) {
            auto activate_tab = i == 0 ? Web::HTML::ActivateTab::Yes : Web::HTML::ActivateTab::No;
            new_window.new_tab_from_url(initial_urls[i], activate_tab);
        }
    }

    set_active_window(new_window);
    new_window.show();
    new_window.activate();
    return new_window;
}

void Application::window_was_destroyed(BrowserWindow& window)
{
    if (m_active_window == &window)
        m_active_window = nullptr;
    m_destroyed_windows.append(&window);
}

void Application::reap_destroyed_windows()
{
    if (m_destroyed_windows.is_empty())
        return;

    for (auto* window : m_destroyed_windows) {
        for (size_t i = 0; i < m_windows.size(); ++i) {
            if (m_windows[i].ptr() == window) {
                m_windows.remove(i);
                break;
            }
        }
    }
    m_destroyed_windows.clear();
}

Optional<WebView::ViewImplementation&> Application::active_web_view() const
{
    if (!m_active_window)
        return {};
    if (auto* tab = m_active_window->current_tab())
        return tab->view();
    return {};
}

Optional<WebView::ViewImplementation&> Application::open_blank_new_tab(Web::HTML::ActivateTab activate_tab) const
{
    auto* window = m_active_window;
    if (!window) {
        if (m_windows.is_empty())
            return {};
        window = m_windows.last().ptr();
    }

    auto& tab = window->create_new_tab(activate_tab);
    return tab.view();
}

Optional<ByteString> Application::ask_user_for_download_path(StringView file) const
{
    char file_name[MAX_PATH] = {};
    auto ansi_file = to_ansi_byte_string(file);
    lstrcpynA(file_name, ansi_file.characters(), MAX_PATH);

    OPENFILENAMEA options = {};
    options.lStructSize = sizeof(options);
    options.hwndOwner = m_active_window ? m_active_window->hwnd() : nullptr;
    options.lpstrFilter = "All Files (*.*)\0*.*\0";
    options.lpstrFile = file_name;
    options.nMaxFile = sizeof(file_name);
    options.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
    options.lpstrTitle = "Select save location";

    if (!GetSaveFileNameA(&options))
        return {};
    return ByteString { file_name, strlen(file_name) };
}

void Application::display_download_confirmation_dialog(StringView download_name, LexicalPath const& path) const
{
    auto message = MUST(String::formatted("{} saved to: {}", download_name, path));
    auto text = to_ansi_byte_string(message.bytes_as_string_view());
    HWND owner = m_active_window ? m_active_window->hwnd() : nullptr;
    MessageBoxA(owner, text.characters(), "Ladybirb", MB_OK | MB_ICONINFORMATION);
}

void Application::display_error_dialog(StringView error_message) const
{
    auto text = to_ansi_byte_string(error_message);
    HWND owner = m_active_window ? m_active_window->hwnd() : nullptr;
    MessageBoxA(owner, text.characters(), "Ladybirb", MB_OK | MB_ICONERROR);
}

Utf16String Application::clipboard_text() const
{
    if (!OpenClipboard(nullptr))
        return {};

    Utf16String result;
    if (HANDLE handle = GetClipboardData(CF_TEXT)) {
        if (auto const* data = static_cast<char const*>(GlobalLock(handle))) {
            result = utf16_string_from_ansi(ByteString { data, strlen(data) });
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return result;
}

Vector<Web::Clipboard::SystemClipboardRepresentation> Application::clipboard_entries() const
{
    Vector<Web::Clipboard::SystemClipboardRepresentation> entries;
    if (!OpenClipboard(nullptr))
        return entries;

    if (HANDLE handle = GetClipboardData(CF_TEXT)) {
        if (auto const* data = static_cast<char const*>(GlobalLock(handle))) {
            entries.empend(ByteString { data, strlen(data) }, "text/plain"_string);
            GlobalUnlock(handle);
        }
    }
    CloseClipboard();
    return entries;
}

void Application::insert_clipboard_entry(Web::Clipboard::SystemClipboardRepresentation entry)
{
    if (entry.mime_type != "text/plain"sv)
        return;
    if (!OpenClipboard(nullptr))
        return;

    EmptyClipboard();

    size_t size = entry.data.length() + 1;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, size);
    if (memory) {
        if (auto* data = static_cast<char*>(GlobalLock(memory))) {
            memcpy(data, entry.data.characters(), entry.data.length());
            data[entry.data.length()] = '\0';
            GlobalUnlock(memory);
            if (!SetClipboardData(CF_TEXT, memory))
                GlobalFree(memory);
        } else {
            GlobalFree(memory);
        }
    }

    CloseClipboard();
}

int Application::run()
{
    auto& event_loop = Core::EventLoop::current();

    // A do-nothing repeating timer makes EventLoop::pump(WaitForEvents) return at least every ~10 ms. That bounds
    // how long the select() inside the LibCore event loop can keep us from checking the Win32 message queue, while
    // still letting IPC socket traffic wake the event loop immediately.
    auto pump_timer = Core::Timer::create_repeating(event_loop_pump_interval_ms, [] { });
    pump_timer->start();

    for (;;) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) {
                auto exit_code = static_cast<int>(msg.wParam);
                event_loop.quit(exit_code);
                return exit_code;
            }

            auto target_window = top_level_window_for_message(msg.hwnd);
            if (target_window && TranslateAcceleratorA(target_window, m_accelerators, &msg))
                continue;

            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }

        reap_destroyed_windows();
        if (m_windows.is_empty())
            return 0;

        event_loop.pump(Core::EventLoop::WaitMode::PollForEvents);
        event_loop.pump(Core::EventLoop::WaitMode::WaitForEvents);

        reap_destroyed_windows();
        if (m_windows.is_empty())
            return 0;
    }
}

}
