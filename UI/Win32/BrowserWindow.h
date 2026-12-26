/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/NonnullOwnPtr.h>
#include <AK/Optional.h>
#include <AK/OwnPtr.h>
#include <AK/Vector.h>
#include <LibGfx/Rect.h>
#include <LibURL/URL.h>
#include <LibWeb/HTML/ActivateTab.h>
#include <LibWeb/HTML/WebViewHints.h>
#include <LibWebView/Forward.h>
#include <UI/Win32/Tab.h>
#include <UI/Win32/TabStrip.h>
#include <UI/Win32/Win32.h>

namespace Ladybird {

class Application;

// The main browser frame: title bar + menu bar, a toolbar row (Back/Forward/Reload/Home/New Tab + address bar),
// an owner-drawn tab strip, the active tab's WebContentView, and a GDI status bar.
class BrowserWindow {
    AK_MAKE_NONCOPYABLE(BrowserWindow);
    AK_MAKE_NONMOVABLE(BrowserWindow);

public:
    static constexpr char const* window_class_name = "LadybirdBrowserWindow";
    static void register_window_class();

    static NonnullOwnPtr<BrowserWindow> create(Application&);

    explicit BrowserWindow(Application&);
    ~BrowserWindow();

    HWND hwnd() const { return m_hwnd; }
    Application& application() { return m_application; }

    void show();
    void activate();
    void set_window_rect(Gfx::IntRect const&);

    Tab& create_new_tab(Web::HTML::ActivateTab);
    Tab& create_new_tab(Web::HTML::ActivateTab, Tab& parent, Optional<u64> page_index);
    Tab& new_tab_from_url(URL::URL const&, Web::HTML::ActivateTab);

    Tab* current_tab();
    Tab const* current_tab() const;
    Optional<size_t> tab_index(Tab const&) const;
    size_t tab_count() const { return m_tabs.size(); }

    void select_tab(size_t index);
    void close_tab(size_t index);
    void request_to_close_tab(size_t index);

    void navigate_to_address();
    void focus_address_bar();
    void focus_web_view();
    void open_file();

private:
    static LRESULT CALLBACK window_proc(HWND, UINT, WPARAM, LPARAM);
    static LRESULT CALLBACK address_edit_proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle_message(UINT, WPARAM, LPARAM);

    void create_menu();
    void create_controls();
    Tab& add_tab(OwnPtr<Tab>, Web::HTML::ActivateTab);
    void initialize_tab(Tab&);

    void layout_children();
    void update_tab_strip();
    void update_window_title();
    void update_address_bar();
    void update_navigation_buttons();
    void set_status_text(ByteString);
    void paint_status_bar(HDC);
    void on_command(UINT command_id);

    void on_tab_title_changed(Tab&, ByteString const&);
    void on_tab_url_changed(Tab&, URL::URL const&);
    void on_tab_load_started(Tab&, URL::URL const&);
    void on_tab_load_finished(Tab&, URL::URL const&);

    Application& m_application;
    HWND m_hwnd { nullptr };
    HMENU m_menu { nullptr };

    HWND m_back_button { nullptr };
    HWND m_forward_button { nullptr };
    HWND m_reload_button { nullptr };
    HWND m_home_button { nullptr };
    HWND m_new_tab_button { nullptr };
    HWND m_address_edit { nullptr };
    WNDPROC m_address_edit_proc { nullptr };
    HWND m_go_button { nullptr };
    OwnPtr<TabStrip> m_tab_strip;

    Vector<OwnPtr<Tab>> m_tabs;
    size_t m_current_tab { 0 };
    ByteString m_status_text;
    bool m_layout_ready { false };
};

}
