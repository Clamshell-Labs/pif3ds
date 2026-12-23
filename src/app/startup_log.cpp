#include "app/startup_log.h"

#include <sys/stat.h>

#include <cstdarg>
#include <cstdio>

namespace pif::app::startup_log {

void begin() {
  mkdir("sdmc:/3ds", 0777);
  mkdir("sdmc:/3ds/pif3ds", 0777);
  std::remove(kPath);
}

void line(const char* fmt, ...) {
  char text[256];
  va_list ap;
  va_start(ap, fmt);
  std::vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  std::printf("%s\n", text);
  if (std::FILE* f = std::fopen(kPath, "a")) {
    std::fprintf(f, "%s\n", text);
    std::fclose(f);
  }
}

}  // namespace pif::app::startup_log
