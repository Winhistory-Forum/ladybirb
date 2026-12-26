/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#include <AK/StringBuilder.h>
#include <UI/Win32/StringUtils.h>

namespace Ladybird {

static constexpr size_t utf8_sequence_length(u8 leading_byte)
{
    if ((leading_byte & 0x80) == 0)
        return 1;
    if ((leading_byte & 0xf0) == 0xe0)
        return 3;
    if ((leading_byte & 0xe0) == 0xc0)
        return 2;
    if ((leading_byte & 0xf8) == 0xf0)
        return 4;
    return 0;
}

ByteString to_ansi_byte_string(StringView utf8)
{
    StringBuilder builder;

    size_t i = 0;
    while (i < utf8.length()) {
        auto leading = static_cast<u8>(utf8[i]);
        auto sequence_length = utf8_sequence_length(leading);

        if (sequence_length == 0 || i + sequence_length > utf8.length()) {
            builder.append('?');
            ++i;
            continue;
        }

        u32 code_point = 0;
        bool valid = true;
        if (sequence_length == 1) {
            code_point = leading;
        } else {
            static constexpr u8 masks[] = { 0, 0, 0x1f, 0x0f, 0x07 };
            code_point = leading & masks[sequence_length];
            for (size_t j = 1; j < sequence_length; ++j) {
                auto continuation = static_cast<u8>(utf8[i + j]);
                if ((continuation & 0xc0) != 0x80) {
                    valid = false;
                    break;
                }
                code_point = (code_point << 6) | (continuation & 0x3f);
            }
        }

        if (!valid) {
            builder.append('?');
            ++i;
            continue;
        }

        if (code_point < 0x80 || (code_point >= 0xa0 && code_point <= 0xff))
            builder.append(static_cast<char>(code_point));
        else
            builder.append('?');

        i += sequence_length;
    }

    return builder.to_byte_string();
}

ByteString to_ansi_byte_string(Utf16String const& string)
{
    auto utf8 = string.to_byte_string();
    return to_ansi_byte_string(utf8.view());
}

String utf8_string_from_ansi(ByteString const& ansi)
{
    // Reinterpret each ANSI byte as a Latin-1 code point and encode the result as valid UTF-8.
    StringBuilder utf8_builder;
    for (auto byte : ansi.bytes()) {
        if (byte < 0x80)
            utf8_builder.append(static_cast<char>(byte));
        else
            utf8_builder.append_code_point(static_cast<u32>(byte));
    }
    auto utf8 = utf8_builder.to_byte_string();
    return String::from_utf8_without_validation(utf8.bytes());
}

Utf16String utf16_string_from_ansi(ByteString const& ansi)
{
    auto utf8 = utf8_string_from_ansi(ansi);
    return Utf16String::from_utf8_without_validation(utf8.bytes_as_string_view());
}

}
