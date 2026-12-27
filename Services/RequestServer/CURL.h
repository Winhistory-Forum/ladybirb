/*
 * Copyright (c) 2024, Andrew Kaster <andrew@ladybird.org>
 * Copyright (c) 2025, Tim Flynn <trflynn89@ladybird.org>
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

// Include this header instead of <curl/curl.h>. Only include this header from .cpp files.

#include <AK/ByteString.h>
#include <AK/Platform.h>
#include <AK/StringView.h>
#include <LibDNS/Resolver.h>
#include <LibRequests/NetworkError.h>

#if defined(AK_OS_WINDOWS)
#    include <AK/Windows.h> // Needed because curl.h includes winsock2.h
#endif

#include <curl/curl.h>

namespace URL {
class URL;
}

namespace RequestServer {

ByteString build_curl_resolve_list(DNS::LookupResult const& dns_result, StringView host, u16 port);

// The URL's host as a DNS lookup expects it: IPv6 literals without the brackets that URL serialization adds
// (e.g. "::1" rather than "[::1]").
ByteString host_for_dns_lookup(URL::URL const& url);
Requests::NetworkError curl_code_to_network_error(int code);

// A curl blob wrapping the CA certificate bundle compiled into RequestServer. Used as the default when no
// --certificate path was given (Windows 95 has no system certificate store).
curl_blob const* embedded_ca_certificate_blob();

}
