/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

// Windows 95 launcher for the shared Ladybird engine library.
//
// LADYBIRD.EXE is a tiny launcher: it loads LADYBIRB.DLL from its own directory (the directory the
// launcher lives in, independent of the current directory) and calls win95_ladybird_main() in it.
//
// On Windows 95 the loader charges an executable's image pages to every process that maps it (the
// 144 MB multicall Ladybird.exe cost ~50 MB of commit per process, 4 processes at about:blank),
// while a DLL's image pages are charged once system-wide (see port/DLLPROBE-win95.md). The browser
// therefore lives in one shared DLL that the launcher and every helper process map.
//
// The helpers are started by re-executing LADYBIRD.EXE with a --win95-role=<name> argument (see
// LibWebView/HelperProcess.cpp); each of those processes loads the same DLL and the multicall
// dispatcher inside it (Win95Multicall.cpp) runs the requested role.
//
// No stdio here on purpose: the launcher only uses kernel32/user32 (wsprintfA + WriteFile), so the
// MinGW printf machinery (which pulls in msvcrt functions Windows 95's MSVCRT40 lacks) is not
// linked in.

#include <windows.h>

typedef int (*ladybird_main_fn)(int, char**);

static int fail(const char* what, const char* path, unsigned long error)
{
    char message[MAX_PATH + 160];
    HANDLE err = GetStdHandle(STD_ERROR_HANDLE);
    DWORD written = 0;

    wsprintfA(message, "LADYBIRB: %s '%s' failed (error %lu)\r\n", what, path, error);
    if (err != NULL && err != INVALID_HANDLE_VALUE)
        WriteFile(err, message, (DWORD)lstrlenA(message), &written, NULL);
    return 1;
}

int main(int argc, char** argv)
{
    char path[MAX_PATH];
    DWORD length = GetModuleFileNameA(NULL, path, sizeof(path));
    if (length == 0 || length >= sizeof(path))
        return fail("cannot determine the path of the launcher", "", GetLastError());

    /* Replace the file name with LADYBIRB.DLL, keeping the launcher's directory. */
    char* name = path;
    char* cursor;
    for (cursor = path; *cursor; ++cursor) {
        if (*cursor == '\\' || *cursor == '/' || *cursor == ':')
            name = cursor + 1;
    }
    if ((unsigned)(name - path) + sizeof("LADYBIRB.DLL") > sizeof(path))
        return fail("launcher path is too long", path, 0);
    lstrcpyA(name, "LADYBIRB.DLL");

    HMODULE library = LoadLibraryA(path);
    if (!library)
        return fail("cannot load", path, GetLastError());

    ladybird_main_fn entry = (ladybird_main_fn)(void*)GetProcAddress(library, "win95_ladybird_main");
    if (!entry)
        return fail("no entry point win95_ladybird_main in", path, GetLastError());

    /* Do not FreeLibrary(): the process exits when entry() returns. */
    return entry(argc, argv);
}
