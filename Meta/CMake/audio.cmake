include_guard()

# Audio backend -- how we output audio to the speakers.
if (APPLE AND NOT IOS)
    set(LADYBIRD_AUDIO_BACKEND "AUDIO_UNIT")
    return()
elseif (NOT WIN32)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PULSEAUDIO IMPORTED_TARGET libpulse)

    if (PULSEAUDIO_FOUND)
        set(LADYBIRD_AUDIO_BACKEND "PULSE")
        return()
    endif()
elseif (CMAKE_SYSTEM_VERSION VERSION_GREATER_EQUAL 6.0)
    # WASAPI is Vista+ (it needs avrt.dll and the MMDevice API), so it is only picked for
    # Windows targets that can actually have it. Older targets -- e.g. the Windows 95 port,
    # whose toolchain sets CMAKE_SYSTEM_VERSION to 4.0 -- fall through to LibMedia's null
    # PlaybackStream in Audio/PlaybackStream.cpp.
    set(LADYBIRD_AUDIO_BACKEND "WASAPI")
    return()
endif()

message(WARNING "No audio backend available")
