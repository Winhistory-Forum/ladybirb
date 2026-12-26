/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/Assertions.h>
#include <AK/ByteString.h>
#include <LibMain/Main.h>
#include <LibWebView/Application.h>
#include <LibWebView/Options.h>
#include <LibWebView/URL.h>
#include <UI/Win32/Application.h>
#include <UI/Win32/BrowserWindow.h>

#include <stdlib.h>
#include <string.h>

// Windows 95 has none of the NT/2000 profile environment variables that LibCore's StandardPaths looks at
// (USERPROFILE / APPDATA / LOCALAPPDATA). Point them at the directory the browser executable lives in, but only
// when they are missing, so a user who set them explicitly keeps their setup.
static void initialize_win95_profile_environment()
{
    char module_path[MAX_PATH] = {};
    if (!GetModuleFileNameA(nullptr, module_path, MAX_PATH))
        return;

    char* last_slash = strrchr(module_path, '\\');
    if (!last_slash)
        return;
    *last_slash = '\0';

    auto set_if_missing = [&](char const* name) {
        if (getenv(name))
            return;
        auto assignment = ByteString::formatted("{}={}", name, module_path);
        _putenv(const_cast<char*>(assignment.characters()));
    };

    set_if_missing("USERPROFILE");
    set_if_missing("APPDATA");
    set_if_missing("LOCALAPPDATA");
    set_if_missing("HOME");
}

ErrorOr<int> ladybird_main(Main::Arguments arguments)
{
    AK::set_rich_debug_enabled(true);

    initialize_win95_profile_environment();

    auto app = TRY(Ladybird::Application::create(arguments));

    auto& window = app->create_window(WebView::Application::browser_options().urls);
    window.show();

    return app->run();
}
