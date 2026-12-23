// The converter as a WebAssembly module (feasibility test, docs/WEB_CONVERTER.md).
// Runs inside a web worker: /game holds the player's files, read-only; /out is
// where the packs go. worker.js provides both.
#include <emscripten.h>

#include <cstdio>
#include <string>

#include "convert/fs.h"
#include "convert/game_files.h"
#include "convert/job.h"

using namespace pif::convert;

EM_JS(void, web_progress, (const char* step, int done, int total), {
  postMessage({type: 'progress', step: UTF8ToString(step), done, total});
});
EM_JS(void, web_log, (const char* line), { postMessage({type: 'log', line: UTF8ToString(line)}); });

// Every read or write leaves WebAssembly, so packs are written in big pieces.
static std::FILE* open_file(const char* path, const char* mode) {
  std::FILE* f = std::fopen(path, mode);
  if (f && mode[0] == 'w') std::setvbuf(f, nullptr, _IOFBF, 256 * 1024);
  return f;
}

// zip: the name of a zip in /game, or "" when /game is the game's folder.
// Returns "" when every pack was written, else what went wrong.
extern "C" EMSCRIPTEN_KEEPALIVE const char* pif_convert(const char* zip) {
  static std::string error;
  fs::set({open_file, [](const char* path) { return std::remove(path) == 0; },
           [](const char* from, const char* to) { return std::rename(from, to) == 0; }, nullptr});
  GameFiles files;
  if (*zip ? !files.add_zip(std::string("/game/") + zip) : !files.open_folder("/game")) {
    error = files.error();
    return error.c_str();
  }
  if (!files.exists("Data/MapInfos.rxdata")) return "This isn't the whole game: Data/MapInfos.rxdata is missing.";
  JobOptions opt;
  opt.out_dir = "/out";
  opt.reuse_sprites = false;
  ConvertJob job(files, opt);
  job.progress = [](const std::string& step, int done, int total) {
    web_progress(step.c_str(), done, total);
    return true;  // cancelling is ending the worker
  };
  job.log = [](const std::string& line) { web_log(line.c_str()); };
  error = job.run() ? "" : job.error();
  return error.c_str();
}
