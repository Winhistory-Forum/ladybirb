/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/OwnPtr.h>
#include <AK/RefPtr.h>
#include <LibURL/URL.h>
#include <LibWebView/Forward.h>
#include <UI/Win32/WebContentView.h>

namespace Ladybird {

class BrowserWindow;

// One browser tab: owns the WebContentView (and therefore a WebContent page) and its title.
class Tab {
    AK_MAKE_NONCOPYABLE(Tab);
    AK_MAKE_NONMOVABLE(Tab);

public:
    Tab(BrowserWindow&, RefPtr<WebView::WebContentClient> parent_client = nullptr, size_t page_index = 0);
    ~Tab();

    WebContentView& view() { return *m_view; }
    WebContentView const& view() const { return *m_view; }

    ByteString const& title() const { return m_title; }
    void set_title(ByteString title) { m_title = move(title); }

    void navigate(URL::URL const&);
    void request_close();

private:
    BrowserWindow& m_window;
    OwnPtr<WebContentView> m_view;
    ByteString m_title { "New Tab" };
    bool m_already_requested_close { false };
};

}
