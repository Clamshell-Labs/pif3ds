#pragma once
// Build identification. PIF_VERSION and PIF_BUILD_DATE are injected by the
// Makefile (git describe / UTC date); the fallbacks keep IDEs and host tests happy.
#ifndef PIF_VERSION
#define PIF_VERSION "0.0.0-dev"
#endif
#ifndef PIF_APP_VERSION
#define PIF_APP_VERSION "0.0.0"
#endif
#ifndef PIF_BUILD_DATE
#define PIF_BUILD_DATE "unknown"
#endif

namespace pif {
constexpr const char* kAppName = "PIF-3DS";
constexpr const char* kVersion = PIF_VERSION;
// MAJOR.MINOR.MICRO of the release (0.0.0 for development builds).
constexpr const char* kAppVersion = PIF_APP_VERSION;
constexpr const char* kBuildDate = PIF_BUILD_DATE;
// Bumped whenever an on-disk pack or save layout changes (see docs/FORMATS.md).
constexpr unsigned kPackFormatVersion = 0;
constexpr unsigned kSaveFormatVersion = 0;
}  // namespace pif
