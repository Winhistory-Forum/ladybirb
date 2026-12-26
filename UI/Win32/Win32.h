/*
 * Copyright (c) 2026, the Ladybird Win95 port authors.
 *
 * SPDX-License-Identifier: BSD-2-Clause
 */

#pragma once

// Single place where <windows.h> is pulled in for the Win32 UI port.
//
// We target Windows 95 (WINVER 0x0400) and use the ANSI entry points explicitly.
// NOMINMAX keeps windows.h from defining min()/max() macros that would break AK.
#ifndef NOMINMAX
#    define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#endif

#include <windows.h>
