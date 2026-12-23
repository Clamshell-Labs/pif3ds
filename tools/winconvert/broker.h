#pragma once
// Starts the worker in its sandbox and answers its requests: the only code that
// touches the disk (docs/PC_CONVERTER_SECURITY.md).
#include <atomic>
#include <functional>
#include <string>
#include <vector>

#include "win.h"

namespace pif::winconvert {

struct Job {
  std::vector<std::wstring> sources;  // full paths: game folder and/or zips, later ones win
  std::wstring out_dir;               // full path; made if missing
  std::function<void(const std::string& step, uint32_t done, uint32_t total)> progress;
  std::function<void(const std::string& line)> log;
};

class Broker {
 public:
  // Runs the conversion and returns when the worker is gone. "" = it worked,
  // otherwise what to tell the player (UTF-8).
  std::string run(const Job& job);
  // From another thread: ends the worker at once.
  void cancel();

#ifdef PIF_SANDBOX_PROBE
  std::wstring probe;  // runs the sandbox probes instead of a conversion
#endif

 private:
  bool start(const Job& job, std::string* error);
  bool serve(const Job& job, std::string* error);

  Handle process_, job_, in_, out_;
  std::atomic<bool> cancelled_{false};
  CRITICAL_SECTION lock_;

 public:
  Broker() { InitializeCriticalSection(&lock_); }
  ~Broker() { DeleteCriticalSection(&lock_); }
  Broker(const Broker&) = delete;
  Broker& operator=(const Broker&) = delete;
};

bool is_folder(const std::wstring& path);
bool is_file(const std::wstring& path);

}  // namespace pif::winconvert
