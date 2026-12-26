/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/ByteString.h>
#include <AK/NonnullRefPtr.h>
#include <AK/Vector.h>
#include <LibWebView/Menu.h>
#include <UI/Win32/StringUtils.h>
#include <UI/Win32/Win32Menu.h>

namespace Ladybird {

namespace {

struct NativeMenu {
    HMENU menu { nullptr };
    Vector<NonnullRefPtr<WebView::Action>> actions;
    Vector<HMENU> submenus;
};

static HMENU build_native_menu(NativeMenu& native_menu, WebView::Menu& menu)
{
    HMENU hmenu = CreatePopupMenu();
    if (!hmenu)
        return nullptr;

    for (auto const& item : menu.items()) {
        item.visit(
            [&](NonnullRefPtr<WebView::Action> const& action) {
                if (!action->visible())
                    return;

                UINT flags = MF_STRING;
                if (!action->enabled())
                    flags |= MF_GRAYED;
                if (action->is_checkable() && action->checked())
                    flags |= MF_CHECKED;

                native_menu.actions.append(action);
                auto command_id = static_cast<UINT>(native_menu.actions.size());
                auto text = to_ansi_byte_string(action->text());
                AppendMenuA(hmenu, flags, command_id, text.characters());
            },
            [&](NonnullRefPtr<WebView::Menu> const& submenu) {
                HMENU child = build_native_menu(native_menu, *submenu);
                if (!child)
                    return;

                native_menu.submenus.append(child);
                auto title = to_ansi_byte_string(submenu->title());
                AppendMenuA(hmenu, MF_POPUP, reinterpret_cast<UINT_PTR>(child), title.characters());
            },
            [&](WebView::Separator) {
                AppendMenuA(hmenu, MF_SEPARATOR, 0, nullptr);
            });
    }

    return hmenu;
}

}

void win32_show_popup_menu(HWND owner, WebView::Menu& menu, POINT screen_position)
{
    NativeMenu native_menu;
    HMENU hmenu = build_native_menu(native_menu, menu);
    if (!hmenu)
        return;

    auto command_id = TrackPopupMenu(hmenu, TPM_LEFTALIGN | TPM_TOPALIGN | TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY,
        screen_position.x, screen_position.y, 0, owner, nullptr);

    DestroyMenu(hmenu);
    native_menu.submenus.clear();

    if (command_id == 0 || static_cast<size_t>(command_id) > native_menu.actions.size())
        return;

    auto action = native_menu.actions[command_id - 1];
    if (!action->enabled())
        return;

    if (action->is_checkable())
        action->set_checked(!action->checked());
    action->activate();
}

}
