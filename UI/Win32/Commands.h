/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/Types.h>

namespace Ladybird {

// WM_COMMAND ids shared by the menu bar, the toolbar buttons and the accelerator table.
enum CommandID : u32 {
    ID_NAVIGATE_BACK = 40001,
    ID_NAVIGATE_FORWARD,
    ID_RELOAD,
    ID_GO_HOME,
    ID_FOCUS_ADDRESS,
    ID_GO_ADDRESS,
    ID_NEW_TAB,
    ID_NEW_WINDOW,
    ID_OPEN_FILE,
    ID_CLOSE_TAB,
    ID_NEXT_TAB,
    ID_PREVIOUS_TAB,
    ID_SELECT_TAB_1, // Ctrl+1 .. Ctrl+8 use ID_SELECT_TAB_1 + (n - 1)
    ID_SELECT_TAB_2,
    ID_SELECT_TAB_3,
    ID_SELECT_TAB_4,
    ID_SELECT_TAB_5,
    ID_SELECT_TAB_6,
    ID_SELECT_TAB_7,
    ID_SELECT_TAB_8,
    ID_SELECT_TAB_9,
    ID_EDIT_COPY,
    ID_EDIT_PASTE,
    ID_EDIT_SELECT_ALL,
    ID_ZOOM_IN,
    ID_ZOOM_OUT,
    ID_RESET_ZOOM,
    ID_VIEW_SOURCE,
    ID_ABOUT,
    ID_EXIT,
    ID_FOCUS_TOGGLE,
};

constexpr u32 ID_ADDRESS_EDIT = 41000;

}
