#include "app/setup.h"

#include <3ds.h>
#include <dirent.h>
#include <sys/stat.h>

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "convert/game_data.h"
#include "convert/game_files.h"
#include "convert/job.h"
#include "app/plain_screen.h"
#include "app/startup_log.h"
#include "platform/file.h"

namespace pif::app {

namespace {

constexpr const char* kRoot = "sdmc:/3ds/pif3ds";
constexpr const char* kPacks = "sdmc:/3ds/pif3ds/packs";
// The converter needs about 60 MB; a console in the 64 MB mode can't run it (D-108).
constexpr u32 kConvertHeap = 60u << 20;
constexpr const char* kLog = "sdmc:/3ds/pif3ds/convert.log";
bool exists(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0;
}

bool is_dir(const std::string& p) {
  struct stat st;
  return stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

bool ends_with_zip(const std::string& n) {
  if (n.size() < 4) return false;
  std::string e = n.substr(n.size() - 4);
  for (char& c : e) c = static_cast<char>(c >= 'A' && c <= 'Z' ? c + 32 : c);
  return e == ".zip";
}

// Where the player may have put the game (docs/GETTING_GAME_FILES.md):
// sdmc:/3ds/pif3ds/game/, sdmc:/3ds/pif3ds/game.zip (+ graphics.zip), or a
// folder or zip on the SD root holding Data/MapInfos.rxdata within two levels.
bool find_game(convert::GameFiles* files, std::string* where) {
  const std::string game_dir = std::string(kRoot) + "/game";
  if (is_dir(game_dir) && files->open_folder(game_dir)) {
    *where = game_dir;
    return true;
  }
  for (const std::string& dir : {std::string(kRoot), std::string("sdmc:")}) {
    DIR* d = opendir((dir + "/").c_str());
    if (!d) continue;
    std::vector<std::string> names;
    while (dirent* e = readdir(d)) names.push_back(e->d_name);
    closedir(d);
    for (const std::string& n : names) {
      if (n == "." || n == ".." || n == "Nintendo 3DS" || n == "3ds" || n == "packs") continue;
      const std::string p = dir + "/" + n;
      if (ends_with_zip(n)) {
        if (n == "graphics.zip" || n == "Graphics.zip") continue;
        convert::GameFiles z;
        if (!z.add_zip(p) || !z.exists("Data/MapInfos.rxdata")) continue;
        *files = convert::GameFiles();
        files->add_zip(p);
        const std::string gfx = dir + "/graphics.zip";
        if (exists(gfx)) files->add_zip(gfx);
        *where = p;
        return true;
      }
      if (!is_dir(p)) continue;
      // The folder itself, or one level down ("Infinite Fusion/InfiniteFusion").
      std::vector<std::string> cands = {p};
      if (DIR* sd = opendir(p.c_str())) {
        while (dirent* e = readdir(sd))
          if (e->d_name[0] != '.') cands.push_back(p + "/" + e->d_name);
        closedir(sd);
      }
      for (const std::string& c : cands) {
        if (!exists(c + "/Data/MapInfos.rxdata")) continue;
        *files = convert::GameFiles();
        if (files->open_folder(c)) {
          *where = c;
          return true;
        }
      }
    }
  }
  return false;
}

struct Shared {
  LightLock lock;
  std::string step;
  int done = 0, total = 1;
  volatile bool finished = false, ok = false, cancel = false;
  std::string error;
  convert::GameFiles* files = nullptr;
};

void append_log(const std::string& line) {
  if (std::FILE* f = std::fopen(kLog, "a")) {
    std::fprintf(f, "%s\n", line.c_str());
    std::fclose(f);
  }
}

void job_thread(void* arg) {
  auto* sh = static_cast<Shared*>(arg);
  convert::JobOptions opt;
  opt.out_dir = kPacks;
  opt.resume = true;
  convert::ConvertJob job(*sh->files, opt);
  job.progress = [sh](const std::string& step, int done, int total) {
    LightLock_Lock(&sh->lock);
    if (sh->step != step) append_log("step: " + step);
    sh->step = step;
    sh->done = done;
    sh->total = total > 0 ? total : 1;
    LightLock_Unlock(&sh->lock);
    return !sh->cancel;
  };
  job.log = [](const std::string& line) { append_log(line); };
  const bool ok = job.run();
  LightLock_Lock(&sh->lock);
  sh->ok = ok;
  sh->error = job.error();
  LightLock_Unlock(&sh->lock);
  append_log(ok ? "finished" : "failed: " + job.error());
  sh->finished = true;
}


}  // namespace

SetupResult run_setup(C3D_RenderTarget* top, C3D_RenderTarget* bottom) {
  // A bundled CIA (development, D-050) carries its packs in RomFS.
  if (exists("romfs:/packs/data.pak")) return SetupResult::Play;
  mkdir("sdmc:/3ds", 0777);
  mkdir(kRoot, 0777);
  mkdir(kPacks, 0777);
  // A finished conversion leaves a stamp; packs without one are from a run that stopped part-way.
  const platform::PackFolder packs = platform::probe_pack_folder(kPacks);
  startup_log::line("packs folder: opened %d (errno %d), %d files, %d maps, data.pak %d, convert.stamp %d", packs.opened,
                    packs.error, packs.files, packs.maps, packs.data, packs.stamp);
  const bool have_packs = packs.stamp;
  const bool partial = !have_packs && packs.data;

  PlainScreen scr(top, bottom);
  // Indexing a game folder takes a few seconds on the SD card: say so.
  scr.begin();
  scr.text("Pokémon Infinite Fusion 3DS", 10, 8, 0.7f, kAccent);
  scr.text("Looking for your game files...", 10, 40, 0.55f, kText);
  scr.bottom();
  scr.end();
  static convert::GameFiles files;  // big index; off the stack
  std::string where;
  files = convert::GameFiles();  // empty again after "Look again"
  const bool found = find_game(&files, &where);
  startup_log::line("game files: %s", found ? where.c_str() : "none");
  if (found && have_packs && convert::ConvertJob::up_to_date(files, kPacks)) return SetupResult::Play;
  // Packs copied from a PC (no stamp) or from before; nothing to convert from.
  if (!found && (have_packs || partial)) return SetupResult::Play;

  const convert::GameVersion ver = found ? convert::read_game_version(files) : convert::GameVersion{};
  enum class State { Missing, Ready, Running, Failed, Done } state = found ? State::Ready : State::Missing;
  char packs_line[120];
  if (packs.opened)
    std::snprintf(packs_line, sizeof packs_line, "The packs folder has %d files now, %d of them maps, and no data.pak.",
                  packs.files, packs.maps);
  else
    std::snprintf(packs_line, sizeof packs_line, "The packs folder can't be opened (error %d).", packs.error);
  const bool can_convert = envGetHeapSize() >= kConvertHeap;
  Shared sh;
  LightLock_Init(&sh.lock);
  sh.files = &files;
  Thread th = nullptr;
  u64 started = 0, done_at = 0;

  while (aptMainLoop()) {
    hidScanInput();
    const u32 down = hidKeysDown();
    if (state == State::Missing && (down & (KEY_START | KEY_B))) return SetupResult::Quit;
    if (state == State::Missing && (down & KEY_A)) return SetupResult::Again;
    if (state == State::Ready) {
      if (down & (KEY_START | KEY_B)) return have_packs ? SetupResult::Play : SetupResult::Quit;
      if ((down & KEY_A) && can_convert) {
        std::remove(kLog);
        append_log("game: " + where + " (" + ver.game + ")");
        s32 prio = 0x30;
        svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
        // The parsers recurse; give the job a roomy stack. A lower priority
        // than the UI keeps the progress bar moving.
        th = threadCreate(job_thread, &sh, 512 * 1024, prio + 1 < 0x3F ? prio + 1 : prio, -2, false);
        if (th) {
          state = State::Running;
          started = osGetTime();
        } else {
          sh.error = "could not start the converter (out of memory)";
          state = State::Failed;
        }
      }
    } else if (state == State::Running) {
      if (down & KEY_B) sh.cancel = true;
      if (sh.finished) {
        threadJoin(th, U64_MAX);
        threadFree(th);
        th = nullptr;
        state = sh.ok ? State::Done : State::Failed;
        done_at = osGetTime();
      }
    } else if (state == State::Failed) {
      if (down & (KEY_START | KEY_B)) return SetupResult::Quit;
    } else if (state == State::Done) {
      if (osGetTime() - done_at > 1500) return SetupResult::Restart;
    }

    scr.begin();
    scr.text("Pokémon Infinite Fusion 3DS", 10, 8, 0.7f, kAccent);
    float y = 40;
    switch (state) {
      case State::Missing:
        y = scr.text("No converted packs or game files were found.", 10, y, 0.55f, kText);
        y = scr.text("Converted on a PC? Copy the packs folder to:", 10, y + 4, 0.48f, kDim);
        y = scr.text("sdmc:/3ds/pif3ds/packs/", 10, y, 0.48f, kText);
        y = scr.text("To convert on this 3DS, copy your Infinite Fusion folder or zip to:", 10, y + 4, 0.48f, kDim);
        y = scr.text("sdmc:/3ds/pif3ds/game/   or   sdmc:/3ds/pif3ds/game.zip", 10, y, 0.48f, kText);
        scr.text(packs_line, 10, y + 6, 0.48f, kAccent);
        break;
      case State::Ready:
        y = scr.text("Found Infinite Fusion " + (ver.game.empty() ? std::string("(unknown version)") : ver.game), 10, y,
                     0.55f, kText);
        y = scr.text(where, 10, y, 0.45f, kDim);
        y = scr.text(!can_convert ? "This 3DS gives the app too little memory to convert the game. Use the converter for Windows and copy its packs folder to sdmc:/3ds/pif3ds/packs/."
                     : have_packs ? "This app version or your game files are new, so they need converting again. "
                                  "Sprites that didn't change are kept."
                     : partial  ? "The last conversion did not finish. Convert again to play: it goes on from the sprites it already has."
                                : "The game needs converting for the 3DS once, with every sprite in it. This may take about four "
                                  "hours and needs about 1.2 GB free on the SD card. Keep the console charging. The converter for "
                                  "Windows does it in minutes.",
                     10, y + 8, 0.48f, kText);
        if (ver.game != "6.9.5")
          scr.text("This app was tested with 6.9.5; other versions usually work.", 10, y + 6, 0.45f, kDim);
        break;
      case State::Running: {
        LightLock_Lock(&sh.lock);
        const std::string step = sh.step;
        const int d = sh.done, t = sh.total;
        LightLock_Unlock(&sh.lock);
        y = scr.text("Converting your game files...", 10, y, 0.55f, kText);
        y = scr.text(step, 10, y + 4, 0.5f, kDim);
        scr.bar(10, y + 10, 380, 14, static_cast<float>(d) / static_cast<float>(t));
        char line[96];
        const u64 secs = (osGetTime() - started) / 1000;
        std::snprintf(line, sizeof line, "%d / %d    %llu:%02llu", d, t, secs / 60, secs % 60);
        scr.text(line, 10, y + 30, 0.45f, kDim);
        break;
      }
      case State::Failed:
        y = scr.text(sh.error == "cancelled" ? "Conversion cancelled." : "Conversion failed.", 10, y, 0.55f, kBad);
        if (sh.error != "cancelled") y = scr.text(sh.error, 10, y + 4, 0.45f, kText);
        y = scr.text("The sprites that were finished are kept. Convert again to go on from there.", 10, y + 4, 0.45f, kText);
        scr.text(std::string("Details: ") + kLog, 10, y + 8, 0.45f, kDim);
        break;
      case State::Done:
        scr.text("Done! Restarting into the game...", 10, y, 0.55f, kBar);
        break;
    }
    scr.bottom();
    const char* hint = state == State::Ready     ? (can_convert ? "A  Convert        B  Not now" : have_packs ? "B  Play with the packs you have" : "B  Quit")
                       : state == State::Running ? "B  Cancel"
                       : state == State::Done    ? ""
                       : state == State::Missing ? "A  Look again     B  Quit"
                                                 : "B  Quit";
    scr.text(hint, 10, 200, 0.5f, kText, 300.0f);
    scr.end();
  }
  if (th) {
    sh.cancel = true;
    threadJoin(th, U64_MAX);
    threadFree(th);
  }
  return SetupResult::Quit;
}

}  // namespace pif::app
