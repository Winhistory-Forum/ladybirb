# Win32/GDI UI port for Windows 95 (ANSI Win32 + GDI only; no comctl32, no common dialogs beyond comdlg32).
#
# This directory is meant to be copied to UI/Win32 in the Ladybird source tree and selected from
# UI/CMakeLists.txt (see UI/Win32/README.md for the exact one-line change):
#
#     if (ENABLE_QT)
#         add_subdirectory(Qt)
#     elseif (APPLE)
#         add_subdirectory(AppKit)
#     elseif(ANDROID)
#         add_subdirectory(Android)
#     elseif (WIN32)
#         add_subdirectory(Win32)
#     else()
#         return()
#     endif()

add_executable(ladybird
    main.cpp
    Application.cpp
    BrowserWindow.cpp
    StringUtils.cpp
    Tab.cpp
    TabStrip.cpp
    WebContentView.cpp
    Win32Menu.cpp
)

target_link_libraries(ladybird PRIVATE user32 gdi32 comdlg32 shell32 advapi32)

# Same target/bundle setup as UI/Qt/CMakeLists.txt: copies the resource files (themes, about pages, ...)
# to <build>/share/Lagom and sets the Windows subsystem properties for the root executable.
create_ladybird_bundle(ladybird)

# Keep the console subsystem while bringing the port up, so dbgln()/warnln() output from the browser process is
# visible in a Win95 DOS box. For a GUI-only executable, drop the CONSOLE argument (then create_ladybird_bundle's
# WIN32_EXECUTABLE=TRUE adds -mwindows; MinGW still starts the normal main()).
lagom_windows_bin(ladybird CONSOLE)
