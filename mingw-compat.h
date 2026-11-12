#pragma once

// Compatibility for the Windows-only MSVC extensions used by this project.
// MinGW does not implement MSVC SEH; these wrappers retain C++ exception
// handling while building the portable parts of the source with GCC.
#ifndef _MSC_VER
#define __pragma(...)
#define __try try
#define __except(...) catch (...)
#endif
