/** @file platform.h  @brief OS / capability detection. MIT. */
#pragma once

#if defined(_WIN32) || defined(_WIN64)
#  define CPPUX_OS_WINDOWS 1
#  define CPPUX_OS_NAME "windows"
#elif defined(__APPLE__)
#  include <TargetConditionals.h>
#  define CPPUX_OS_MACOS 1
#  define CPPUX_OS_NAME "macos"
#elif defined(__linux__)
#  define CPPUX_OS_LINUX 1
#  define CPPUX_OS_NAME "linux"
#elif defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
#  define CPPUX_OS_BSD 1
#  define CPPUX_OS_NAME "bsd"
#else
#  define CPPUX_OS_UNKNOWN 1
#  define CPPUX_OS_NAME "unknown"
#endif

#if defined(CPPUX_OS_WINDOWS)
#  define CPPUX_HAS_POSIX_SHM 0
#elif defined(CPPUX_OS_LINUX) || defined(CPPUX_OS_BSD) || defined(CPPUX_OS_MACOS)
#  define CPPUX_HAS_POSIX_SHM 1
#endif

// Optional backend capabilities are supplied by the build system only after
// their headers and libraries have been found. Never infer them from the OS.

// Builtin backend is always compiled: guarantees a working font path everywhere.
#define CPPUX_HAS_BUILTIN_FONT 1

#if defined(cppux_EXPORTS) && defined(CPPUX_OS_WINDOWS)
#  define CPPUX_API __declspec(dllexport)
#elif defined(CPPUX_SHARED) && defined(CPPUX_OS_WINDOWS)
#  define CPPUX_API __declspec(dllimport)
#else
#  define CPPUX_API
#endif

namespace cppux { constexpr const char* CPPUX_VERSION = "4.1.0"; }
