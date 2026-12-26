/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/Function.h>
#include <AK/Optional.h>
#include <AK/Span.h>
#include <AK/Vector.h>
#include <UI/Win32/Win32.h>

namespace Ladybird {

// A tiny owner-drawn tab strip (GDI only, no comctl32 dependency).
class TabStrip {
public:
    static constexpr char const* window_class_name = "LadybirdTabStrip";
    static void register_window_class();

    explicit TabStrip(HWND parent);
    ~TabStrip();

    HWND hwnd() const { return m_hwnd; }
    void set_window_rect(int x, int y, int width, int height);
    void set_tabs(ReadonlySpan<ByteString> titles, size_t active_index);

    Function<void(size_t)> on_select_tab;
    Function<void(size_t)> on_close_tab;
    Function<void()> on_new_tab;

private:
    static LRESULT CALLBACK window_proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle_message(UINT, WPARAM, LPARAM);

    int client_width() const;
    int tab_width_for(int width) const;
    Optional<size_t> tab_at_x(int x) const;
    bool is_over_new_tab_button(int x) const;
    void paint(HDC);

    HWND m_hwnd { nullptr };
    Vector<ByteString> m_titles;
    size_t m_active_tab { 0 };
};

}
