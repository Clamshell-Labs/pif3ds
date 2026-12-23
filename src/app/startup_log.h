#pragma once
// sdmc:/3ds/pif3ds/startup.log: what the last start-up saw, for problems that
// only happen on a real console. Rewritten at every start; holds no game data.
namespace pif::app::startup_log {

inline constexpr const char* kPath = "sdmc:/3ds/pif3ds/startup.log";

void begin();
// One printf-style line, also sent to stdout. Closed at once, so it survives a crash.
[[gnu::format(printf, 1, 2)]] void line(const char* fmt, ...);

}  // namespace pif::app::startup_log
