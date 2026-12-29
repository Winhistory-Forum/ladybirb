# Ladybird Win32/GDI UI port (Windows 95)

A new Ladybird UI port for 32-bit Windows 95 (OSR2 / 4.00.950 B), written in **ANSI Win32 + GDI only**.
It is a real port of the browser front-end: it drives `LibWebView` (a `WebView::ViewImplementation` subclass per
tab and a `WebView::Application` subclass), not a stand-in renderer.

Status: **staged and compile-verified; not yet linked or run** (the in-tree `LibGfx`/`LibWeb`/`LibWebView`
build for i686-win95 is being done by the library workers; see *Verification* below).

```
/workspace/port/ui-win32/
├── README.md                       this design note
├── integrate-into-snapshot.sh      copies UI/Win32 into a Ladybird tree and patches UI/CMakeLists.txt
└── UI/Win32/
    ├── CMakeLists.txt              ladybird executable target (mirrors UI/Qt/CMakeLists.txt)
    ├── Win32.h                     single <windows.h> include (NOMINMAX + WIN32_LEAN_AND_MEAN)
    ├── Commands.h                  WM_COMMAND ids shared by menu, toolbar buttons and accelerators
    ├── StringUtils.{h,cpp}         UTF-8/UTF-16 <-> ANSI helpers (best effort, no W APIs)
    ├── Application.{h,cpp}         Ladybird::Application : WebView::Application + Win32 message pump
    ├── BrowserWindow.{h,cpp}       main frame: menu, toolbar, address bar, tab strip, status bar, commands
    ├── Tab.{h,cpp}                 one tab = one WebContentView
    ├── TabStrip.{h,cpp}            owner-drawn GDI tab strip (no comctl32)
    ├── WebContentView.{h,cpp}      WebView::ViewImplementation subclass + GDI presentation + input
    ├── Win32Menu.{h,cpp}           WebView::Menu (context menu model) -> native TrackPopupMenu
    └── main.cpp                    ladybird_main(): Win95 environment fixups, create window, run loop
```

## How it plugs into LibWebView

Everything is built on the **existing public LibWebView API**; no changes to LibWebView are required.

### `WebContentView : public WebView::ViewImplementation` (one per tab)

| LibWebView hook | What the Win32 port does |
|---|---|
| `initialize_client(CreateNewClient)` | calls the base implementation, then sends `async_update_system_theme()` (the `Default.ini` theme recoloured from `GetSysColor`), `async_set_window_size()`, `async_set_viewport_size()` and `async_update_screen_rects()` (primary screen = `SM_CXSCREEN`×`SM_CYSCREEN`). Mirrors `UI/Qt/WebContentView::initialize_client`. |
| `update_zoom()` | base + `update_viewport_size()`. |
| `viewport_size()`, `to_content_position()`, `to_widget_position()` | viewport = client rect in device pixels (DPR is 1.0 on Win95); positions are 1:1. |
| **paint** | `on_ready_to_paint` → copy the engine's front bitmap into a bottom-up 32-bpp `CreateDIBSection` → `InvalidateRect`. `WM_PAINT` does a plain `BitBlt` from the memory DC. The engine's backing store is `Gfx::BitmapFormat::BGRA8888` (premultiplied), which is exactly a Win32 `BI_RGB` 32-bpp DIB, so the copy is a per-row `memcpy` (row order reversed for the bottom-up DIB). `RGBA8888` is swizzled if it ever shows up. While new backing stores are being allocated it falls back to `m_backup_bitmap`, same logic as `UI/Qt/WebContentView::paintEvent`. |
| **input** | `WM_MOUSEMOVE`/`WM_*BUTTONDOWN`/`WM_*BUTTONUP` → `Web::MouseEvent` (double/triple click counting like the Qt port, `SetCapture` on press, `GetKeyState` for buttons/modifiers). `WM_MOUSEWHEEL` (present when the Win95 IntelliMouse driver is loaded) → `MouseWheel` with `wheel_delta_y = ±3 lines × 24 px` like Qt. `WM_KEYDOWN`/`WM_KEYUP` → `Web::KeyEvent` (virtual-key → `Web::UIEvents::KeyCode`, `ToAscii` for the code point, left/right modifiers from the extended flag / scan code, keypad flag for `VK_NUMPAD*`). `WM_SETFOCUS`/`WM_KILLFOCUS` → `async_set_has_focus`. |
| visibility | `WM_SHOWWINDOW` → `set_system_visibility_state(Visible/Hidden)`; selecting a tab shows one child view and hides the others. |
| cursors | `on_cursor_change` → `LoadCursorA` with the stock Win95 cursors (`IDC_IBEAM`, `IDC_CROSS`, `IDC_SIZEWE`, ...; `IDC_HAND` is attempted by its numeric id and falls back to the arrow on Win95). |
| context menus | the four `WebView::Menu`s (`page_context_menu()` etc.) get an `on_activation` that converts content→screen coordinates and shows a native popup via `Win32Menu.cpp`. |
| tabs/popups | `on_new_web_view` → new tab in the same window, or a new `BrowserWindow` when `hints.popup`; both return `view.handle()`. Child views share the parent's `WebContentClient` (`RefPtr<WebContentClient>` + `page_index`, `CreateNewClient::No`), exactly like `UI/Qt/BrowserWindow.cpp`. `using ViewImplementation::client;` is exposed for that (same as Qt). |

### `Application : public WebView::Application`

* Overrides `active_web_view()` and `open_blank_new_tab()` (used by application-level actions such as Copy/Paste/Select All/Reload/View Source and by `did_get_source`).
* Overrides clipboard hooks with the Win32 clipboard (`CF_TEXT` via `OpenClipboard`/`GetClipboardData`/`SetClipboardData`).
* Overrides download/error dialogs: `GetSaveFileNameA`, `MessageBoxA`.
* `run()` is the main loop: a classic Win32 message pump (`PeekMessageA`/`TranslateAcceleratorA`/`TranslateMessage`/`DispatchMessageA`) **interleaved with the LibCore event loop**, which is what services the IPC sockets to WebContent/RequestServer/ImageDecoder. `WebView::Application::execute()` is intentionally not used (it would block in `select()` and never pump Windows messages).
* `BrowserWindow` owns all the browser chrome; dialogs (alert/confirm/prompt, `<select>` dropdown, file pickers) hang off the per-tab callbacks registered in `BrowserWindow::initialize_tab()`:
  * alert/confirm → `MessageBoxA` → `alert_closed()`/`confirm_closed()`
  * prompt → a small modal Win95 dialog with an EDIT box (Enter = OK, Esc = Cancel) → `prompt_closed()`
  * `<select>` → `TrackPopupMenu` → `select_dropdown_closed(option id)`
  * file inputs → `GetOpenFileNameA` → `Web::HTML::SelectedFile::from_file_path()` → `file_picker_closed()`
  * colour picker → currently cancels (`color_picker_update({}, Closed)`) — FIXME

### Event loop integration (the one non-obvious part)

`LibCore/EventLoopImplementationWindows` is a Winsock `select()` loop. It cannot wait on the Win32 message queue
(`MsgWaitForMultipleObjects` does not exist on Windows 95). The port therefore:

1. drains Win32 messages with `PeekMessageA` and translates accelerators,
2. calls `Core::EventLoop::current().pump(PollForEvents)` (non-blocking select) and then `pump(WaitForEvents)`,
3. keeps a do-nothing repeating `Core::Timer` at 10 ms alive for the duration of `run()`, so the `select()` inside
   `pump(WaitForEvents)` never blocks for more than ~10 ms.

This gives immediate wakeup on IPC socket traffic and ≤10 ms latency for Win32 input while idle. (Caveat: if
Win95's `select()` millisecond timeout turns out to be quantised to the 55 ms system tick, idle *input* latency
would be that higher value; see *Actionables*.)

### Scrolling

Scrolling works the same way as the Qt port: the page's own scrollbars are painted by WebContent into the view
bitmap (`PaintViewportScrollbars::Yes`), and the view simply forwards mouse/keyboard/wheel input to WebContent,
which hit-tests the scrollbar and scrolls. There is no native `WS_VSCROLL` bar (it would duplicate the engine
scrollbar). Keyboard scrolling (arrows, PageUp/PageDown, Home/End, space) and scrollbar drags (mouse capture)
work because those events reach the view. `WM_MOUSEWHEEL` is handled when the OS/driver delivers it.

### Menu / toolbar / shortcuts

Native Win32 menu bar (`&File`, `&Edit`, `&View`, `&Help`) plus a toolbar row of classic `BUTTON` controls
(`Back`, `Forward`, `Reload`, `Home`, `New Tab`), an `EDIT` address bar with a `Go` button, an owner-drawn tab
strip (`New Tab` button at the end, middle-click closes a tab), and a GDI status bar (hovered link / loading /
Done).

| Shortcut | Action |
|---|---|
| `Ctrl+L`, `Alt+D` | focus address bar and select its text |
| `F5`, `Ctrl+R` | reload |
| `Alt+Left`, `Alt+Right` | back / forward |
| `Ctrl+T`, `Ctrl+W`, `Ctrl+N`, `Ctrl+O` | new tab, close tab, new window, open local file |
| `Ctrl+Tab`, `Ctrl+Shift+Tab`, `Ctrl+1..8`, `Ctrl+9` | switch tabs |
| `Ctrl+C`, `Ctrl+V`, `Ctrl+A` | copy / paste / select all (address bar or page, whichever has focus) |
| `Ctrl++`, `Ctrl+-`, `Ctrl+0` | zoom in / out / reset |
| `F6` | toggle focus between address bar and page |
| `Enter` in address bar | `WebView::sanitize_url()` → navigate (URL, host, or local path); empty = new-tab page |
| `Esc` in address bar | return focus to the page |

Address bar input goes through `WebView::sanitize_url(text, settings().search_engine())`, so `example.com`,
`http://...`, `about:blank`, `file:///...` and local paths (`C:\pages\demo.html`, `demo.html`) all work as in
Qt. Back/Forward toolbar buttons are enabled/disabled through a `WebView::Action::Observer` on the view's
`navigate_back_action()` / `navigate_forward_action()`, just like Qt's action wrappers.

### Windows 95 API notes

* ANSI entry points everywhere (`...A`), explicit `char*` strings; no `W` APIs, no MSLU.
* No `comctl32` (no common controls, no property sheets, no rebar/tab control): toolbar = `BUTTON`s, tabs =
  owner-drawn GDI, status bar = drawn in the frame's `WM_PAINT`.
* No post-1996 APIs: no `MsgWaitForMultipleObjects`, no layered windows, no `TransparentBlt`/`AlphaBlend`,
  no `TrackMouseEvent`, no `SetWindowLongPtr` (32-bit `SetWindowLongA` with `GWL_USERDATA`), no `DrawTheme*`,
  no DPI APIs. DIBs are bottom-up (`biHeight > 0`) because that is the form Win95 GDI handles everywhere.
* Everything is 32-bit-clean: window pointers are stashed in `GWL_USERDATA`.

## Integration steps

1. Copy the port into the snapshot and select it from `UI/CMakeLists.txt`:

   ```sh
   /workspace/port/ui-win32/integrate-into-snapshot.sh /workspace/src/ladybird-prerust
   ```

   Equivalent manual change in `UI/CMakeLists.txt` (framework selection block):

   ```cmake
   if (ENABLE_QT)
      add_subdirectory(Qt)
   elseif (APPLE)
      add_subdirectory(AppKit)
   elseif(ANDROID)
      add_subdirectory(Android)
   elseif (WIN32)                 # <-- added
      add_subdirectory(Win32)     # <-- added
   else()
       # TODO: Check for other GUI frameworks here when we move them in-tree
       return()
   endif()
   ```

2. Configure with the existing Win95 cross toolchain, GUI targets on, Qt off (same as `port/STATUS.md`, but
   `ENABLE_GUI_TARGETS=ON`):

   ```sh
   cd /workspace/src/ladybird-prerust
   PKG_CONFIG_LIBDIR=/workspace/deps-i686/lib/pkgconfig \
   PKG_CONFIG_PATH=/workspace/deps-i686/lib/pkgconfig \
   cmake -S . -B /workspace/build-win95 -G Ninja \
     -DCMAKE_TOOLCHAIN_FILE=/workspace/port/toolchain-i686-win95.cmake \
     -DCMAKE_BUILD_TYPE=Release -DENABLE_QT=OFF -DENABLE_GUI_TARGETS=ON \
     -DENABLE_LTO_FOR_RELEASE=OFF -DBUILD_SHARED_LIBS=OFF -DBUILD_TESTING=OFF \
     -DENABLE_LAGOM_CCACHE=OFF \
     -DLagomTools_DIR=/workspace/lagom-tools-host/share/LagomTools \
     -Dpthread_DIR=/workspace/port/cmake-stubs -Dmman_DIR=/workspace/port/cmake-stubs \
     -DDIRENT_INCLUDE_DIR=/workspace/deps-i686/include \
     -DCMAKE_PREFIX_PATH='/workspace/deps-i686;/workspace/lagom-tools-host' \
     -DCMAKE_CXX_STANDARD_LIBRARIES='-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lws2_32 -lcrypt32' \
     -DCMAKE_C_STANDARD_LIBRARIES='-lkernel32 -luser32 -lgdi32 -lwinspool -lshell32 -lole32 -loleaut32 -luuid -lcomdlg32 -ladvapi32 -lws2_32 -lcrypt32'
   ```

3. Build the browser (this also builds `WebContent`, `ImageDecoder`, `RequestServer`, `WebWorker` and copies the
   resources to `<build>/share/Lagom`):

   ```sh
   cmake --build /workspace/build-win95 --target ladybird -j 4
   ```

   Output: `bin/Ladybird.exe` (target name `ladybird`; `create_ladybird_bundle()` sets the output name).

4. Deployment layout on Win95 matters because `LibWebView`/`LibWeb` derive the resource root and the helper
   process path from the executable path:

   ```
   C:\LADYBIRD\bin\Ladybird.exe
   C:\LADYBIRD\bin\WebContent.exe
   C:\LADYBIRD\bin\ImageDecoder.exe
   C:\LADYBIRD\bin\RequestServer.exe
   C:\LADYBIRD\bin\WebWorker.exe
   C:\LADYBIRD\share\Lagom\themes\Default.ini
   C:\LADYBIRD\share\Lagom\ladybird\default-config\BrowserContentFilters.txt
   C:\LADYBIRD\share\Lagom\ladybird\about-pages\...
   C:\LADYBIRD\share\Lagom\ladybird\templates\...
   ```

   i.e. copy `<build>/bin` → `C:\LADYBIRD\bin` and `<build>/share` → `C:\LADYBIRD\share`. (`find_prefix()` in
   `LibWebView/Utilities.cpp` takes the parent of the exe's directory as prefix, and
   `get_paths_for_helper_process()` on WIN32 looks for `WebContent` etc. next to the exe; `CreateProcess`
   appends `.exe`.)

5. Runtime DLLs: `Ladybird.exe` and the helper exes must not import `msvcrt.dll`, `libstdc++-6.dll`,
   `libgcc_s_dw2-1.dll`, `libwinpthread-1.dll` (none exist on stock Win95). Static-link the MinGW runtime and use
   the `msvcrt40.def` relink/shim approach from `ladybird95/docs/IMPORT_AUDIT.md`; that is unchanged from the
   console tools (`js.exe` etc.).

## Verification done so far

* Every `.cpp` in `UI/Win32/` compiles cleanly with the **exact release compile flags** the CMake build generates
  for the target (`i686-w64-mingw32-g++-posix` GCC 16.2, `-std=c++23 -O3 -DNDEBUG -D_WIN32_WINNT=0x0400`, the
  project's full warning set): 0 errors, 0 warnings.
* A CMake configure of a symlink tree of the snapshot with `UI/Win32` wired in
  (`-DENABLE_GUI_TARGETS=ON -DENABLE_QT=OFF`, same cache options as `build-win95`) succeeds and emits the
  `bin/Ladybird.exe` link rule (with `liblagom-webview.a`, `liblagom-web.a`, Skia, et al. and the helper exe
  dependencies) plus the `UI/Win32/copy_*_resources_to_build` targets.
* `check-compile.sh` in this directory reproduces the compile check (uses the generated endpoint headers from
  `/workspace/build-win95`).
* Not yet done: linking and running. That waits on the in-progress LibGfx → LibWeb → LibWebView → Services build
  by the library workers, then on the Win95 VM run.

## Actionables / notes for the other port workers

1. **`LibCore/StandardPaths` dereferences null env vars on Win95.** `StandardPaths::user_data_directory()` does
   `ByteString::formatted("{}/Ladybird", getenv("LOCALAPPDATA"))` and `StandardPaths::config_directory()` falls
   back to `home_directory()` → `getenv("USERPROFILE")`; none of `USERPROFILE`/`APPDATA`/`LOCALAPPDATA` exist on
   a stock Win95. `main.cpp` works around it by `_putenv()`-ing missing `USERPROFILE`/`APPDATA`/`LOCALAPPDATA`/
   `HOME` to the exe directory before `Application::create()`. A proper `LibCore` fix (fall back to
   `%WINDIR%`, the exe dir, or `C:\WINDOWS`) would let us drop the workaround.
2. **Resource root / helper layout** as in step 4 above — if themes or WebContent/ImageDecoder/RequestServer are
   not found at runtime on Win95, check the layout first.
3. **Event-loop wakeups.** The Win32 message pump currently bounds `select()` with a 10 ms `Core::Timer`. If
   Win95's `select()` timeout is quantised to the ~55 ms tick, idle input latency will suffer. The clean fix is a
   small `LibCore` hook, e.g. let the UI pass the event loop's wake socket to `WSAAsyncSelect`, or add a
   message-aware `EventLoopImplementationWindows::pump` — the UI code would only need a couple of lines. No
   LibWebView change is needed either way.
4. **No missing LibWebView API.** The paint path uses the same protected `m_client_state.front_bitmap` /
   `m_backup_bitmap` / `on_ready_to_paint` / `handle_resize` members that `UI/Qt/WebContentView` uses; nothing
   headless-specific had to be added. `ViewImplementation::client()` is exposed with a `using` declaration, as
   Qt does, for popup tabs that share a `WebContentClient`.
5. **`BrowserProcess` single-instance is not wired.** Each launch opens its own process/window (the Qt main's
   `BrowserProcess::connect` hand-off is skipped since it is platform IPC). Command-line URLs work via
   `BrowserOptions::urls`.
6. **Known FIXMEs in the UI** (all in `UI/Win32/`): CSS image cursors (`Gfx::ImageCursor`), tooltips
   (`on_enter/leave_tooltip_area`, `on_request_tooltip_override`), drag and drop (`Web::DragEvent` — no
   `WM_DROPFILES`/OLE drop target), colour picker (cancels), `prompt()` text update / programmatic dialog
   accept/dismiss, find-in-page UI, favicons in tabs, download progress UI, middle-click autoscroll (the latter two
   are engine-side and work through the forwarded mouse events), session restore, and a browser restart after the
   last window closes (process exits instead).
7. **Win95 API surface used** (all present in the 1996 Win32 SDK / Win95 `user32`/`gdi32`/`comdlg32`/`kernel32`):
   `RegisterClassA`, `CreateWindowExA`, `DestroyWindow`, `ShowWindow`, `MoveWindow`, `SetWindowPos`, `SetFocus`,
   `SetCapture`/`ReleaseCapture`, `GetClientRect`, `ClientToScreen`/`ScreenToClient`, `SetWindowTextA`,
   `GetWindowTextA`, `GetWindowLongA`/`SetWindowLongA` (including `GWL_WNDPROC` subclassing), `GetMessageTime`,
   `GetDoubleClickTime`, `GetSystemMetrics`, `CreateMenu`/`CreatePopupMenu`/`AppendMenuA`/`TrackPopupMenu`,
   `CreateAcceleratorTableA`/`TranslateAcceleratorA`, `BeginPaint`/`EndPaint`/`InvalidateRect`/`BitBlt`,
   `CreateDIBSection`/`CreateCompatibleDC`/`SelectObject`/`DeleteObject`/`DeleteDC`, `DrawTextA`, `FillRect`,
   `GetSysColor`/`GetSysColorBrush`, `LoadCursorA`/`SetCursor`, `LoadIconA`, `MessageBoxA`, `MessageBeep`,
   `GetOpenFileNameA`/`GetSaveFileNameA` (comdlg32), `OpenClipboard`/`CloseClipboard`/`EmptyClipboard`/
   `GetClipboardData`/`SetClipboardData`/`GlobalAlloc`/`GlobalLock`/`GlobalUnlock`/`GlobalFree`, `ToAscii`,
   `GetKeyboardState`, `GetKeyState`, `CreateWindowExA("BUTTON"|"EDIT"|"STATIC")`.
