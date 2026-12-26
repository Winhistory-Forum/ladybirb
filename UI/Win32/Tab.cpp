/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <UI/Win32/BrowserWindow.h>
#include <UI/Win32/Tab.h>

namespace Ladybird {

Tab::Tab(BrowserWindow& window, RefPtr<WebView::WebContentClient> parent_client, size_t page_index)
    : m_window(window)
{
    m_view = make<WebContentView>(window.hwnd(), move(parent_client), page_index);
}

Tab::~Tab() = default;

void Tab::navigate(URL::URL const& url)
{
    m_view->load(url);
}

void Tab::request_close()
{
    // Ask WebContent first (it may want to run unload handlers / confirm). If the user asks again while the
    // process is unresponsive, honor the request and close the tab immediately.
    if (!m_already_requested_close) {
        m_already_requested_close = true;
        m_view->request_close();
        return;
    }

    if (auto index = m_window.tab_index(*this); index.has_value())
        m_window.close_tab(*index);
}

}
