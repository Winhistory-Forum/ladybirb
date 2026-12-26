/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Format.h>
#include <UI/Win32/TabStrip.h>

#include <string.h>

namespace Ladybird {

static constexpr int max_tab_width = 150;
static constexpr int min_tab_width = 56;
static constexpr int new_tab_button_width = 64;

void TabStrip::register_window_class()
{
    static bool registered = false;
    if (registered)
        return;

    WNDCLASSA window_class = {};
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = window_proc;
    window_class.hInstance = GetModuleHandleA(nullptr);
    window_class.hCursor = LoadCursorA(nullptr, IDC_ARROW);
    window_class.lpszClassName = window_class_name;

    if (!RegisterClassA(&window_class) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS)
        dbgln("Failed to register the TabStrip window class");

    registered = true;
}

TabStrip::TabStrip(HWND parent)
{
    register_window_class();
    m_hwnd = CreateWindowExA(0, window_class_name, "", WS_CHILD | WS_VISIBLE | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, nullptr, GetModuleHandleA(nullptr), this);
    VERIFY(m_hwnd);
}

TabStrip::~TabStrip()
{
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void TabStrip::set_window_rect(int x, int y, int width, int height)
{
    if (m_hwnd)
        MoveWindow(m_hwnd, x, y, width, height, TRUE);
}

void TabStrip::set_tabs(ReadonlySpan<ByteString> titles, size_t active_index)
{
    m_titles.clear();
    m_titles.ensure_capacity(titles.size());
    for (auto const& title : titles)
        m_titles.append(title);
    m_active_tab = active_index;

    if (m_hwnd)
        InvalidateRect(m_hwnd, nullptr, FALSE);
}

LRESULT CALLBACK TabStrip::window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCCREATE) {
        auto* create_struct = reinterpret_cast<CREATESTRUCTA*>(lparam);
        auto* strip = reinterpret_cast<TabStrip*>(create_struct->lpCreateParams);
        SetWindowLongA(hwnd, GWL_USERDATA, reinterpret_cast<LONG>(strip));
        if (strip)
            strip->m_hwnd = hwnd;
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    auto* strip = reinterpret_cast<TabStrip*>(GetWindowLongA(hwnd, GWL_USERDATA));
    if (!strip)
        return DefWindowProcA(hwnd, message, wparam, lparam);

    if (message == WM_NCDESTROY) {
        strip->m_hwnd = nullptr;
        SetWindowLongA(hwnd, GWL_USERDATA, 0);
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    return strip->handle_message(message, wparam, lparam);
}

int TabStrip::client_width() const
{
    RECT rect = {};
    GetClientRect(m_hwnd, &rect);
    return rect.right - rect.left;
}

int TabStrip::tab_width_for(int width) const
{
    if (m_titles.is_empty())
        return 0;

    int available = width - new_tab_button_width - 4;
    if (available < min_tab_width)
        return min_tab_width;

    int width_per_tab = available / static_cast<int>(m_titles.size());
    if (width_per_tab > max_tab_width)
        return max_tab_width;
    if (width_per_tab < min_tab_width)
        return min_tab_width;
    return width_per_tab;
}

Optional<size_t> TabStrip::tab_at_x(int x) const
{
    if (x < 0 || m_titles.is_empty())
        return {};

    int tab_width = tab_width_for(client_width());
    if (tab_width <= 0)
        return {};

    auto index = static_cast<size_t>(x / tab_width);
    if (index >= m_titles.size())
        return {};
    return index;
}

bool TabStrip::is_over_new_tab_button(int x) const
{
    int tab_width = tab_width_for(client_width());
    int left = static_cast<int>(m_titles.size()) * tab_width + 4;
    int width = client_width();
    if (left + new_tab_button_width > width)
        return false;
    return x >= left && x < left + new_tab_button_width;
}

LRESULT TabStrip::handle_message(UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_MOUSEACTIVATE:
        // Clicking a tab should not steal keyboard focus from the web content view.
        return MA_NOACTIVATE;

    case WM_SIZE:
        InvalidateRect(m_hwnd, nullptr, FALSE);
        return 0;

    case WM_ERASEBKGND:
        return 1;

    case WM_PAINT: {
        PAINTSTRUCT paint_struct = {};
        HDC hdc = BeginPaint(m_hwnd, &paint_struct);
        paint(hdc);
        EndPaint(m_hwnd, &paint_struct);
        return 0;
    }

    case WM_LBUTTONDOWN: {
        auto x = static_cast<int>(static_cast<short>(LOWORD(lparam)));
        if (auto index = tab_at_x(x); index.has_value()) {
            if (on_select_tab)
                on_select_tab(*index);
            return 0;
        }
        if (is_over_new_tab_button(x)) {
            if (on_new_tab)
                on_new_tab();
            return 0;
        }
        return 0;
    }

    case WM_MBUTTONDOWN: {
        auto x = static_cast<int>(static_cast<short>(LOWORD(lparam)));
        if (auto index = tab_at_x(x); index.has_value()) {
            if (on_close_tab)
                on_close_tab(*index);
            return 0;
        }
        return 0;
    }

    default:
        break;
    }

    return DefWindowProcA(m_hwnd, message, wparam, lparam);
}

static void fill_rect_with_system_color(HDC hdc, RECT const& rect, int color_index)
{
    HBRUSH brush = GetSysColorBrush(color_index);
    if (brush)
        FillRect(hdc, &rect, brush);
}

void TabStrip::paint(HDC hdc)
{
    RECT client = {};
    GetClientRect(m_hwnd, &client);
    auto width = client.right - client.left;
    auto height = client.bottom - client.top;

    fill_rect_with_system_color(hdc, client, COLOR_BTNFACE);

    auto old_font = static_cast<HFONT>(SelectObject(hdc, GetStockObject(DEFAULT_GUI_FONT)));
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, GetSysColor(COLOR_BTNTEXT));

    int tab_width = tab_width_for(width);
    for (size_t i = 0; i < m_titles.size() && tab_width > 0; ++i) {
        int left = static_cast<int>(i) * tab_width;
        if (left >= width)
            break;
        int right = min(width, left + tab_width);
        bool active = i == m_active_tab;
        int top = active ? 0 : 2;

        RECT tab_rect { left, top, right, height };
        fill_rect_with_system_color(hdc, tab_rect, COLOR_BTNFACE);

        // 3D edges: highlight on the top/left, shadow on the right (and bottom for inactive tabs).
        RECT top_edge { left, top, right, top + 1 };
        RECT left_edge { left, top, left + 1, height };
        RECT right_edge { right - 1, top, right, height };
        fill_rect_with_system_color(hdc, top_edge, COLOR_3DHILIGHT);
        fill_rect_with_system_color(hdc, left_edge, COLOR_3DHILIGHT);
        fill_rect_with_system_color(hdc, right_edge, COLOR_3DSHADOW);
        if (!active) {
            RECT bottom_edge { left, height - 1, right, height };
            fill_rect_with_system_color(hdc, bottom_edge, COLOR_3DSHADOW);
        }

        RECT text_rect = tab_rect;
        text_rect.left += 5;
        text_rect.right -= 5;
        auto const& title = m_titles[i];
        DrawTextA(hdc, title.characters(), static_cast<int>(title.length()), &text_rect,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    // "New Tab" button.
    int new_tab_left = static_cast<int>(m_titles.size()) * tab_width + 4;
    if (tab_width > 0 && new_tab_left + new_tab_button_width <= width) {
        RECT button_rect { new_tab_left, 3, new_tab_left + new_tab_button_width, height - 1 };
        fill_rect_with_system_color(hdc, button_rect, COLOR_BTNFACE);

        RECT top_edge { button_rect.left, button_rect.top, button_rect.right, button_rect.top + 1 };
        RECT left_edge { button_rect.left, button_rect.top, button_rect.left + 1, button_rect.bottom };
        RECT bottom_edge { button_rect.left, button_rect.bottom - 1, button_rect.right, button_rect.bottom };
        RECT right_edge { button_rect.right - 1, button_rect.top, button_rect.right, button_rect.bottom };
        fill_rect_with_system_color(hdc, top_edge, COLOR_3DHILIGHT);
        fill_rect_with_system_color(hdc, left_edge, COLOR_3DHILIGHT);
        fill_rect_with_system_color(hdc, bottom_edge, COLOR_3DSHADOW);
        fill_rect_with_system_color(hdc, right_edge, COLOR_3DSHADOW);

        char const* label = "New Tab";
        DrawTextA(hdc, label, static_cast<int>(strlen(label)), &button_rect,
            DT_SINGLELINE | DT_VCENTER | DT_CENTER | DT_NOPREFIX);
    }

    SelectObject(hdc, old_font);
}

}
