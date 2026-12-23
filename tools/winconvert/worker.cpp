#include "worker.h"

#include <fcntl.h>
#include <io.h>

#include <algorithm>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "convert/fs.h"
#include "convert/job.h"
#include "policy.h"
#include "win.h"
#ifdef PIF_SANDBOX_PROBE
#include "probe.h"
#endif

namespace pif::winconvert {

namespace {

HANDLE g_in, g_out;

Reply ask(Request kind, const std::string& text, uint32_t arg0 = 0, uint32_t arg1 = 0) {
  const std::string t = text.substr(0, kMaxText);
  const RequestHeader h{static_cast<uint32_t>(kind), arg0, arg1, static_cast<uint32_t>(t.size())};
  Reply r{};
  // Without the other process there is nothing left to do here.
  if (!write_all(g_out, &h, sizeof h) || !write_all(g_out, t.data(), t.size()) || !read_all(g_in, &r, sizeof r)) ExitProcess(3);
  return r;
}

std::FILE* open_file(const char* path, const char* mode) {
  const bool write = mode[0] == 'w', update = write && mode[1] == '+';
  const Reply r = ask(Request::Open, path, static_cast<uint32_t>(update ? Mode::Update : write ? Mode::Write : Mode::Read));
  if (!r.ok) return nullptr;
  const int fd = _open_osfhandle(static_cast<intptr_t>(r.handle), _O_BINARY | (write ? 0 : _O_RDONLY));
  if (fd < 0) return nullptr;
  std::FILE* f = _fdopen(fd, mode);
  if (!f) _close(fd);
  return f;
}

bool list_files(const char* root, std::vector<std::string>* names) {
  const Reply r = ask(Request::List, root);
  if (!r.ok) return false;
  std::string all(r.size, '\0');
  if (!read_all(g_in, &all[0], all.size())) ExitProcess(3);
  for (size_t p = 0; p < all.size();) {
    const size_t e = std::min(all.find('\0', p), all.size());
    names->push_back(all.substr(p, e - p));
    p = e + 1;
  }
  return true;
}

int finish(const std::string& error) {
  ask(Request::Finish, error, error.empty() ? 1 : 0);
  return error.empty() ? 0 : 1;
}

int convert_game(const std::string& sources) {
  convert::fs::set({open_file, [](const char* path) { return ask(Request::Remove, path).ok != 0; },
                    [](const char* from, const char*) { return ask(Request::Rename, from).ok != 0; }, list_files});
  static convert::GameFiles files;
  for (size_t i = 0; i < sources.size(); ++i) {
    const std::string n = std::to_string(i);
    if (sources[i] == 'f' ? !files.open_folder("game" + n) : !files.add_zip("zip" + n))
      return finish(sources[i] == 'f' ? "This folder isn't the game: it has no Data\\MapInfos.rxdata."
                                      : "This zip can't be read, or isn't the game.");
  }
  if (!files.exists("Data/MapInfos.rxdata")) return finish("This isn't the whole game: Data\\MapInfos.rxdata is missing.");
  convert::JobOptions opt;
  opt.out_dir = "out";
  convert::ConvertJob job(files, opt);
  job.progress = [](const std::string& step, int done, int total) {
    ask(Request::Progress, step, static_cast<uint32_t>(done), static_cast<uint32_t>(total));
    return true;  // Cancel ends this process
  };
  job.log = [](const std::string& line) { ask(Request::Log, line); };
  if (job.run()) return finish("");
  return finish(job.error().empty() ? "The conversion stopped." : job.error());
}

bool parse_handle(const wchar_t* text, HANDLE* out) {
  wchar_t* end = nullptr;
  const unsigned long long v = wcstoull(text, &end, 10);
  *out = reinterpret_cast<HANDLE>(static_cast<uintptr_t>(v));
  return v != 0 && *end == L'\0' && GetFileType(*out) == FILE_TYPE_PIPE;
}

}  // namespace

int run_worker(const wchar_t* read_pipe, const wchar_t* write_pipe, const wchar_t* sources) {
#ifndef PIF_NO_SANDBOX
  if (!in_app_container(GetCurrentProcess())) return 2;  // never parse anything outside the sandbox
#endif
  if (!parse_handle(read_pipe, &g_in) || !parse_handle(write_pipe, &g_out)) return 2;
  // A failed check ends this process on the spot, without a message box.
  std::signal(SIGABRT, [](int) { TerminateProcess(GetCurrentProcess(), 4); });
#ifdef PIF_SANDBOX_PROBE
  if (sources[0] == L'p') {
    const std::string bad = probe_from_worker(sources + 1, [](Request k, const std::string& t, uint32_t a) { return ask(k, t, a); });
    return finish(bad);
  }
#endif
  std::string kinds;
  for (const wchar_t* p = sources; *p; ++p) {
    if ((*p != L'f' && *p != L'z') || kinds.size() >= 9) return 2;
    kinds += static_cast<char>(*p);
  }
  return kinds.empty() ? 2 : convert_game(kinds);
}

}  // namespace pif::winconvert
