/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Assertions.h>
#include <AK/ByteString.h>
#include <AK/Format.h>
#include <AK/Vector.h>
#include <LibCore/Resource.h>
#include <LibGfx/Bitmap.h>
#include <LibGfx/Color.h>
#include <LibGfx/Palette.h>
#include <LibGfx/SystemTheme.h>
#include <LibWeb/HTML/ColorPickerUpdateState.h>
#include <LibWebView/Application.h>
#include <LibWebView/Menu.h>
#include <LibWebView/WebContentClient.h>
#include <UI/Win32/StringUtils.h>
#include <UI/Win32/WebContentView.h>
#include <UI/Win32/Win32Menu.h>

#include <stdlib.h>
#include <string.h>

#ifndef WHEEL_DELTA
#    define WHEEL_DELTA 120
#endif

namespace Ladybird {

static constexpr int wheel_scroll_lines = 3;
static constexpr int wheel_scroll_step = 24; // pixels per line, same as the Qt port

// IDC_HAND was added in Windows 98/2000. Loading it by number on Windows 95 just fails and we fall back
// to the arrow, which is why this is a raw constant rather than the IDC_HAND macro.
static constexpr int win2000_hand_cursor_id = 32649;


void WebContentView::register_window_class()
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
        dbgln("Failed to register the WebContentView window class");

    registered = true;
}

static Core::AnonymousBuffer make_win95_system_theme()
{
    auto theme_ini = MUST(Core::Resource::load_from_uri("resource://themes/Default.ini"sv));
    auto theme = Gfx::load_system_theme(theme_ini->filesystem_path().to_byte_string()).release_value_but_fixme_should_propagate_errors();

    auto palette = Gfx::Palette { Gfx::PaletteImpl::create_with_anonymous_buffer(theme) };

    auto system_color = [](int color_index) -> Gfx::Color {
        return Gfx::Color::from_bgra(0xff000000u | static_cast<u32>(GetSysColor(color_index)));
    };

    palette.set_color(Gfx::ColorRole::Window, system_color(COLOR_BTNFACE));
    palette.set_color(Gfx::ColorRole::WindowText, system_color(COLOR_BTNTEXT));
    palette.set_color(Gfx::ColorRole::Base, system_color(COLOR_WINDOW));
    palette.set_color(Gfx::ColorRole::BaseText, system_color(COLOR_WINDOWTEXT));
    palette.set_color(Gfx::ColorRole::Button, system_color(COLOR_BTNFACE));
    palette.set_color(Gfx::ColorRole::ButtonText, system_color(COLOR_BTNTEXT));
    palette.set_color(Gfx::ColorRole::ThreedHighlight, system_color(COLOR_3DHILIGHT));
    palette.set_color(Gfx::ColorRole::ThreedShadow1, system_color(COLOR_3DSHADOW));
    palette.set_color(Gfx::ColorRole::ThreedShadow2, system_color(COLOR_3DDKSHADOW));
    palette.set_color(Gfx::ColorRole::HoverHighlight, system_color(COLOR_HIGHLIGHT));
    palette.set_color(Gfx::ColorRole::Selection, system_color(COLOR_HIGHLIGHT));
    palette.set_color(Gfx::ColorRole::SelectionText, system_color(COLOR_HIGHLIGHTTEXT));
    palette.set_color(Gfx::ColorRole::InactiveSelection, system_color(COLOR_BTNFACE));
    palette.set_color(Gfx::ColorRole::InactiveSelectionText, system_color(COLOR_BTNTEXT));
    palette.set_color(Gfx::ColorRole::MenuBase, system_color(COLOR_MENU));
    palette.set_color(Gfx::ColorRole::MenuBaseText, system_color(COLOR_MENUTEXT));
    palette.set_color(Gfx::ColorRole::MenuSelection, system_color(COLOR_HIGHLIGHT));
    palette.set_color(Gfx::ColorRole::MenuSelectionText, system_color(COLOR_HIGHLIGHTTEXT));
    palette.set_color(Gfx::ColorRole::Tooltip, system_color(COLOR_INFOBK));
    palette.set_color(Gfx::ColorRole::TooltipText, system_color(COLOR_INFOTEXT));
    palette.set_color(Gfx::ColorRole::Link, Gfx::Color::from_bgra(0xff0000ee));
    palette.set_color(Gfx::ColorRole::VisitedLink, Gfx::Color::from_bgra(0xff551a8b));
    palette.set_color(Gfx::ColorRole::ActiveLink, Gfx::Color::from_bgra(0xff0000ee));
    palette.set_flag(Gfx::FlagRole::IsDark, false);

    return theme;
}

static Web::UIEvents::KeyModifier current_key_modifiers()
{
    auto modifiers = Web::UIEvents::KeyModifier::Mod_None;
    if (GetKeyState(VK_SHIFT) & 0x8000)
        modifiers |= Web::UIEvents::KeyModifier::Mod_Shift;
    if (GetKeyState(VK_CONTROL) & 0x8000)
        modifiers |= Web::UIEvents::KeyModifier::Mod_Ctrl;
    if (GetKeyState(VK_MENU) & 0x8000)
        modifiers |= Web::UIEvents::KeyModifier::Mod_Alt;
    return modifiers;
}

static Web::UIEvents::MouseButton current_mouse_buttons()
{
    auto buttons = Web::UIEvents::MouseButton::None;
    if (GetKeyState(VK_LBUTTON) & 0x8000)
        buttons |= Web::UIEvents::MouseButton::Primary;
    if (GetKeyState(VK_RBUTTON) & 0x8000)
        buttons |= Web::UIEvents::MouseButton::Secondary;
    if (GetKeyState(VK_MBUTTON) & 0x8000)
        buttons |= Web::UIEvents::MouseButton::Middle;
    return buttons;
}

static Web::UIEvents::KeyCode keycode_from_virtual_key(UINT virtual_key, LPARAM lparam)
{
    if (virtual_key >= '0' && virtual_key <= '9')
        return static_cast<Web::UIEvents::KeyCode>(Web::UIEvents::KeyCode::Key_0 + (virtual_key - '0'));
    if (virtual_key >= 'A' && virtual_key <= 'Z')
        return static_cast<Web::UIEvents::KeyCode>(Web::UIEvents::KeyCode::Key_A + (virtual_key - 'A'));
    if (virtual_key >= VK_F1 && virtual_key <= VK_F12)
        return static_cast<Web::UIEvents::KeyCode>(Web::UIEvents::KeyCode::Key_F1 + (virtual_key - VK_F1));
    if (virtual_key >= VK_NUMPAD0 && virtual_key <= VK_NUMPAD9)
        return static_cast<Web::UIEvents::KeyCode>(Web::UIEvents::KeyCode::Key_0 + (virtual_key - VK_NUMPAD0));

    bool extended = (lparam & (1 << 24)) != 0;
    auto scan_code = static_cast<UINT>((lparam >> 16) & 0xff);

    switch (virtual_key) {
    case VK_BACK:
        return Web::UIEvents::KeyCode::Key_Backspace;
    case VK_TAB:
        return Web::UIEvents::KeyCode::Key_Tab;
    case VK_RETURN:
        return Web::UIEvents::KeyCode::Key_Return;
    case VK_SHIFT:
        return scan_code == 0x36 ? Web::UIEvents::KeyCode::Key_RightShift : Web::UIEvents::KeyCode::Key_LeftShift;
    case VK_CONTROL:
        return extended ? Web::UIEvents::KeyCode::Key_RightControl : Web::UIEvents::KeyCode::Key_LeftControl;
    case VK_MENU:
        return extended ? Web::UIEvents::KeyCode::Key_RightAlt : Web::UIEvents::KeyCode::Key_LeftAlt;
    case VK_PAUSE:
        return Web::UIEvents::KeyCode::Key_PauseBreak;
    case VK_CAPITAL:
        return Web::UIEvents::KeyCode::Key_CapsLock;
    case VK_ESCAPE:
        return Web::UIEvents::KeyCode::Key_Escape;
    case VK_SPACE:
        return Web::UIEvents::KeyCode::Key_Space;
    case VK_PRIOR:
        return Web::UIEvents::KeyCode::Key_PageUp;
    case VK_NEXT:
        return Web::UIEvents::KeyCode::Key_PageDown;
    case VK_END:
        return Web::UIEvents::KeyCode::Key_End;
    case VK_HOME:
        return Web::UIEvents::KeyCode::Key_Home;
    case VK_LEFT:
        return Web::UIEvents::KeyCode::Key_Left;
    case VK_UP:
        return Web::UIEvents::KeyCode::Key_Up;
    case VK_RIGHT:
        return Web::UIEvents::KeyCode::Key_Right;
    case VK_DOWN:
        return Web::UIEvents::KeyCode::Key_Down;
    case VK_SNAPSHOT:
        return Web::UIEvents::KeyCode::Key_PrintScreen;
    case VK_INSERT:
        return Web::UIEvents::KeyCode::Key_Insert;
    case VK_DELETE:
        return Web::UIEvents::KeyCode::Key_Delete;
    case VK_NUMLOCK:
        return Web::UIEvents::KeyCode::Key_NumLock;
    case VK_SCROLL:
        return Web::UIEvents::KeyCode::Key_ScrollLock;
    case VK_MULTIPLY:
        return Web::UIEvents::KeyCode::Key_Asterisk;
    case VK_ADD:
        return Web::UIEvents::KeyCode::Key_Plus;
    case VK_SUBTRACT:
        return Web::UIEvents::KeyCode::Key_Minus;
    case VK_DECIMAL:
        return Web::UIEvents::KeyCode::Key_Period;
    case VK_DIVIDE:
        return Web::UIEvents::KeyCode::Key_Slash;
    default:
        return Web::UIEvents::KeyCode::Key_Invalid;
    }
}

WebContentView::WebContentView(HWND parent, RefPtr<WebView::WebContentClient> parent_client, size_t page_index)
{
    m_client_state.client = move(parent_client);
    m_client_state.page_index = page_index;

    register_window_class();

    RECT parent_rect = {};
    GetClientRect(parent, &parent_rect);
    m_viewport_size = { parent_rect.right - parent_rect.left, parent_rect.bottom - parent_rect.top };

    m_hwnd = CreateWindowExA(0, window_class_name, "", WS_CHILD | WS_CLIPSIBLINGS, 0, 0, 0, 0, parent, nullptr, GetModuleHandleA(nullptr), this);
    VERIFY(m_hwnd);

    m_current_cursor = LoadCursorA(nullptr, IDC_ARROW);

    on_ready_to_paint = [this]() {
        present_ready_bitmap();
    };

    on_cursor_change = [this](Gfx::Cursor const& cursor) {
        update_cursor(cursor);
    };

    install_context_menu(page_context_menu());
    install_context_menu(link_context_menu());
    install_context_menu(image_context_menu());
    install_context_menu(media_context_menu());

    initialize_client(m_client_state.client ? CreateNewClient::No : CreateNewClient::Yes);
}

WebContentView::~WebContentView()
{
    destroy_dib();
    if (m_hwnd) {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
    }
}

void WebContentView::focus()
{
    if (m_hwnd)
        SetFocus(m_hwnd);
}

LRESULT CALLBACK WebContentView::window_proc(HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
    if (message == WM_NCCREATE) {
        auto* create_struct = reinterpret_cast<CREATESTRUCTA*>(lparam);
        auto* view = reinterpret_cast<WebContentView*>(create_struct->lpCreateParams);
        SetWindowLongA(hwnd, GWL_USERDATA, reinterpret_cast<LONG>(view));
        if (view)
            view->m_hwnd = hwnd;
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    auto* view = reinterpret_cast<WebContentView*>(GetWindowLongA(hwnd, GWL_USERDATA));
    if (!view)
        return DefWindowProcA(hwnd, message, wparam, lparam);

    if (message == WM_NCDESTROY) {
        view->m_hwnd = nullptr;
        SetWindowLongA(hwnd, GWL_USERDATA, 0);
        return DefWindowProcA(hwnd, message, wparam, lparam);
    }

    return view->handle_message(message, wparam, lparam);
}

LRESULT WebContentView::handle_message(UINT message, WPARAM wparam, LPARAM lparam)
{
    switch (message) {
    case WM_SIZE: {
        auto width = static_cast<int>(LOWORD(lparam));
        auto height = static_cast<int>(HIWORD(lparam));

        if (m_client_state.client) {
            update_viewport_size();
            handle_resize();
        }

        // Only keep a DIB around for visible tabs; hidden tabs get one in WM_SHOWWINDOW when they are selected.
        if (width > 0 && height > 0 && IsWindowVisible(m_hwnd)) {
            ensure_dib(width, height);
            paint_bitmap_into_dib();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_SHOWWINDOW:
        if (wparam) {
            if (m_client_state.client)
                set_system_visibility_state(Web::HTML::VisibilityState::Visible);

            RECT rect = {};
            GetClientRect(m_hwnd, &rect);
            ensure_dib(rect.right - rect.left, rect.bottom - rect.top);
            paint_bitmap_into_dib();
            InvalidateRect(m_hwnd, nullptr, FALSE);
        } else if (m_client_state.client) {
            set_system_visibility_state(Web::HTML::VisibilityState::Hidden);
        }
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT paint = {};
        HDC hdc = BeginPaint(m_hwnd, &paint);
        if (m_use_indexed_output && m_palette && m_dib8_dc) {
            auto old_palette = SelectPalette(hdc, m_palette, FALSE);
            RealizePalette(hdc);
            BitBlt(hdc, 0, 0, m_dib_width, m_dib_height, m_dib8_dc, 0, 0, SRCCOPY);
            SelectPalette(hdc, old_palette, TRUE);
        } else if (m_dib_dc && m_dib) {
            BitBlt(hdc, 0, 0, m_dib_width, m_dib_height, m_dib_dc, 0, 0, SRCCOPY);
        } else {
            FillRect(hdc, &paint.rcPaint, static_cast<HBRUSH>(GetStockObject(WHITE_BRUSH)));
        }
        EndPaint(m_hwnd, &paint);
        return 0;
    }

    case WM_QUERYNEWPALETTE: {
        if (m_use_indexed_output && m_palette) {
            auto hdc = reinterpret_cast<HDC>(wparam);
            auto old_palette = SelectPalette(hdc, m_palette, FALSE);
            BOOL realized = RealizePalette(hdc);
            SelectPalette(hdc, old_palette, TRUE);
            if (realized)
                InvalidateRect(m_hwnd, nullptr, FALSE);
            return TRUE;
        }
        return FALSE;
    }

    case WM_PALETTECHANGED: {
        if (reinterpret_cast<HWND>(wparam) != m_hwnd && m_use_indexed_output && m_palette) {
            auto hdc = GetDC(m_hwnd);
            auto old_palette = SelectPalette(hdc, m_palette, TRUE);
            BOOL realized = RealizePalette(hdc);
            SelectPalette(hdc, old_palette, TRUE);
            ReleaseDC(m_hwnd, hdc);
            if (realized)
                InvalidateRect(m_hwnd, nullptr, FALSE);
        }
        return 0;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_SETFOCUS:
        if (m_client_state.client)
            client().async_set_has_focus(m_client_state.page_index, true);
        return 0;

    case WM_KILLFOCUS:
        if (m_client_state.client)
            client().async_set_has_focus(m_client_state.page_index, false);
        return 0;

    case WM_CANCELMODE:
        if (GetCapture() == m_hwnd)
            ReleaseCapture();
        break;

    case WM_SETCURSOR:
        if (LOWORD(lparam) == HTCLIENT) {
            SetCursor(m_current_cursor ? m_current_cursor : LoadCursorA(nullptr, IDC_ARROW));
            return TRUE;
        }
        break;

    case WM_MOUSEMOVE:
        enqueue_mouse_event(Web::MouseEvent::Type::MouseMove, lparam, Web::UIEvents::MouseButton::None);
        return 0;

    case WM_LBUTTONDOWN: {
        SetFocus(m_hwnd);
        SetCapture(m_hwnd);

        auto x = static_cast<int>(static_cast<short>(LOWORD(lparam)));
        auto y = static_cast<int>(static_cast<short>(HIWORD(lparam)));
        auto now = static_cast<DWORD>(GetMessageTime());
        auto drag_distance = GetSystemMetrics(SM_CXDRAG);

        if (m_click_count > 0 && now - m_last_click_time <= static_cast<DWORD>(GetDoubleClickTime())
            && abs(x - m_last_click_x) + abs(y - m_last_click_y) < drag_distance) {
            ++m_click_count;
        } else {
            m_click_count = 1;
        }

        m_last_click_time = now;
        m_last_click_x = x;
        m_last_click_y = y;

        auto type = Web::MouseEvent::Type::MouseDown;
        if (m_click_count == 2) {
            type = Web::MouseEvent::Type::DoubleClick;
        } else if (m_click_count == 3) {
            type = Web::MouseEvent::Type::TripleClick;
            m_click_count = 0;
        }

        enqueue_mouse_event(type, lparam, Web::UIEvents::MouseButton::Primary);
        return 0;
    }

    case WM_LBUTTONUP:
        if (GetCapture() == m_hwnd)
            ReleaseCapture();
        enqueue_mouse_event(Web::MouseEvent::Type::MouseUp, lparam, Web::UIEvents::MouseButton::Primary);
        return 0;

    case WM_RBUTTONDOWN:
        SetFocus(m_hwnd);
        SetCapture(m_hwnd);
        enqueue_mouse_event(Web::MouseEvent::Type::MouseDown, lparam, Web::UIEvents::MouseButton::Secondary);
        return 0;

    case WM_RBUTTONUP:
        if (GetCapture() == m_hwnd)
            ReleaseCapture();
        enqueue_mouse_event(Web::MouseEvent::Type::MouseUp, lparam, Web::UIEvents::MouseButton::Secondary);
        return 0;

    case WM_MBUTTONDOWN:
        SetFocus(m_hwnd);
        SetCapture(m_hwnd);
        enqueue_mouse_event(Web::MouseEvent::Type::MouseDown, lparam, Web::UIEvents::MouseButton::Middle);
        return 0;

    case WM_MBUTTONUP:
        if (GetCapture() == m_hwnd)
            ReleaseCapture();
        enqueue_mouse_event(Web::MouseEvent::Type::MouseUp, lparam, Web::UIEvents::MouseButton::Middle);
        return 0;

#ifdef WM_MOUSEWHEEL
    case WM_MOUSEWHEEL:
        enqueue_mouse_wheel_event(wparam, lparam);
        return 0;
#endif

    case WM_KEYDOWN:
        enqueue_key_event(Web::KeyEvent::Type::KeyDown, wparam, lparam);
        return 0;

    case WM_KEYUP:
        enqueue_key_event(Web::KeyEvent::Type::KeyUp, wparam, lparam);
        return 0;

    case WM_CHAR:
        // We translate the key down event to a code point ourselves (via ToAscii), so swallow WM_CHAR.
        return 0;

    default:
        break;
    }

    return DefWindowProcA(m_hwnd, message, wparam, lparam);
}

void WebContentView::initialize_client(CreateNewClient create_new_client)
{
    ViewImplementation::initialize_client(create_new_client);

    client().async_update_system_theme(m_client_state.page_index, make_win95_system_theme());
    client().async_set_window_size(m_client_state.page_index, viewport_size());
    update_viewport_size();
    update_screen_rects();
}

void WebContentView::update_zoom()
{
    ViewImplementation::update_zoom();
    update_viewport_size();
}

Web::DevicePixelSize WebContentView::viewport_size() const
{
    return m_viewport_size.to_type<Web::DevicePixels>();
}

Gfx::IntPoint WebContentView::to_content_position(Gfx::IntPoint widget_position) const
{
    return widget_position;
}

Gfx::IntPoint WebContentView::to_widget_position(Gfx::IntPoint content_position) const
{
    return content_position;
}

void WebContentView::update_viewport_size()
{
    RECT rect = {};
    GetClientRect(m_hwnd, &rect);
    m_viewport_size = { rect.right - rect.left, rect.bottom - rect.top };
    client().async_set_viewport_size(m_client_state.page_index, viewport_size());
}

void WebContentView::update_screen_rects()
{
    Vector<Web::DevicePixelRect> screen_rects;
    screen_rects.append(Web::DevicePixelRect { 0, 0, GetSystemMetrics(SM_CXSCREEN), GetSystemMetrics(SM_CYSCREEN) });
    client().async_update_screen_rects(m_client_state.page_index, screen_rects, 0);
}

void WebContentView::update_cursor(Gfx::Cursor const& cursor)
{
    cursor.visit(
        [this](Gfx::StandardCursor standard_cursor) {
            if (standard_cursor == Gfx::StandardCursor::Hidden) {
                m_current_cursor = nullptr;
                SetCursor(nullptr);
                return;
            }

            LPCSTR cursor_resource = IDC_ARROW;
            switch (standard_cursor) {
            case Gfx::StandardCursor::Arrow:
                cursor_resource = IDC_ARROW;
                break;
            case Gfx::StandardCursor::Crosshair:
                cursor_resource = IDC_CROSS;
                break;
            case Gfx::StandardCursor::IBeam:
                cursor_resource = IDC_IBEAM;
                break;
            case Gfx::StandardCursor::ResizeHorizontal:
            case Gfx::StandardCursor::ResizeColumn:
                cursor_resource = IDC_SIZEWE;
                break;
            case Gfx::StandardCursor::ResizeVertical:
            case Gfx::StandardCursor::ResizeRow:
                cursor_resource = IDC_SIZENS;
                break;
            case Gfx::StandardCursor::ResizeDiagonalTLBR:
                cursor_resource = IDC_SIZENWSE;
                break;
            case Gfx::StandardCursor::ResizeDiagonalBLTR:
                cursor_resource = IDC_SIZENESW;
                break;
            case Gfx::StandardCursor::Hand:
            case Gfx::StandardCursor::OpenHand:
                cursor_resource = MAKEINTRESOURCEA(win2000_hand_cursor_id);
                break;
            case Gfx::StandardCursor::Help:
                cursor_resource = IDC_HELP;
                break;
            case Gfx::StandardCursor::Wait:
                cursor_resource = IDC_WAIT;
                break;
            case Gfx::StandardCursor::Move:
            case Gfx::StandardCursor::Drag:
            case Gfx::StandardCursor::DragCopy:
                cursor_resource = IDC_SIZEALL;
                break;
            case Gfx::StandardCursor::Disallowed:
                cursor_resource = IDC_NO;
                break;
            default:
                cursor_resource = IDC_ARROW;
                break;
            }

            HCURSOR new_cursor = LoadCursorA(nullptr, cursor_resource);
            if (!new_cursor)
                new_cursor = LoadCursorA(nullptr, IDC_ARROW);

            m_current_cursor = new_cursor;
            SetCursor(m_current_cursor);
        },
        [this](Gfx::ImageCursor const&) {
            // FIXME: Build an HCURSOR from Gfx::ImageCursor bitmaps for CSS cursors; keep the current cursor for now.
        });
}

void WebContentView::ensure_dib(int width, int height)
{
    if (width <= 0 || height <= 0)
        return;
    if (m_dib && m_dib_width == width && m_dib_height == height)
        return;

    destroy_dib();

    BITMAPINFO bitmap_info = {};
    bitmap_info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap_info.bmiHeader.biWidth = width;
    bitmap_info.bmiHeader.biHeight = height; // Positive height: bottom-up DIB, the only kind Windows 95 GDI fully supports.
    bitmap_info.bmiHeader.biPlanes = 1;
    bitmap_info.bmiHeader.biBitCount = 32;
    bitmap_info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screen_dc = GetDC(nullptr);
    m_dib = CreateDIBSection(screen_dc, &bitmap_info, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screen_dc);
    if (!m_dib)
        return;

    m_dib_bits = bits;
    m_dib_width = width;
    m_dib_height = height;

    m_dib_dc = CreateCompatibleDC(nullptr);
    if (!m_dib_dc) {
        destroy_dib();
        return;
    }
    m_dib_previous_bitmap = static_cast<HBITMAP>(SelectObject(m_dib_dc, m_dib));

    // Start out white until the first frame arrives.
    for (int y = 0; y < m_dib_height; ++y) {
        auto* row = static_cast<u8*>(m_dib_bits) + static_cast<size_t>(y) * static_cast<size_t>(m_dib_width) * 4;
        memset(row, 0xff, static_cast<size_t>(m_dib_width) * 4);
    }

    HDC depth_dc = GetDC(nullptr);
    int bits_per_pixel = GetDeviceCaps(depth_dc, BITSPIXEL) * GetDeviceCaps(depth_dc, PLANES);
    m_use_indexed_output = bits_per_pixel <= 8;
    if (m_use_indexed_output) {
        ensure_palette(depth_dc);
        ensure_indexed_dib(depth_dc, width, height);
    }
    ReleaseDC(nullptr, depth_dc);
}

// The palette used for 8 bpp displays: a 6x6x6 RGB cube (0..215), a 20-step grey ramp (216..235) and
// a few black duplicates (236..255) so that every distinct colour we use fits in the 236 non-static
// entries of the Windows system palette.
static constexpr int indexed_display_levels[6] = { 0, 51, 102, 153, 204, 255 };
static constexpr int indexed_display_grey_count = 20;
static constexpr int indexed_display_grey_base = 216;

static u8 indexed_display_grey(int index)
{
    return static_cast<u8>(index * 255 / (indexed_display_grey_count - 1));
}

static void fill_indexed_display_colours(RGBQUAD* entries)
{
    int index = 0;
    for (int r = 0; r < 6; ++r) {
        for (int g = 0; g < 6; ++g) {
            for (int b = 0; b < 6; ++b) {
                entries[index].rgbRed = static_cast<BYTE>(indexed_display_levels[r]);
                entries[index].rgbGreen = static_cast<BYTE>(indexed_display_levels[g]);
                entries[index].rgbBlue = static_cast<BYTE>(indexed_display_levels[b]);
                entries[index].rgbReserved = 0;
                ++index;
            }
        }
    }
    for (int i = 0; i < indexed_display_grey_count; ++i) {
        auto grey = indexed_display_grey(i);
        entries[index].rgbRed = grey;
        entries[index].rgbGreen = grey;
        entries[index].rgbBlue = grey;
        entries[index].rgbReserved = 0;
        ++index;
    }
    while (index < 256) {
        entries[index].rgbRed = 0;
        entries[index].rgbGreen = 0;
        entries[index].rgbBlue = 0;
        entries[index].rgbReserved = 0;
        ++index;
    }
}

void WebContentView::ensure_palette(HDC screen_dc)
{
    if (m_palette)
        return;

    LOGPALETTE* log_palette = static_cast<LOGPALETTE*>(calloc(1, sizeof(LOGPALETTE) + 256 * sizeof(PALETTEENTRY)));
    if (!log_palette)
        return;
    log_palette->palVersion = 0x300;
    log_palette->palNumEntries = 256;

    RGBQUAD colours[256];
    fill_indexed_display_colours(colours);
    for (int i = 0; i < 256; ++i) {
        log_palette->palPalEntry[i].peRed = colours[i].rgbRed;
        log_palette->palPalEntry[i].peGreen = colours[i].rgbGreen;
        log_palette->palPalEntry[i].peBlue = colours[i].rgbBlue;
        log_palette->palPalEntry[i].peFlags = 0;
    }

    m_palette = CreatePalette(log_palette);
    free(log_palette);
    (void)screen_dc;
}

void WebContentView::ensure_indexed_dib(HDC screen_dc, int width, int height)
{
    if (m_dib8 || !m_use_indexed_output)
        return;

    auto* bitmap_info = static_cast<BITMAPINFO*>(calloc(1, sizeof(BITMAPINFOHEADER) + 256 * sizeof(RGBQUAD)));
    if (!bitmap_info)
        return;
    bitmap_info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap_info->bmiHeader.biWidth = width;
    bitmap_info->bmiHeader.biHeight = height; // bottom-up, same orientation as the 32 bpp DIB
    bitmap_info->bmiHeader.biPlanes = 1;
    bitmap_info->bmiHeader.biBitCount = 8;
    bitmap_info->bmiHeader.biCompression = BI_RGB;
    bitmap_info->bmiHeader.biClrUsed = 256;
    bitmap_info->bmiHeader.biClrImportant = 256;
    fill_indexed_display_colours(bitmap_info->bmiColors);

    void* bits = nullptr;
    m_dib8 = CreateDIBSection(screen_dc, bitmap_info, DIB_RGB_COLORS, &bits, nullptr, 0);
    free(bitmap_info);
    if (!m_dib8)
        return;

    m_dib8_bits = bits;
    m_dib8_stride = (width + 3) & ~3;
    m_dib8_dc = CreateCompatibleDC(nullptr);
    if (!m_dib8_dc) {
        destroy_indexed_dib();
        return;
    }
    m_dib8_previous_bitmap = static_cast<HBITMAP>(SelectObject(m_dib8_dc, m_dib8));

    // White is cube index 215 (5,5,5).
    memset(m_dib8_bits, 215, static_cast<size_t>(m_dib8_stride) * static_cast<size_t>(height));
}

void WebContentView::destroy_indexed_dib()
{
    if (m_dib8_dc) {
        if (m_dib8_previous_bitmap)
            SelectObject(m_dib8_dc, m_dib8_previous_bitmap);
        DeleteDC(m_dib8_dc);
        m_dib8_dc = nullptr;
        m_dib8_previous_bitmap = nullptr;
    }
    if (m_dib8) {
        DeleteObject(m_dib8);
        m_dib8 = nullptr;
    }
    m_dib8_bits = nullptr;
    m_dib8_stride = 0;
}

// Ordered-dithered conversion of the 32 bpp frame into the palette-indexed DIB.
static constexpr int bayer_4x4[4][4] = {
    { 0, 8, 2, 10 },
    { 12, 4, 14, 6 },
    { 3, 11, 1, 9 },
    { 15, 7, 13, 5 },
};

// (bayer - 7.5) * 51 / 16, rounded: spreads one quantisation step (+-25) across the matrix.
static constexpr int dither_offsets[16] = { -24, -21, -18, -14, -11, -8, -5, -2, 2, 5, 8, 11, 14, 18, 21, 24 };

static inline int clamp_channel(int value)
{
    return value < 0 ? 0 : (value > 255 ? 255 : value);
}

static inline u8 indexed_display_pick(int r, int g, int b)
{
    int qr = (r + 25) / 51;
    int qg = (g + 25) / 51;
    int qb = (b + 25) / 51;
    if (qr > 5)
        qr = 5;
    if (qg > 5)
        qg = 5;
    if (qb > 5)
        qb = 5;
    int lr = qr * 51, lg = qg * 51, lb = qb * 51;
    int cube_error = (r - lr) * (r - lr) + (g - lg) * (g - lg) + (b - lb) * (b - lb);

    int average = (r + g + b) / 3;
    int grey_index = (average * (indexed_display_grey_count - 1) + 127) / 255;
    if (grey_index >= indexed_display_grey_count)
        grey_index = indexed_display_grey_count - 1;
    int gv = indexed_display_grey(grey_index);
    int grey_error = (r - gv) * (r - gv) + (g - gv) * (g - gv) + (b - gv) * (b - gv);

    // Only use the grey ramp for (nearly) neutral colours. Pale tints are closer to a grey than to
    // the 6-level cube, but picking grey for them would throw away the colour (e.g. soft shadows).
    int max_channel = r > g ? (r > b ? r : b) : (g > b ? g : b);
    int min_channel = r < g ? (r < b ? r : b) : (g < b ? g : b);
    if (max_channel - min_channel < 24 && grey_error < cube_error)
        return static_cast<u8>(indexed_display_grey_base + grey_index);
    return static_cast<u8>(qr * 36 + qg * 6 + qb);
}

void WebContentView::convert_to_indexed()
{
    if (!m_use_indexed_output || !m_dib8_bits || !m_dib_bits)
        return;

    auto const* source_base = static_cast<u8 const*>(m_dib_bits);
    auto* destination_base = static_cast<u8*>(m_dib8_bits);
    for (int y = 0; y < m_dib_height; ++y) {
        auto const* source = source_base + static_cast<size_t>(y) * static_cast<size_t>(m_dib_width) * 4;
        auto* destination = destination_base + static_cast<size_t>(y) * static_cast<size_t>(m_dib8_stride);
        auto const* dither_row = bayer_4x4[y & 3];
        for (int x = 0; x < m_dib_width; ++x) {
            int offset = dither_offsets[dither_row[x & 3]];
            int b = source[x * 4 + 0];
            int g = source[x * 4 + 1];
            int r = source[x * 4 + 2];
            destination[x] = indexed_display_pick(clamp_channel(r + offset), clamp_channel(g + offset), clamp_channel(b + offset));
        }
    }
}

void WebContentView::destroy_dib()
{
    if (m_dib_dc) {
        if (m_dib_previous_bitmap)
            SelectObject(m_dib_dc, m_dib_previous_bitmap);
        DeleteDC(m_dib_dc);
        m_dib_dc = nullptr;
        m_dib_previous_bitmap = nullptr;
    }
    if (m_dib) {
        DeleteObject(m_dib);
        m_dib = nullptr;
    }
    m_dib_bits = nullptr;
    m_dib_width = 0;
    m_dib_height = 0;

    destroy_indexed_dib();
    if (m_palette) {
        DeleteObject(m_palette);
        m_palette = nullptr;
    }
    m_use_indexed_output = false;
}

void WebContentView::paint_bitmap_into_dib()
{
    if (!m_dib_bits || m_dib_width <= 0 || m_dib_height <= 0)
        return;

    Gfx::Bitmap const* bitmap = nullptr;
    Gfx::IntSize painted_size;

    if (m_client_state.has_usable_bitmap) {
        bitmap = m_client_state.front_bitmap.bitmap.ptr();
        painted_size = m_client_state.front_bitmap.last_painted_size.to_type<int>();
    } else {
        bitmap = m_backup_bitmap.ptr();
        painted_size = m_backup_bitmap_size.to_type<int>();
    }

    if (!bitmap)
        return;

    auto copy_width = min(m_dib_width, min(painted_size.width(), bitmap->width()));
    auto copy_height = min(m_dib_height, min(painted_size.height(), bitmap->height()));
    if (copy_width <= 0 || copy_height <= 0)
        return;

    auto format = bitmap->format();
    bool is_bgra = format == Gfx::BitmapFormat::BGRA8888 || format == Gfx::BitmapFormat::BGRx8888;
    bool is_rgba = format == Gfx::BitmapFormat::RGBA8888 || format == Gfx::BitmapFormat::RGBx8888;
    if (!is_bgra && !is_rgba)
        return;

    for (int y = 0; y < copy_height; ++y) {
        auto const* source = bitmap->scanline_u8(y);
        auto* destination = static_cast<u8*>(m_dib_bits) + static_cast<size_t>(m_dib_height - 1 - y) * static_cast<size_t>(m_dib_width) * 4;

        if (is_bgra) {
            memcpy(destination, source, static_cast<size_t>(copy_width) * 4);
        } else {
            for (int x = 0; x < copy_width; ++x) {
                destination[x * 4 + 0] = source[x * 4 + 2];
                destination[x * 4 + 1] = source[x * 4 + 1];
                destination[x * 4 + 2] = source[x * 4 + 0];
                destination[x * 4 + 3] = 0xff;
            }
        }
    }

    convert_to_indexed();
}

void WebContentView::present_ready_bitmap()
{
    if (!m_hwnd || !IsWindowVisible(m_hwnd))
        return;

    if (!m_dib) {
        RECT rect = {};
        GetClientRect(m_hwnd, &rect);
        ensure_dib(rect.right - rect.left, rect.bottom - rect.top);
    }

    paint_bitmap_into_dib();
    InvalidateRect(m_hwnd, nullptr, FALSE);
}

void WebContentView::enqueue_mouse_event(Web::MouseEvent::Type type, LPARAM lparam, Web::UIEvents::MouseButton button)
{
    auto x = static_cast<int>(static_cast<short>(LOWORD(lparam)));
    auto y = static_cast<int>(static_cast<short>(HIWORD(lparam)));
    auto position = Gfx::IntPoint { x, y }.to_type<Web::DevicePixels>();

    POINT screen_point { x, y };
    ClientToScreen(m_hwnd, &screen_point);
    auto screen_position = Gfx::IntPoint { screen_point.x, screen_point.y }.to_type<Web::DevicePixels>();

    enqueue_input_event(Web::MouseEvent { type, position, screen_position, button, current_mouse_buttons(), current_key_modifiers(), 0, 0, nullptr });
}

void WebContentView::enqueue_mouse_wheel_event(WPARAM wparam, LPARAM lparam)
{
    auto screen_x = static_cast<int>(static_cast<short>(LOWORD(lparam)));
    auto screen_y = static_cast<int>(static_cast<short>(HIWORD(lparam)));
    auto screen_position = Gfx::IntPoint { screen_x, screen_y }.to_type<Web::DevicePixels>();

    POINT client_point { screen_x, screen_y };
    ScreenToClient(m_hwnd, &client_point);
    auto position = Gfx::IntPoint { client_point.x, client_point.y }.to_type<Web::DevicePixels>();

    auto wheel_delta = static_cast<int>(static_cast<short>(HIWORD(wparam)));
    int wheel_delta_y = wheel_delta * wheel_scroll_lines * wheel_scroll_step / WHEEL_DELTA;

    enqueue_input_event(Web::MouseEvent { Web::MouseEvent::Type::MouseWheel, position, screen_position, Web::UIEvents::MouseButton::None,
        current_mouse_buttons(), current_key_modifiers(), 0, wheel_delta_y, nullptr });
}

void WebContentView::enqueue_key_event(Web::KeyEvent::Type type, WPARAM wparam, LPARAM lparam)
{
    auto virtual_key = static_cast<UINT>(wparam);
    auto scan_code = static_cast<UINT>((lparam >> 16) & 0xff);
    bool is_repeat = (lparam & (1 << 30)) != 0;

    auto modifiers = current_key_modifiers();
    if (virtual_key >= VK_NUMPAD0 && virtual_key <= VK_NUMPAD9)
        modifiers |= Web::UIEvents::KeyModifier::Mod_Keypad;

    u32 code_point = 0;
    if (type == Web::KeyEvent::Type::KeyDown && !(modifiers & (Web::UIEvents::KeyModifier::Mod_Ctrl | Web::UIEvents::KeyModifier::Mod_Alt))) {
        u8 keyboard_state[256];
        if (GetKeyboardState(keyboard_state)) {
            WORD characters[2] = { 0, 0 };
            if (ToAscii(virtual_key, scan_code, keyboard_state, characters, 0) == 1)
                code_point = characters[0];
        }
    }

    auto keycode = keycode_from_virtual_key(virtual_key, lparam);
    if (keycode == Web::UIEvents::KeyCode::Key_Invalid && code_point != 0)
        keycode = Web::UIEvents::code_point_to_key_code(code_point);

    if (keycode == Web::UIEvents::KeyCode::Key_Return && type == Web::KeyEvent::Type::KeyDown)
        code_point = '\n';

    enqueue_input_event(Web::KeyEvent { type, keycode, modifiers, code_point, is_repeat, nullptr });
}

void WebContentView::install_context_menu(WebView::Menu& menu)
{
    menu.on_activation = [this, &menu](Gfx::IntPoint content_position) {
        auto widget_position = to_widget_position(content_position);
        POINT screen_position { widget_position.x(), widget_position.y() };
        if (m_hwnd)
            ClientToScreen(m_hwnd, &screen_position);
        win32_show_popup_menu(m_hwnd, menu, screen_position);
    };
}

}
