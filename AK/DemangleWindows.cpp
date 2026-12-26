/*
 * Copyright (c) 2025, Tomasz Strejczek <tomasz@...>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/ByteString.h>
#include <AK/StringView.h>
#include <AK/Demangle.h>

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace AK {

using UnDecorateSymbolNameFn = DWORD(WINAPI*)(PCSTR, PSTR, DWORD, DWORD);

// NOTE: Windows 95 does not ship dbghelp.dll. Load it dynamically and fall back to
// returning the decorated name when it is not available.
ByteString demangle(StringView name)
{
    static UnDecorateSymbolNameFn un_decorate_symbol_name = nullptr;
    static bool tried_to_load = false;

    if (!tried_to_load) {
        tried_to_load = true;
        if (HMODULE dbghelp = LoadLibraryA("dbghelp.dll"))
            un_decorate_symbol_name = reinterpret_cast<UnDecorateSymbolNameFn>(GetProcAddress(dbghelp, "UnDecorateSymbolName"));
    }

    if (!un_decorate_symbol_name)
        return name.to_byte_string();

    char buffer[4096] = {};

    // UNDNAME_COMPLETE asks for the full decoration (equivalent to the Itanium demangle method in libgcc/libcxxabi)
    auto chars_written = un_decorate_symbol_name(name.to_byte_string().characters(), buffer, sizeof(buffer), 0x0000 /* UNDNAME_COMPLETE */);

    return ByteString(chars_written > 0 ? StringView { buffer, static_cast<size_t>(chars_written) } : name);
}

} // namespace AK
