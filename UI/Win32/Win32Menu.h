/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <UI/Win32/Win32.h>

namespace WebView {
class Menu;
}

namespace Ladybird {

// Presents a WebView::Menu (the UI-agnostic menu model used by page/link/image context menus) as a native
// Win32 popup menu at the given screen position, and activates the action the user picked.
void win32_show_popup_menu(HWND owner, WebView::Menu& menu, POINT screen_position);

}
