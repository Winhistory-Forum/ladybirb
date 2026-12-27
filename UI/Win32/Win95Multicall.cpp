/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// Windows 95 "multicall" entry point.
//
// On Windows 95 the browser and its helper services are not separate executables: every helper
// used to statically link its own copy of the engine, which made the distribution ~480 MB (five
// executables of 50-135 MB each). Instead, the Win95 port links the browser UI (UI/Win32/main.cpp)
// and the four service entry points (Services/{WebContent,RequestServer,ImageDecoder,WebWorker})
// into a single executable, and starts a helper by re-executing the browser with a leading
//
//     --win95-role=<WebContent|RequestServer|ImageDecoder|WebWorker>
//
// argument (see LibWebView/HelperProcess.cpp). This entry point consumes that argument and calls
// the requested role's entry point. Without the argument, the browser UI runs as usual.
//
// The role entry points are the regular ladybird_main() functions of Services/*/main.cpp and
// UI/Win32/main.cpp, with the ladybird_main symbol renamed when the multicall executable is linked
// (Win95Multicall.cpp itself is not part of any CMake target; see the port's link script).

#include <AK/Format.h>
#include <AK/Optional.h>
#include <AK/StringView.h>
#include <AK/Vector.h>
#include <LibMain/Main.h>
#include <string.h>
#include <time.h>

#if defined(AK_OS_WIN95)

#    include <AK/Windows.h>

ErrorOr<int> ladybird_main_ui(Main::Arguments);
ErrorOr<int> ladybird_main_webcontent(Main::Arguments);
ErrorOr<int> ladybird_main_requestserver(Main::Arguments);
ErrorOr<int> ladybird_main_imagedecoder(Main::Arguments);
ErrorOr<int> ladybird_main_webworker(Main::Arguments);

namespace {

struct Role {
    StringView name;
    ErrorOr<int> (*entry)(Main::Arguments);
};

constexpr Role s_roles[] = {
    { "Ladybird"sv, ladybird_main_ui },
    { "WebContent"sv, ladybird_main_webcontent },
    { "RequestServer"sv, ladybird_main_requestserver },
    { "ImageDecoder"sv, ladybird_main_imagedecoder },
    { "WebWorker"sv, ladybird_main_webworker },
};

}

ErrorOr<int> ladybird_main(Main::Arguments arguments)
{
    constexpr auto role_prefix = "--win95-role="sv;

    Optional<StringView> requested_role;
    Vector<char*> argv;
    Vector<StringView> strings;
    argv.ensure_capacity(arguments.strings.size() + 1);
    strings.ensure_capacity(arguments.strings.size());

    for (size_t i = 0; i < arguments.strings.size(); ++i) {
        auto argument = arguments.strings[i];
        if (!requested_role.has_value() && argument.starts_with(role_prefix)) {
            requested_role = argument.substring_view(role_prefix.length());
            continue;
        }

        strings.append(argument);
        if (arguments.argv != nullptr && static_cast<int>(i) < arguments.argc)
            argv.append(arguments.argv[i]);
    }
    argv.append(nullptr);

    Main::Arguments forwarded_arguments {
        .argc = static_cast<int>(strings.size()),
        .argv = argv.data(),
        .strings = strings.span(),
    };

    // No role argument: this is the browser itself.
    Role const* role = &s_roles[0];
    if (requested_role.has_value()) {
        role = nullptr;
        for (auto const& candidate : s_roles) {
            if (candidate.name == *requested_role) {
                role = &candidate;
                break;
            }
        }

        if (role == nullptr) {
            warnln("Unknown --win95-role: '{}'", *requested_role);
            return Error::from_string_literal("Unknown --win95-role");
        }
    }

    return role->entry(forwarded_arguments);
}

// Entry point for the shared LADYBIRD.DLL build. LADYBIRD.EXE is a tiny launcher that loads the
// DLL from its own directory and calls this with the process command line. It mirrors the body of
// LibMain's main() (which the single-executable multicall build uses), because the DLL has no
// main() of its own.
extern "C"
#if defined(WIN95_LADYBIRD_DLL)
__declspec(dllexport)
#endif
int win95_ladybird_main(int argc, char** argv)
{
    tzset();

    windows_init();

    Vector<StringView> arguments;
    arguments.ensure_capacity(argc);
    for (int i = 0; i < argc; ++i)
        arguments.unchecked_append({ argv[i], strlen(argv[i]) });

    auto result = ladybird_main({
        .argc = argc,
        .argv = argv,
        .strings = arguments.span(),
    });

    windows_shutdown();

    int exit_code = 0;
    if (result.is_error()) {
        auto error = result.release_error();
        warnln("\033[31;1mRuntime error\033[0m: {}", error);
        exit_code = Main::return_code_for_errors();
    } else {
        exit_code = result.value();
    }

#if defined(AK_OS_WIN95)
    // Returning through the launcher's C runtime exit path (and then Windows 95's DLL detach and
    // thread teardown) faults on Windows 95 (seen as an invalid page fault right after this call
    // returns from the launcher; also the cause of the old Alt+F4/File->Exit crash). End the
    // process directly instead of unwinding through a teardown that Win95 does not survive.
    TerminateProcess(GetCurrentProcess(), static_cast<UINT>(exit_code));
    VERIFY_NOT_REACHED();
#else
    return exit_code;
#endif
}

#endif
