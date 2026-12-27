/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/RefPtr.h>
#include <AK/Types.h>
#include <LibGfx/Cursor.h>
#include <LibGfx/Forward.h>
#include <LibGfx/Rect.h>
#include <LibWeb/Page/InputEvent.h>
#include <LibWeb/PixelUnits.h>
#include <LibWeb/UIEvents/MouseButton.h>
#include <LibWebView/ViewImplementation.h>
#include <UI/Win32/Win32.h>

namespace WebView {
class Menu;
}

namespace Ladybird {

// A Win32/GDI WebView::ViewImplementation: one child window per tab that forwards input to the WebContent
// process and presents the engine's BGRA8888 front bitmap through a GDI DIB section (BitBlt in WM_PAINT).
class WebContentView final : public WebView::ViewImplementation {
public:
    static constexpr char const* window_class_name = "LadybirdWebContentView";
    static void register_window_class();

    explicit WebContentView(HWND parent, RefPtr<WebView::WebContentClient> parent_client = nullptr, size_t page_index = 0);
    virtual ~WebContentView() override;

    HWND hwnd() const { return m_hwnd; }
    void focus();

    using ViewImplementation::client;

private:
    static LRESULT CALLBACK window_proc(HWND, UINT, WPARAM, LPARAM);
    LRESULT handle_message(UINT, WPARAM, LPARAM);

    // ^WebView::ViewImplementation
    virtual void initialize_client(CreateNewClient) override;
    virtual void update_zoom() override;
    virtual Web::DevicePixelSize viewport_size() const override;
    virtual Gfx::IntPoint to_content_position(Gfx::IntPoint widget_position) const override;
    virtual Gfx::IntPoint to_widget_position(Gfx::IntPoint content_position) const override;

    void update_viewport_size();
    void update_screen_rects();
    void update_cursor(Gfx::Cursor const&);

    void ensure_dib(int width, int height);
    void destroy_dib();
    void ensure_palette(HDC screen_dc);
    void ensure_indexed_dib(HDC screen_dc, int width, int height);
    void destroy_indexed_dib();
    void convert_to_indexed();
    void paint_bitmap_into_dib();
    void present_ready_bitmap();

    void enqueue_mouse_event(Web::MouseEvent::Type, LPARAM lparam, Web::UIEvents::MouseButton button);
    void enqueue_mouse_wheel_event(WPARAM wparam, LPARAM lparam);
    void enqueue_key_event(Web::KeyEvent::Type, WPARAM wparam, LPARAM lparam);
    void install_context_menu(WebView::Menu&);

    HWND m_hwnd { nullptr };
    Gfx::IntSize m_viewport_size;

    HDC m_dib_dc { nullptr };
    HBITMAP m_dib { nullptr };
    HBITMAP m_dib_previous_bitmap { nullptr };
    void* m_dib_bits { nullptr };
    int m_dib_width { 0 };
    int m_dib_height { 0 };

    // Windows 95 normally runs in 8 bpp (256 colour) mode. Blitting a 32 bpp DIB to an 8 bpp screen
    // makes GDI colour-match against the default device palette, which on a fresh Windows 95 desktop
    // only has the static 16 colours populated. When the display is 8 bpp we instead convert the
    // frame into our own palette-indexed DIB (6x6x6 colour cube + grey ramp, ordered-dithered).
    bool m_use_indexed_output { false };
    HPALETTE m_palette { nullptr };
    HDC m_dib8_dc { nullptr };
    HBITMAP m_dib8 { nullptr };
    HBITMAP m_dib8_previous_bitmap { nullptr };
    void* m_dib8_bits { nullptr };
    int m_dib8_stride { 0 };

    HCURSOR m_current_cursor { nullptr };

    DWORD m_last_click_time { 0 };
    int m_last_click_x { 0 };
    int m_last_click_y { 0 };
    u8 m_click_count { 0 };
};

}
