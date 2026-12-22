#pragma once

// Compatibility for the Windows-only MSVC extensions used by this project.
// MinGW does not implement MSVC SEH; these wrappers retain C++ exception
// handling while building the portable parts of the source with GCC.
#ifndef _MSC_VER
#define __pragma(...)
#define __try try
#define __except(...) catch (...)

#include <cstdint>
#include <cstdlib>
#if !defined(_UCRT) && defined(__MINGW32__)
#define _set_abort_behavior(f, m) ((unsigned)0)
#endif

// Older MinGW-w64 headers use the pre-Windows-8 names for the USN/MFT
// structures. The layouts are identical to the _V0/_V2 SDK names used by
// main.cpp, so alias them when the SDK names are absent.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <winioctl.h>
#ifndef SD_MINGW_USN_ALIASES
#define SD_MINGW_USN_ALIASES
#define USN_JOURNAL_DATA_V0 USN_JOURNAL_DATA
#define MFT_ENUM_DATA_V0 MFT_ENUM_DATA
#define READ_USN_JOURNAL_DATA_V0 READ_USN_JOURNAL_DATA
#define USN_RECORD_V2 USN_RECORD
#endif

// Native Wi-Fi flag values absent from some MinGW-w64 wlanapi.h versions.
#ifndef WLAN_PROFILE_GET_PLAINTEXT_KEY
#define WLAN_PROFILE_GET_PLAINTEXT_KEY 0x00000004
#endif
#ifndef WLAN_AVAILABLE_NETWORK_CONNECTED
#define WLAN_AVAILABLE_NETWORK_CONNECTED 0x00000001
#endif
#ifndef WLAN_AVAILABLE_NETWORK_HAS_PROFILE
#define WLAN_AVAILABLE_NETWORK_HAS_PROFILE 0x00000002
#endif

#if defined(__x86_64__) && defined(__GNUC__)
// C++/WinRT's factory cache uses this MSVC intrinsic on x64. Provide the
// same compare-and-exchange semantics with GCC's 128-bit atomic builtin.
static inline unsigned char _InterlockedCompareExchange128(
    volatile int64_t* destination, int64_t exchangeHigh, int64_t exchangeLow,
    int64_t* comparandResult) {
    using i128 = __int128;
    i128 expected = (i128)(((unsigned __int128)(uint64_t)comparandResult[1] << 64) |
                            (uint64_t)comparandResult[0]);
    i128 desired = (i128)(((unsigned __int128)(uint64_t)exchangeHigh << 64) |
                           (uint64_t)exchangeLow);
    bool ok = __atomic_compare_exchange_n(
        reinterpret_cast<volatile i128*>(destination), &expected, desired,
        false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
    if (!ok) {
        comparandResult[0] = (int64_t)(uint64_t)expected;
        comparandResult[1] = (int64_t)(uint64_t)((unsigned __int128)expected >> 64);
    }
    return ok ? 1 : 0;
}
#endif
#endif
