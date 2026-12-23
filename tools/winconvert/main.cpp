// PIF-3DS-Converter.exe: the converter for Windows.
//   (double-click)                                  the window
//   --convert GAME [ZIP]... --out FOLDER            the same without a window, for tests and scripts
//   --worker ...                                    started by the two above, inside the sandbox
#include <cstdio>
#include <string>
#include <vector>

#include "broker.h"
#include "gui.h"
#include "win.h"
#include "worker.h"
#ifdef PIF_SANDBOX_PROBE
#include "probe.h"
#endif

using namespace pif::winconvert;

namespace {

void print(const std::string& line) {
  const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
  if (out && out != INVALID_HANDLE_VALUE) write_all(out, (line + "\r\n").data(), line.size() + 2);
}

std::wstring full(const wchar_t* path) {
  std::wstring p(32768, L'\0');
  p.resize(GetFullPathNameW(path, static_cast<DWORD>(p.size()), &p[0], nullptr));
  while (p.size() > 3 && p.back() == L'\\') p.pop_back();
  return p;
}

int convert(int argc, wchar_t** argv) {
  Job job;
  for (int i = 2; i < argc; ++i) {
    if (std::wstring(argv[i]) == L"--out" && i + 1 < argc) job.out_dir = full(argv[++i]);
    else job.sources.push_back(full(argv[i]));
  }
  if (job.sources.empty() || job.sources.size() > 9 || job.out_dir.empty()) {
    print("usage: --convert GAME [ZIP]... --out FOLDER");
    return 2;
  }
  for (const std::wstring& s : job.sources)
    if (!is_folder(s) && !is_file(s)) {
      print("not found: " + narrow(s));
      return 2;
    }
  job.log = print;
  Broker broker;
  const std::string error = broker.run(job);
  print(error.empty() ? "done" : "failed: " + error);
  return error.empty() ? 0 : 1;
}

#ifdef PIF_SANDBOX_PROBE
// --probe FOLDER|PORT  (probe.h)
int probe(const wchar_t* where) {
  Job job;
  Broker broker;
  broker.probe = std::wstring(where) + L"|" + std::to_wstring(GetCurrentProcessId());
  job.out_dir = full(std::wstring(where).substr(0, std::wstring(where).rfind(L'|')).c_str());
  job.log = print;
  print("In the sandbox:");
  const std::string bad = broker.run(job);
  print("Without it:");
  const int without = probe_from_window(broker.probe.c_str());
  print(bad.empty() ? "PASS" : "FAIL: " + bad);
  return bad.empty() && without > 0 ? 0 : 1;
}
#endif

}  // namespace

// Splits the command line by the C runtime's rules (no shell32 in the worker).
extern "C" int __cdecl __wgetmainargs(int*, wchar_t***, wchar_t***, int, int*);

int WINAPI WinMain(HINSTANCE, HINSTANCE, LPSTR, int) {
  // startup.cpp has already limited where DLLs may come from.
  int argc = 0, start_info = 0;
  wchar_t **argv = nullptr, **env = nullptr;
  if (__wgetmainargs(&argc, &argv, &env, 0, &start_info) < 0) return 1;
  const std::wstring mode = argc > 1 ? argv[1] : L"";
  if (mode == L"--worker") return argc == 5 ? run_worker(argv[2], argv[3], argv[4]) : 2;
  if (mode == L"--convert") return convert(argc, argv);
#ifdef PIF_SANDBOX_PROBE
  if (mode == L"--probe" && argc == 3) return probe(argv[2]);
#endif
  return run_window();
}
