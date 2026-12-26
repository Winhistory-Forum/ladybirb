/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

#include <AK/ByteString.h>
#include <AK/String.h>
#include <AK/StringView.h>
#include <AK/Utf16String.h>

namespace Ladybird {

// Ladybird strings are UTF-8 (or UTF-16 for titles), but Windows 95's Win32 APIs are ANSI and run in
// the system code page. We do a small best-effort conversion: ASCII is preserved, Latin-1 code points
// U+00A0..U+00FF are emitted as single bytes (a close match for the common Western code pages), and
// everything else becomes '?'.
ByteString to_ansi_byte_string(StringView utf8);
ByteString to_ansi_byte_string(Utf16String const&);

// Interprets ANSI bytes as Latin-1 and widens them to UTF-8/UTF-16. This is the reverse of the
// code-page-agnostic part of the conversion above; good enough for clipboard text on an English Win95.
String utf8_string_from_ansi(ByteString const&);
Utf16String utf16_string_from_ansi(ByteString const&);

}
