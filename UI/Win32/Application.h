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
#include <LibWebView/Application.h>
#include <UI/Win32/BrowserWindow.h>
#include <UI/Win32/Win32.h>

namespace Ladybird {

class Application final : public WebView::Application {
    WEB_VIEW_APPLICATION(Application)

public:
    virtual ~Application() override;

    BrowserWindow& create_window(Vector<URL::URL> const& initial_urls);
    BrowserWindow& new_window(Vector<URL::URL> const& initial_urls, Tab* parent_tab = nullptr, Optional<u64> page_index = {}, Optional<Gfx::IntRect> window_rect = {});

    BrowserWindow* active_window() const { return m_active_window; }
    void set_active_window(BrowserWindow& window) { m_active_window = &window; }

    void window_was_destroyed(BrowserWindow&);

    // Runs the Win32 message pump, interleaved with the LibCore event loop (which services IPC sockets, timers, etc.).
    int run();

private:
    explicit Application();

    virtual Optional<WebView::ViewImplementation&> active_web_view() const override;
    virtual Optional<WebView::ViewImplementation&> open_blank_new_tab(Web::HTML::ActivateTab) const override;

    virtual Optional<ByteString> ask_user_for_download_path(StringView file) const override;
    virtual void display_download_confirmation_dialog(StringView download_name, LexicalPath const& path) const override;
    virtual void display_error_dialog(StringView error_message) const override;

    virtual Utf16String clipboard_text() const override;
    virtual Vector<Web::Clipboard::SystemClipboardRepresentation> clipboard_entries() const override;
    virtual void insert_clipboard_entry(Web::Clipboard::SystemClipboardRepresentation) override;

    void create_accelerator_table();
    void reap_destroyed_windows();

    HACCEL m_accelerators { nullptr };
    BrowserWindow* m_active_window { nullptr };
    Vector<OwnPtr<BrowserWindow>> m_windows;
    Vector<BrowserWindow*> m_destroyed_windows;
};

}
