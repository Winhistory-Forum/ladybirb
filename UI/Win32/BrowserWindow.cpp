/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Assertions.h>
#include <AK/ByteString.h>
#include <AK/Format.h>
#include <AK/StringBuilder.h>
#include <AK/Utf16String.h>
#include <LibCore/EventLoop.h>
#include <LibGfx/Color.h>
#include <LibURL/URL.h>
#include <LibWeb/HTML/ColorPickerUpdateState.h>
#include <LibWeb/HTML/FileFilter.h>
#include <LibWeb/HTML/SelectedFile.h>
#include <LibWeb/HTML/SelectItem.h>
#include <LibWebView/Application.h>
#include <LibWebView/Menu.h>
#include <LibWebView/Settings.h>
#include <LibWebView/URL.h>
#include <LibWebView/WebContentClient.h>
#include <UI/Win32/Application.h>
#include <UI/Win32/BrowserWindow.h>
#include <UI/Win32/Commands.h>
#include <UI/Win32/StringUtils.h>
#include <UI/Win32/WebContentView.h>

#include <commdlg.h>
#include <stdlib.h>
#include <string.h>

namespace Ladybird {

static constexpr int tab_strip_height = 22;
static constexpr int toolbar_height = 30;
static constexpr int status_bar_height = 20;

static void fill_rect_with_system_color(HDC hdc, RECT const& rect, int color_index)
{
    if (HBRUSH brush = GetSysColorBrush(color_index))
        FillRect(hdc, &rect, brush);
}

static void activate_action_if_enabled(WebView::Action& action)
{
    if (action.enabled())
        action.activate();
}

static ByteString url_to_ansi(URL::URL const& url)
{
    auto serialized = url.serialize();
    return to_ansi_byte_string(serialized.bytes_as_string_view());
}

// Keeps the toolbar's Back/Forward buttons in sync with the current view's navigation actions.
class NavigationButtonObserver final : public WebView::Action::Observer {
public:
    explicit NavigationButtonObserver(HWND button)
        : m_button(button)
    {
    }

    virtual void on_enabled_state_changed(WebView::Action& action) override
    {
        if (m_button && IsWindow(m_button))
            EnableWindow(m_button, action.enabled());
    }

private:
    HWND m_button { nullptr };
};

namespace {

constexpr UINT ID_PROMPT_OK = 42001;
constexpr UINT ID_PROMPT_CANCEL = 42002;

struct PromptDialogState {
    HWND edit { nullptr };
    ByteString result;
    bool accepted { false };
};

LRESULT CALLBACK prompt_edit_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_KEYDOWN) {
        if (wparam == VK_RETURN) {
            PostMessageA(GetParent(hwnd), WM_COMMAND, ID_PROMPT_OK, 0);
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            PostMessageA(GetParent(hwnd), WM_COMMAND, ID_PROMPT_CANCEL, 0);
            return 0;
        }
    }
    if (message == WM_CHAR && (wparam == '\r' || wparam == 27))
        return 0;

    auto previous = reinterpret_cast<WNDPROC>(GetWindowLongA(hwnd, GWL_USERDATA));
    return CallWindowProcA(previous ? previous : DefWindowProcA, hwnd, message, wparam, lparam);
}

LRESULT CALLBACK prompt_dialog_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCCREATE) {
        auto* create_struct = reinterpret_cast<CREATESTRUCTA*>(lparam);
        SetWindowLongA(hwnd, GWL_USERDATA, reinterpret_cast<LONG>(create_struct->lpCreateParams));
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    auto* state = reinterpret_cast<PromptDialogState*>(GetWindowLongA(hwnd, GWL_USERDATA));

    switch (message) {
    case WM_COMMAND:
        if (!state)
            return 0;
        if (LOWORD(wparam) == ID_PROMPT_OK) {
            char buffer[2048] = {};
            GetWindowTextA(state->edit, buffer, sizeof(buffer));
            state->result = ByteString { buffer, strlen(buffer) };
            state->accepted = true;
            DestroyWindow(hwnd);
        } else if (LOWORD(wparam) == ID_PROMPT_CANCEL) {
            DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_NCDESTROY:
        SetWindowLongA(hwnd, GWL_USERDATA, 0);
        break;
    default:
        break;
    }

    return DefWindowProcA(hwnd, message, wparam, lparam);
}

void register_prompt_dialog_class()
{
    static bool registered = false;
    if (registered)
        return;

    WNDCLASSA window_class = {};
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = prompt_dialog_proc;
    window_class.hInstance = GetModuleHandleA(nullptr);
    window_class.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    window_class.lpszClassName = "LadybirdPromptDialog";
    if (!RegisterClassA(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        dbgln("Failed to register the prompt dialog window class");
    registered = true;
}

Optional<ByteString> run_prompt_dialog(HWND owner, char const* title, ByteString const& message, ByteString const& default_text)
{
    register_prompt_dialog_class();

    PromptDialogState state;

    HINSTANCE instance = GetModuleHandleA(nullptr);
    DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU;
    RECT rect { 0, 0, 380, 136 };
    AdjustWindowRectEx(&rect, style, FALSE, 0);
    int dialog_width = rect.right - rect.left;
    int dialog_height = rect.bottom - rect.top;

    RECT owner_rect = {};
    GetWindowRect(owner, &owner_rect);
    int x = owner_rect.left + ((owner_rect.right - owner_rect.left) - dialog_width) / 2;
    int y = owner_rect.top + ((owner_rect.bottom - owner_rect.top) - dialog_height) / 2;

    HWND dialog = CreateWindowExA(WS_EX_DLGMODALFRAME, "LadybirdPromptDialog", title, style, x, y, dialog_width, dialog_height, owner, nullptr, instance, &state);
    if (!dialog)
        return {};

    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

    HWND label = CreateWindowExA(0, "STATIC", message.characters(), WS_CHILD | WS_VISIBLE | SS_LEFT, 12, 12, 356, 36, dialog, nullptr, instance, nullptr);
    SendMessageA(label, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);

    state.edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", default_text.characters(), WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 12, 56, 356, 22, dialog, nullptr, instance, nullptr);
    SendMessageA(state.edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    auto previous_edit_proc = reinterpret_cast<WNDPROC>(SetWindowLongA(state.edit, GWL_WNDPROC, reinterpret_cast<LONG>(prompt_edit_proc)));
    SetWindowLongA(state.edit, GWL_USERDATA, reinterpret_cast<LONG>(previous_edit_proc));

    HWND ok_button = CreateWindowExA(0, "BUTTON", "OK", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 212, 96, 72, 24, dialog, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(ID_PROMPT_OK)), instance, nullptr);
    SendMessageA(ok_button, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    HWND cancel_button = CreateWindowExA(0, "BUTTON", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 292, 96, 72, 24, dialog, reinterpret_cast<HMENU>(static_cast<UINT_PTR>(ID_PROMPT_CANCEL)), instance, nullptr);
    SendMessageA(cancel_button, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);

    EnableWindow(owner, FALSE);
    ShowWindow(dialog, SW_SHOW);
    SetFocus(state.edit);
    SendMessageA(state.edit, EM_SETSEL, 0, -1);

    MSG msg;
    while (IsWindow(dialog) && GetMessageA(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    if (IsWindow(dialog))
        DestroyWindow(dialog);

    EnableWindow(owner, TRUE);
    SetActiveWindow(owner);
    SetFocus(owner);

    if (!state.accepted)
        return {};
    return state.result;
}

void show_select_dropdown(HWND owner, WebContentView& view, Gfx::IntPoint content_position, Vector<Web::HTML::SelectItem> items)
{
    HMENU menu = CreatePopupMenu();
    if (!menu)
        return;

    Vector<u32> option_ids;
    UINT next_command = 1;

    auto add_option = [&](Web::HTML::SelectItemOption const& option, bool indent) {
        auto text = to_ansi_byte_string(option.label);
        if (indent)
            text = ByteString::formatted("    {}", text);

        UINT flags = MF_STRING;
        if (option.disabled)
            flags |= MF_GRAYED;
        if (option.selected)
            flags |= MF_CHECKED;

        option_ids.append(option.id);
        auto command = next_command++;
        AppendMenuA(menu, flags, command, text.characters());
    };

    for (auto const& item : items) {
        if (item.has<Web::HTML::SelectItemOptionGroup>()) {
            auto const& group = item.get<Web::HTML::SelectItemOptionGroup>();
            auto label = to_ansi_byte_string(group.label);
            AppendMenuA(menu, MF_STRING | MF_GRAYED, 0, label.characters());
            for (auto const& option : group.items)
                add_option(option, true);
        } else if (item.has<Web::HTML::SelectItemOption>()) {
            add_option(item.get<Web::HTML::SelectItemOption>(), false);
        } else if (item.has<Web::HTML::SelectItemSeparator>()) {
            AppendMenuA(menu, MF_SEPARATOR, 0, nullptr);
        }
    }

    POINT screen_position { content_position.x(), content_position.y() };
    if (view.hwnd())
        ClientToScreen(view.hwnd(), &screen_position);

    auto command = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        screen_position.x, screen_position.y, 0, owner, nullptr);
    DestroyMenu(menu);

    if (command > 0 && static_cast<size_t>(command) <= option_ids.size()) {
        auto selected_id = option_ids[command - 1];
        view.select_dropdown_closed(Optional<u32> { selected_id });
    } else {
        view.select_dropdown_closed({});
    }
}

}

void BrowserWindow::register_window_class()
{
    static bool registered = false;
    if (registered)
        return;

    WNDCLASSA window_class = {};
    window_class.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleA(nullptr);
    window_class.hIcon = LoadIconA(nullptr, IDI_APPLICATION);
    window_class.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    window_class.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    window_class.lpszClassName = window_class_name;

    if (!RegisterClassA(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        dbgln("Failed to register the BrowserWindow window class");

    registered = true;
}

NonnullOwnPtr<BrowserWindow> BrowserWindow::create(Application& application)
{
    return adopt_own(*new BrowserWindow(application));
}

BrowserWindow::BrowserWindow(Application& application)
    : m_application(application)
{
    register_window_class();
    create_menu();

    auto screen_width = GetSystemMetrics(SM_CXSCREEN);
    auto screen_height = GetSystemMetrics(SM_CYSCREEN);
    int width = min(800, max(480, screen_width - 40));
    int height = min(600, max(360, screen_height - 60));

    DWORD style = WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN;
    RECT rect { 0, 0, width, height };
    AdjustWindowRectEx(&rect, style, TRUE, 0);
    int window_width = rect.right - rect.left;
    int window_height = rect.bottom - rect.top;
    int x = max(0, (screen_width - window_width) / 2);
    int y = max(0, (screen_height - window_height) / 3);

    m_hwnd = CreateWindowExA(0, window_class_name, "Ladybirb", style, x, y, window_width, window_height, nullptr, m_menu, GetModuleHandleA(nullptr), this);
    VERIFY(m_hwnd);

    create_controls();
    layout_children();
}

BrowserWindow::~BrowserWindow() = default;

void BrowserWindow::show()
{
    if (!m_hwnd)
        return;
    ShowWindow(m_hwnd, SW_SHOW);
    UpdateWindow(m_hwnd);
}

void BrowserWindow::activate()
{
    if (!m_hwnd)
        return;
    ShowWindow(m_hwnd, SW_SHOW);
    SetForegroundWindow(m_hwnd);
    SetFocus(m_hwnd);
}

void BrowserWindow::set_window_rect(Gfx::IntRect const& rect)
{
    if (!m_hwnd)
        return;
    SetWindowPos(m_hwnd, nullptr, rect.x(), rect.y(), rect.width(), rect.height(), SWP_NOZORDER | SWP_NOACTIVATE);
}

void BrowserWindow::create_menu()
{
    m_menu = CreateMenu();
    if (!m_menu)
        return;

    HMENU file_menu = CreatePopupMenu();
    AppendMenuA(file_menu, MF_STRING, ID_NEW_TAB, "New &Tab\tCtrl+T");
    AppendMenuA(file_menu, MF_STRING, ID_NEW_WINDOW, "New &Window\tCtrl+N");
    AppendMenuA(file_menu, MF_STRING, ID_OPEN_FILE, "&Open File...\tCtrl+O");
    AppendMenuA(file_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuA(file_menu, MF_STRING, ID_CLOSE_TAB, "&Close Tab\tCtrl+W");
    AppendMenuA(file_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuA(file_menu, MF_STRING, ID_EXIT, "E&xit");
    AppendMenuA(m_menu, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(file_menu), "&File");

    HMENU edit_menu = CreatePopupMenu();
    AppendMenuA(edit_menu, MF_STRING, ID_EDIT_COPY, "&Copy\tCtrl+C");
    AppendMenuA(edit_menu, MF_STRING, ID_EDIT_PASTE, "&Paste\tCtrl+V");
    AppendMenuA(edit_menu, MF_STRING, ID_EDIT_SELECT_ALL, "Select &All\tCtrl+A");
    AppendMenuA(m_menu, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(edit_menu), "&Edit");

    HMENU view_menu = CreatePopupMenu();
    AppendMenuA(view_menu, MF_STRING, ID_RELOAD, "&Reload\tF5");
    AppendMenuA(view_menu, MF_STRING, ID_NAVIGATE_BACK, "&Back\tAlt+Left");
    AppendMenuA(view_menu, MF_STRING, ID_NAVIGATE_FORWARD, "&Forward\tAlt+Right");
    AppendMenuA(view_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuA(view_menu, MF_STRING, ID_ZOOM_IN, "Zoom &In\tCtrl++");
    AppendMenuA(view_menu, MF_STRING, ID_ZOOM_OUT, "Zoom &Out\tCtrl+-");
    AppendMenuA(view_menu, MF_STRING, ID_RESET_ZOOM, "&Reset Zoom\tCtrl+0");
    AppendMenuA(view_menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuA(view_menu, MF_STRING, ID_VIEW_SOURCE, "View &Source");
    AppendMenuA(m_menu, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(view_menu), "&View");

    HMENU help_menu = CreatePopupMenu();
    AppendMenuA(help_menu, MF_STRING, ID_ABOUT, "&About Ladybirb");
    AppendMenuA(m_menu, MF_POPUP | MF_STRING, reinterpret_cast<UINT_PTR>(help_menu), "&Help");
}

void BrowserWindow::create_controls()
{
    HINSTANCE instance = GetModuleHandleA(nullptr);
    HFONT font = static_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));

    auto create_button = [&](char const* text, CommandID command) -> HWND {
        HWND button = CreateWindowExA(0, "BUTTON", text, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 0, 0, 10, 10, m_hwnd,
            reinterpret_cast<HMENU>(static_cast<UINT_PTR>(command)), instance, nullptr);
        SendMessageA(button, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
        return button;
    };

    m_back_button = create_button("Back", ID_NAVIGATE_BACK);
    m_forward_button = create_button("Forward", ID_NAVIGATE_FORWARD);
    m_reload_button = create_button("Reload", ID_RELOAD);
    m_home_button = create_button("Home", ID_GO_HOME);
    m_new_tab_button = create_button("New Tab", ID_NEW_TAB);

    m_address_edit = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE | WS_TABSTOP | ES_AUTOHSCROLL, 0, 0, 10, 10, m_hwnd,
        reinterpret_cast<HMENU>(static_cast<UINT_PTR>(ID_ADDRESS_EDIT)), instance, nullptr);
    SendMessageA(m_address_edit, WM_SETFONT, reinterpret_cast<WPARAM>(font), FALSE);
    SetWindowLongA(m_address_edit, GWL_USERDATA, reinterpret_cast<LONG>(this));
    m_address_edit_proc = reinterpret_cast<WNDPROC>(SetWindowLongA(m_address_edit, GWL_WNDPROC, reinterpret_cast<LONG>(address_edit_proc)));

    m_go_button = create_button("Go", ID_GO_ADDRESS);

    m_tab_strip = make<TabStrip>(m_hwnd);
    m_tab_strip->on_select_tab = [this](size_t index) {
        select_tab(index);
    };
    m_tab_strip->on_close_tab = [this](size_t index) {
        request_to_close_tab(index);
    };
    m_tab_strip->on_new_tab = [this]() {
        auto& tab = create_new_tab(Web::HTML::ActivateTab::Yes);
        tab.navigate(WebView::Application::settings().new_tab_page_url());
        focus_address_bar();
    };

    EnableWindow(m_back_button, FALSE);
    EnableWindow(m_forward_button, FALSE);

    m_layout_ready = true;
}

void BrowserWindow::layout_children()
{
    if (!m_layout_ready || !m_hwnd)
        return;

    RECT client = {};
    GetClientRect(m_hwnd, &client);
    int width = client.right - client.left;
    int height = client.bottom - client.top;

    m_tab_strip->set_window_rect(0, 0, width, tab_strip_height);

    int toolbar_y = tab_strip_height;
    int control_y = toolbar_y + (toolbar_height - 22) / 2;
    int x = 4;

    MoveWindow(m_back_button, x, control_y, 46, 22, TRUE);
    x += 48;
    MoveWindow(m_forward_button, x, control_y, 56, 22, TRUE);
    x += 58;
    MoveWindow(m_reload_button, x, control_y, 48, 22, TRUE);
    x += 50;
    MoveWindow(m_home_button, x, control_y, 44, 22, TRUE);
    x += 46;
    MoveWindow(m_new_tab_button, x, control_y, 54, 22, TRUE);
    x += 58;

    constexpr int go_button_width = 32;
    int edit_width = max(80, width - x - go_button_width - 12);
    MoveWindow(m_address_edit, x, control_y + 1, edit_width, 20, TRUE);
    MoveWindow(m_go_button, x + edit_width + 4, control_y, go_button_width, 22, TRUE);

    int view_y = tab_strip_height + toolbar_height;
    int view_height = max(0, height - view_y - status_bar_height);
    for (auto& tab : m_tabs) {
        if (auto hwnd = tab->view().hwnd())
            MoveWindow(hwnd, 0, view_y, width, view_height, TRUE);
    }
}

Tab& BrowserWindow::add_tab(OwnPtr<Tab> tab, Web::HTML::ActivateTab activate_tab)
{
    auto& new_tab = *tab;
    initialize_tab(new_tab);
    m_tabs.append(move(tab));
    layout_children();

    if (activate_tab == Web::HTML::ActivateTab::Yes || m_tabs.size() == 1)
        select_tab(m_tabs.size() - 1);
    else
        update_tab_strip();

    return new_tab;
}

Tab& BrowserWindow::create_new_tab(Web::HTML::ActivateTab activate_tab)
{
    return add_tab(make<Tab>(*this), activate_tab);
}

Tab& BrowserWindow::create_new_tab(Web::HTML::ActivateTab activate_tab, Tab& parent, Optional<u64> page_index)
{
    if (!page_index.has_value())
        return create_new_tab(activate_tab);

    return add_tab(make<Tab>(*this, parent.view().client(), *page_index), activate_tab);
}

Tab& BrowserWindow::new_tab_from_url(URL::URL const& url, Web::HTML::ActivateTab activate_tab)
{
    auto& tab = create_new_tab(activate_tab);
    tab.navigate(url);
    return tab;
}

Tab* BrowserWindow::current_tab()
{
    if (m_current_tab >= m_tabs.size())
        return nullptr;
    return m_tabs[m_current_tab].ptr();
}

Tab const* BrowserWindow::current_tab() const
{
    if (m_current_tab >= m_tabs.size())
        return nullptr;
    return m_tabs[m_current_tab].ptr();
}

Optional<size_t> BrowserWindow::tab_index(Tab const& tab) const
{
    for (size_t i = 0; i < m_tabs.size(); ++i) {
        if (m_tabs[i].ptr() == &tab)
            return i;
    }
    return {};
}

void BrowserWindow::select_tab(size_t index)
{
    if (index >= m_tabs.size())
        return;

    m_current_tab = index;

    for (size_t i = 0; i < m_tabs.size(); ++i) {
        auto hwnd = m_tabs[i]->view().hwnd();
        if (!hwnd)
            continue;
        if (i == index)
            ShowWindow(hwnd, SW_SHOW);
        else
            ShowWindow(hwnd, SW_HIDE);
    }

    update_tab_strip();
    update_window_title();
    update_address_bar();
    update_navigation_buttons();
    focus_web_view();
}

void BrowserWindow::close_tab(size_t index)
{
    if (index >= m_tabs.size())
        return;

    // This can be called from the tab's own WebContentView::on_close callback (WebContent asked us
    // to close the page). Destroying the Tab inside the callback would destroy the AK::Function that
    // is currently being called, which VERIFYs (may_defer || !called_from_inside_function).
    // Take the tab out now and destroy it from a deferred invocation instead.
    auto closed_tab = m_tabs.take(index);

    if (m_tabs.is_empty()) {
        if (m_hwnd)
            DestroyWindow(m_hwnd);
    } else {
        if (index < m_current_tab)
            --m_current_tab;
        if (m_current_tab >= m_tabs.size())
            m_current_tab = m_tabs.size() - 1;

        select_tab(m_current_tab);
    }

    Core::deferred_invoke([closed_tab = move(closed_tab)]() mutable {
        closed_tab.clear();
    });
}

void BrowserWindow::request_to_close_tab(size_t index)
{
    if (index < m_tabs.size())
        m_tabs[index]->request_close();
}

void BrowserWindow::initialize_tab(Tab& tab)
{
    auto& view = tab.view();

    view.on_new_web_view = [this, &tab](Web::HTML::ActivateTab activate_tab, Web::HTML::WebViewHints hints, Optional<u64> page_index) -> String {
        if (hints.popup) {
            Optional<Gfx::IntRect> hint_rect;
            if (hints.screen_x.has_value() && hints.screen_y.has_value() && hints.width.has_value() && hints.height.has_value())
                hint_rect = Gfx::IntRect { hints.screen_x->value(), hints.screen_y->value(), hints.width->value(), hints.height->value() };

            auto& window = m_application.new_window({}, &tab, page_index, hint_rect);
            if (auto* child_tab = window.current_tab())
                return child_tab->view().handle();
            return String {};
        }

        auto& new_tab = create_new_tab(activate_tab, tab, page_index);
        return new_tab.view().handle();
    };

    view.on_activate_tab = [this, &tab]() {
        if (auto index = tab_index(tab); index.has_value())
            select_tab(*index);
    };

    view.on_close = [this, &tab]() {
        if (auto index = tab_index(tab); index.has_value())
            close_tab(*index);
    };

    view.on_link_hover = [this](URL::URL const& url) {
        set_status_text(url_to_ansi(url));
    };

    view.on_link_unhover = [this]() {
        set_status_text("Done"sv);
    };

    view.on_title_change = [this, &tab](Utf16String const& title) {
        on_tab_title_changed(tab, to_ansi_byte_string(title));
    };

    view.on_url_change = [this, &tab](URL::URL const& url) {
        on_tab_url_changed(tab, url);
    };

    view.on_load_start = [this, &tab](URL::URL const& url, bool) {
        on_tab_load_started(tab, url);
    };

    view.on_load_finish = [this, &tab](URL::URL const& url) {
        on_tab_load_finished(tab, url);
    };

    view.on_request_alert = [this, &tab](String const& message) {
        auto text = to_ansi_byte_string(message.bytes_as_string_view());
        MessageBoxA(m_hwnd, text.characters(), "Ladybirb", MB_OK | MB_ICONWARNING);
        tab.view().alert_closed();
    };

    view.on_request_confirm = [this, &tab](String const& message) {
        auto text = to_ansi_byte_string(message.bytes_as_string_view());
        auto result = MessageBoxA(m_hwnd, text.characters(), "Ladybirb", MB_YESNO | MB_ICONQUESTION);
        tab.view().confirm_closed(result == IDYES);
    };

    view.on_request_prompt = [this, &tab](String const& message, String const& default_text) {
        auto response = run_prompt_dialog(m_hwnd, "Ladybirb", to_ansi_byte_string(message.bytes_as_string_view()), to_ansi_byte_string(default_text.bytes_as_string_view()));
        if (response.has_value())
            tab.view().prompt_closed(utf8_string_from_ansi(*response));
        else
            tab.view().prompt_closed({});
    };

    view.on_request_set_prompt_text = [](String const&) {
        // FIXME: Update the text of an open prompt dialog when the page calls prompt() again.
    };

    view.on_request_accept_dialog = []() {
        // FIXME: Programmatically accept our modal MessageBox-based dialogs if the page requests it.
    };

    view.on_request_dismiss_dialog = []() {
        // FIXME: Programmatically dismiss our modal MessageBox-based dialogs if the page requests it.
    };

    view.on_request_color_picker = [&tab](Gfx::Color) {
        // FIXME: Implement a Win95 color picker (ChooseColor from comdlg32) instead of just cancelling.
        tab.view().color_picker_update(Optional<Gfx::Color> {}, Web::HTML::ColorPickerUpdateState::Closed);
    };

    view.on_request_file_picker = [this, &tab](Web::HTML::FileFilter const&, Web::HTML::AllowMultipleFiles) {
        Vector<Web::HTML::SelectedFile> selected_files;

        char file_name[MAX_PATH] = {};
        OPENFILENAMEA options = {};
        options.lStructSize = sizeof(options);
        options.hwndOwner = m_hwnd;
        options.lpstrFilter = "Web Pages (*.html;*.htm)\0*.html;*.htm\0All Files (*.*)\0*.*\0";
        options.lpstrFile = file_name;
        options.nMaxFile = sizeof(file_name);
        options.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
        options.lpstrTitle = "Select file";

        if (GetOpenFileNameA(&options)) {
            auto path = ByteString { file_name, strlen(file_name) };
            if (auto file = Web::HTML::SelectedFile::from_file_path(path); file.is_error())
                warnln("Unable to open file {}: {}", path, file.error());
            else
                selected_files.append(file.release_value());
        }

        tab.view().file_picker_closed(move(selected_files));
    };

    view.on_request_select_dropdown = [this, &tab](Gfx::IntPoint content_position, i32, Vector<Web::HTML::SelectItem> items) {
        show_select_dropdown(m_hwnd, tab.view(), content_position, move(items));
    };

    view.on_web_content_crashed = [this]() {
        set_status_text("WebContent process crashed"sv);
    };

    view.navigate_back_action().add_observer(make<NavigationButtonObserver>(m_back_button));
    view.navigate_forward_action().add_observer(make<NavigationButtonObserver>(m_forward_button));
}

void BrowserWindow::update_tab_strip()
{
    if (!m_tab_strip)
        return;

    Vector<ByteString> titles;
    titles.ensure_capacity(m_tabs.size());
    for (auto& tab : m_tabs)
        titles.append(tab->title());

    m_tab_strip->set_tabs(titles, m_current_tab);
}

void BrowserWindow::update_window_title()
{
    if (!m_hwnd)
        return;

    if (auto* tab = current_tab(); tab && !tab->title().is_empty()) {
        auto caption = ByteString::formatted("{} - Ladybirb", tab->title());
        SetWindowTextA(m_hwnd, caption.characters());
    } else {
        SetWindowTextA(m_hwnd, "Ladybirb");
    }
}

void BrowserWindow::update_address_bar()
{
    if (!m_address_edit)
        return;
    if (GetFocus() == m_address_edit)
        return;

    ByteString text;
    if (auto* tab = current_tab())
        text = url_to_ansi(tab->view().url());
    SetWindowTextA(m_address_edit, text.characters());
}

void BrowserWindow::update_navigation_buttons()
{
    auto* tab = current_tab();
    bool back_enabled = tab && tab->view().navigate_back_action().enabled();
    bool forward_enabled = tab && tab->view().navigate_forward_action().enabled();

    if (m_back_button)
        EnableWindow(m_back_button, back_enabled);
    if (m_forward_button)
        EnableWindow(m_forward_button, forward_enabled);
}

void BrowserWindow::set_status_text(ByteString text)
{
    if (m_status_text == text)
        return;
    m_status_text = move(text);

    if (!m_hwnd)
        return;

    RECT client = {};
    GetClientRect(m_hwnd, &client);
    RECT status_rect { 0, max(0, static_cast<int>(client.bottom) - status_bar_height), client.right, client.bottom };
    InvalidateRect(m_hwnd, &status_rect, FALSE);
}

void BrowserWindow::paint_status_bar(HDC hdc)
{
    RECT client = {};
    GetClientRect(m_hwnd, &client);

    int top = max(0, static_cast<int>(client.bottom) - status_bar_height);
    RECT status_rect { 0, top, client.right, client.bottom };
    fill_rect_with_system_color(hdc, status_rect, COLOR_BTNFACE);

    RECT top_edge { 0, top, client.right, top + 1 };
    RECT inner_edge { 0, top + 1, client.right, top + 2 };
    fill_rect_with_system_color(hdc, top_edge, COLOR_3DSHADOW);
    fill_rect_with_system_color(hdc, inner_edge, COLOR_3DHILIGHT);

    if (m_status_text.is_empty())
        return;

    RECT text_rect { 6, top + 2, client.right - 6, client.bottom };
    auto old_font = static_cast<HFONT>(SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT)));
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));
    DrawTextA(hdc, m_status_text.characters(), static_cast<int>(m_status_text.length()), &text_rect,
        DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX | DT_END_ELLIPSIS);
    SelectObject(hdc, old_font);
}

void BrowserWindow::on_tab_title_changed(Tab& tab, ByteString const& title)
{
    tab.set_title(title);
    update_tab_strip();
    if (&tab == current_tab())
        update_window_title();
}

void BrowserWindow::on_tab_url_changed(Tab& tab, URL::URL const&)
{
    if (&tab == current_tab())
        update_address_bar();
}

void BrowserWindow::on_tab_load_started(Tab& tab, URL::URL const& url)
{
    tab.set_title(url_to_ansi(url));
    update_tab_strip();

    if (&tab == current_tab()) {
        update_window_title();
        update_address_bar();
        set_status_text(ByteString::formatted("Loading {}...", url_to_ansi(url)));
    }
}

void BrowserWindow::on_tab_load_finished(Tab& tab, URL::URL const&)
{
    if (&tab != current_tab())
        return;

    update_address_bar();
    set_status_text("Done"sv);
}

LRESULT CALLBACK BrowserWindow::window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCCREATE) {
        auto* create_struct = reinterpret_cast<CREATESTRUCTA*>(lparam);
        auto* window = reinterpret_cast<BrowserWindow*>(create_struct->lpCreateParams);
        SetWindowLongA(hwnd, GWL_USERDATA, reinterpret_cast<LONG>(window));
        window->m_hwnd = hwnd;
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    auto* window = reinterpret_cast<BrowserWindow*>(GetWindowLongA(hwnd, GWL_USERDATA));
    if (!window)
        return DefWindowProcA(hwnd, message, wparam, lparam);

    if (message == WM_NCDESTROY) {
        SetWindowLongA(hwnd, GWL_USERDATA, 0);
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    return window->handle_message(message, wparam, lparam);
}

LRESULT CALLBACK BrowserWindow::address_edit_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    auto* window = reinterpret_cast<BrowserWindow*>(GetWindowLongA(hwnd, GWL_USERDATA));
    if (!window)
        return DefWindowProcA(hwnd, message, wparam, lparam);

    if (message == WM_KEYDOWN) {
        if (wparam == VK_RETURN) {
            window->navigate_to_address();
            return 0;
        }
        if (wparam == VK_ESCAPE) {
            window->focus_web_view();
            return 0;
        }
    }

    if (message == WM_CHAR && (wparam == '\r' || wparam == 27))
        return 0;

    return CallWindowProcA(window->m_address_edit_proc, hwnd, message, wparam, lparam);
}

LRESULT BrowserWindow::handle_message(UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_SIZE:
        layout_children();
        InvalidateRect(m_hwnd, nullptr, TRUE);
        return 0;

    case WM_GETMINMAXINFO: {
        auto* info = reinterpret_cast<MINMAXINFO*>(lparam);
        info->ptMinTrackSize.x = 420;
        info->ptMinTrackSize.y = 300;
        return 0;
    }

    case WM_SETFOCUS:
        focus_web_view();
        return 0;

    case WM_ACTIVATE:
        if (LOWORD(wparam) != WA_INACTIVE)
            m_application.set_active_window(*this);
        break;

    case WM_QUERYNEWPALETTE:
    case WM_PALETTECHANGED: {
        // Palette messages only reach top-level windows; the web content view is the window that
        // owns the palette on 8 bpp displays, so forward them to it.
        auto* tab = current_tab();
        if (!tab)
            return 0;
        if (message == WM_PALETTECHANGED && reinterpret_cast<HWND>(wparam) == m_hwnd)
            return 0;
        return SendMessageA(tab->view().hwnd(), message, wparam, lparam);
    }

    case WM_COMMAND: {
        if (reinterpret_cast<HWND>(lparam) == m_address_edit)
            return 0; // EN_CHANGE / EN_UPDATE notifications
        on_command(static_cast<UINT>(LOWORD(wparam)));
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT paint = {};
        HDC hdc = BeginPaint(m_hwnd, &paint);
        paint_status_bar(hdc);
        EndPaint(m_hwnd, &paint);
        return 0;
    }

    case WM_CLOSE:
        DestroyWindow(m_hwnd);
        return 0;

    case WM_DESTROY:
        m_hwnd = nullptr;
        m_application.window_was_destroyed(*this);
        return 0;

    default:
        break;
    }

    return DefWindowProcA(m_hwnd, message, wparam, lparam);
}

void BrowserWindow::on_command(UINT command_id)
{
    auto* tab = current_tab();

    switch (command_id) {
    case ID_NAVIGATE_BACK:
        if (tab)
            activate_action_if_enabled(tab->view().navigate_back_action());
        break;
    case ID_NAVIGATE_FORWARD:
        if (tab)
            activate_action_if_enabled(tab->view().navigate_forward_action());
        break;
    case ID_RELOAD:
        WebView::Application::the().reload_action().activate();
        break;
    case ID_GO_HOME:
        if (tab)
            tab->navigate(WebView::Application::settings().new_tab_page_url());
        break;
    case ID_FOCUS_ADDRESS:
        focus_address_bar();
        break;
    case ID_GO_ADDRESS:
        navigate_to_address();
        break;
    case ID_NEW_TAB: {
        auto& new_tab = create_new_tab(Web::HTML::ActivateTab::Yes);
        new_tab.navigate(WebView::Application::settings().new_tab_page_url());
        focus_address_bar();
        break;
    }
    case ID_NEW_WINDOW:
        m_application.new_window({});
        break;
    case ID_OPEN_FILE:
        open_file();
        break;
    case ID_CLOSE_TAB:
        request_to_close_tab(m_current_tab);
        break;
    case ID_NEXT_TAB:
        if (m_tabs.size() > 1)
            select_tab((m_current_tab + 1) % m_tabs.size());
        break;
    case ID_PREVIOUS_TAB:
        if (m_tabs.size() > 1)
            select_tab((m_current_tab + m_tabs.size() - 1) % m_tabs.size());
        break;
    case ID_EDIT_COPY:
        if (GetFocus() == m_address_edit)
            SendMessageA(m_address_edit, WM_COPY, 0, 0);
        else
            WebView::Application::the().copy_selection_action().activate();
        break;
    case ID_EDIT_PASTE:
        if (GetFocus() == m_address_edit)
            SendMessageA(m_address_edit, WM_PASTE, 0, 0);
        else
            WebView::Application::the().paste_action().activate();
        break;
    case ID_EDIT_SELECT_ALL:
        if (GetFocus() == m_address_edit)
            SendMessageA(m_address_edit, EM_SETSEL, 0, -1);
        else
            WebView::Application::the().select_all_action().activate();
        break;
    case ID_ZOOM_IN:
        if (tab)
            tab->view().zoom_in();
        break;
    case ID_ZOOM_OUT:
        if (tab)
            tab->view().zoom_out();
        break;
    case ID_RESET_ZOOM:
        if (tab)
            tab->view().reset_zoom();
        break;
    case ID_VIEW_SOURCE:
        WebView::Application::the().view_source_action().activate();
        break;
    case ID_ABOUT:
        MessageBoxA(m_hwnd,
            "Ladybirb for Windows 95\n\n"
            "A 32-bit Win32/GDI front-end for the Ladybird browser engine.\n"
            "Built from the pre-Rust C++ snapshot with LibWebView.",
            "About Ladybirb", MB_OK | MB_ICONINFORMATION);
        break;
    case ID_EXIT:
        PostMessageA(m_hwnd, WM_CLOSE, 0, 0);
        break;
    case ID_FOCUS_TOGGLE:
        if (GetFocus() == m_address_edit)
            focus_web_view();
        else
            focus_address_bar();
        break;
    default:
        if (command_id >= ID_SELECT_TAB_1 && command_id <= ID_SELECT_TAB_8) {
            auto index = static_cast<size_t>(command_id - ID_SELECT_TAB_1);
            if (index < m_tabs.size())
                select_tab(index);
        } else if (command_id == ID_SELECT_TAB_9 && !m_tabs.is_empty()) {
            select_tab(m_tabs.size() - 1);
        }
        break;
    }

    // Toolbar buttons are real Win32 buttons, so clicking one moves keyboard focus to it. Give focus back to the
    // page (or wherever focus was moved to by the command) instead of leaving it on the button.
    auto focused = GetFocus();
    if (focused && (focused == m_back_button || focused == m_forward_button || focused == m_reload_button
            || focused == m_home_button || focused == m_new_tab_button || focused == m_go_button)) {
        focus_web_view();
    }
}

void BrowserWindow::navigate_to_address()
{
    char buffer[4096] = {};
    GetWindowTextA(m_address_edit, buffer, sizeof(buffer));
    auto text = StringView { buffer, strlen(buffer) }.trim_whitespace();

    if (text.is_empty()) {
        if (auto* tab = current_tab())
            tab->navigate(WebView::Application::settings().new_tab_page_url());
        focus_web_view();
        return;
    }

    auto url = WebView::sanitize_url(text, WebView::Application::settings().search_engine());
    if (!url.has_value()) {
        set_status_text(ByteString::formatted("Invalid address: {}", text));
        MessageBeep(MB_ICONHAND);
        return;
    }

    auto* tab = current_tab();
    if (!tab)
        tab = &create_new_tab(Web::HTML::ActivateTab::Yes);
    tab->navigate(*url);
    focus_web_view();
}

void BrowserWindow::focus_address_bar()
{
    if (!m_address_edit)
        return;
    SetFocus(m_address_edit);
    SendMessageA(m_address_edit, EM_SETSEL, 0, -1);
}

void BrowserWindow::focus_web_view()
{
    if (auto* tab = current_tab())
        tab->view().focus();
}

void BrowserWindow::open_file()
{
    char file_name[MAX_PATH] = {};
    OPENFILENAMEA options = {};
    options.lStructSize = sizeof(options);
    options.hwndOwner = m_hwnd;
    options.lpstrFilter = "Web Pages (*.html;*.htm)\0*.html;*.htm\0All Files (*.*)\0*.*\0";
    options.lpstrFile = file_name;
    options.nMaxFile = sizeof(file_name);
    options.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_HIDEREADONLY;
    options.lpstrTitle = "Open File";

    if (!GetOpenFileNameA(&options))
        return;

    auto path = ByteString { file_name, strlen(file_name) };
    if (auto url = URL::create_with_file_scheme(path); url.has_value())
        new_tab_from_url(*url, Web::HTML::ActivateTab::Yes);
}

}
