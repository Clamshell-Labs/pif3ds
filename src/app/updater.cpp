#include "app/updater.h"

#include <3ds.h>
#include <sys/stat.h>

#include <cstdio>
#include <string>

#include "app/net.h"
#include "app/plain_screen.h"
#include "core/version.h"
#include "update/sha256.h"

namespace pif::app::updater {

namespace {

constexpr const char* kDir = "sdmc:/3ds/pif3ds/update";
constexpr const char* kPart = "sdmc:/3ds/pif3ds/update/pif3ds.cia.part";
constexpr const char* kCia = "sdmc:/3ds/pif3ds/update/pif3ds.cia";
constexpr const char* kCiaFsPath = "/3ds/pif3ds/update/pif3ds.cia";

volatile State g_state = State::Idle;
update::Manifest g_manifest;
std::string g_error;  // why the last check failed
Thread g_thread = nullptr;

int running_build() {
  update::Version v;
  return update::parse_version(kAppVersion, &v) ? v.build() : 0;
}

void check_main(void*) {
  if (!net::begin()) {
    g_error = "networking didn't start (is Wi-Fi on?)";
    g_state = State::Failed;
    return;
  }
  // forge.store's lesson: GitHub sometimes needs a second try from a 3DS.
  State result = State::Failed;
  for (int attempt = 0; attempt < 3 && result == State::Failed; ++attempt) {
    if (attempt > 0) svcSleepThread(10'000'000'000LL);
    std::string body, err;
    if (!net::get(update::kManifestUrl, &body, 16 * 1024, &err)) {
      std::printf("update check: %s\n", err.c_str());
      g_error = err;
      continue;
    }
    update::Manifest m;
    if (!update::parse_manifest(body, &m, &err)) {
      std::printf("update check: %s\n", err.c_str());
      g_error = err;
      break;  // a bad file won't get better on retry
    }
    if (m.version.build() > running_build()) {
      g_manifest = m;
      result = State::Available;
    } else {
      result = State::UpToDate;
    }
  }
  net::end();
  std::printf("update check: %s\n", result == State::Available  ? ("version " + g_manifest.version.str()).c_str()
                                    : result == State::UpToDate ? "up to date"
                                                                : "failed");
  g_state = result;
}

// The download/verify/install worker for run_install.
struct Job {
  enum class Phase { Download, Verify, Install, Done, Failed } phase = Phase::Download;
  volatile uint64_t got = 0, total = 0;
  volatile bool cancel = false;
  volatile bool finished = false;
  std::string error;
};

bool on_progress(uint64_t got, uint64_t total, void* ctx) {
  Job* j = static_cast<Job*>(ctx);
  j->got = got;
  j->total = total;
  return !j->cancel;
}

bool verify(Job* j) {
  std::FILE* f = std::fopen(kPart, "rb");
  if (!f) {
    j->error = "the download disappeared";
    return false;
  }
  static uint8_t buf[64 * 1024];
  update::Sha256 sha;
  uint64_t size = 0;
  size_t n;
  while ((n = std::fread(buf, 1, sizeof buf, f)) > 0) {
    sha.add(buf, n);
    size += n;
    j->got = size;
  }
  std::fclose(f);
  if (size != g_manifest.cia_size || sha.hex() != g_manifest.cia_sha256) {
    j->error = "the download is damaged (size or checksum differs)";
    return false;
  }
  std::remove(kCia);
  if (std::rename(kPart, kCia) != 0) {
    j->error = "cannot move the download into place";
    return false;
  }
  return true;
}

bool install(Job* j) {
  u64 self = 0;
  if (R_FAILED(APT_GetProgramID(&self))) {
    j->error = "cannot read this app's title ID";
    return false;
  }
  if (R_FAILED(amInit())) {
    j->error = "cannot start the title installer (am)";
    return false;
  }
  bool ok = false;
  Handle file = 0;
  if (R_FAILED(FSUSER_OpenFileDirectly(&file, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, ""),
                                       fsMakePath(PATH_ASCII, kCiaFsPath), FS_OPEN_READ, 0))) {
    j->error = "cannot open the downloaded CIA";
    amExit();
    return false;
  }
  AM_TitleEntry entry{};
  // The checksum already ties the file to update.json; the title ID guards
  // against a release that packs the wrong app.
  if (R_FAILED(AM_GetCiaFileInfo(MEDIATYPE_SD, &entry, file))) {
    j->error = "the download is not a CIA";
  } else if (entry.titleID != self) {
    j->error = "the download is a different app";
  } else {
    // AM keeps the installed title until FinishCiaInstall succeeds: a failure
    // here leaves the current version in place.
    Handle cia = 0;
    if (R_FAILED(AM_StartCiaInstall(MEDIATYPE_SD, &cia))) {
      j->error = "the installer refused to start";
    } else {
      static uint8_t buf[128 * 1024];
      u64 off = 0;
      bool io_ok = true;
      j->total = g_manifest.cia_size;
      while (off < g_manifest.cia_size) {
        u32 n = 0, wrote = 0;
        if (R_FAILED(FSFILE_Read(file, &n, off, buf, sizeof buf)) || n == 0 ||
            R_FAILED(FSFILE_Write(cia, &wrote, off, buf, n, 0)) || wrote != n) {
          io_ok = false;
          break;
        }
        off += n;
        j->got = off;
      }
      if (io_ok && R_SUCCEEDED(AM_FinishCiaInstall(cia))) {
        ok = true;
      } else {
        AM_CancelCIAInstall(cia);
        j->error = "installing failed; the current version is unchanged";
      }
    }
  }
  FSFILE_Close(file);
  amExit();
  return ok;
}

void job_main(void* arg) {
  Job* j = static_cast<Job*>(arg);
  mkdir("sdmc:/3ds", 0777);
  mkdir("sdmc:/3ds/pif3ds", 0777);
  mkdir(kDir, 0777);
  bool ok = net::begin();
  if (!ok) j->error = "cannot start networking (is Wi-Fi on?)";
  if (ok) {
    const std::string url = update::download_url(g_manifest);
    ok = net::download(url.c_str(), kPart, on_progress, j, &j->error);
    net::end();
  }
  if (ok) {
    j->phase = Job::Phase::Verify;
    j->got = 0;
    j->total = g_manifest.cia_size;
    ok = verify(j);
  }
  if (ok) {
    j->phase = Job::Phase::Install;
    j->got = 0;
    ok = install(j);
  }
  if (!ok) std::remove(kPart);
  std::remove(kCia);
  j->phase = ok ? Job::Phase::Done : Job::Phase::Failed;
  j->finished = true;
}

std::string mb(uint64_t bytes) {
  char b[32];
  std::snprintf(b, sizeof b, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  return b;
}

}  // namespace

bool supported() {
  if (envIsHomebrew()) return false;
  struct stat st;
  return stat("romfs:/packs/data.pak", &st) != 0;
}

void cleanup_staged() {
  std::remove(kPart);
  std::remove(kCia);
}

void start_check() {
  if (g_state == State::Checking || g_state == State::Available || !supported()) return;
  if (g_thread) {  // the last check has finished
    threadJoin(g_thread, U64_MAX);
    threadFree(g_thread);
    g_thread = nullptr;
  }
  g_error.clear();
  g_state = State::Checking;
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  // mbedTLS's handshake wants a deep stack.
  g_thread = threadCreate(check_main, nullptr, 256 * 1024, prio < 0x3F ? prio + 1 : prio, -2, false);
  if (!g_thread) g_state = State::Failed;
}

State state() { return g_state; }

const char* status_text() {
  static char line[160];
  if (!supported()) {
    std::snprintf(line, sizeof line, "Updates work in the installed release CIA (this is a test build).");
    return line;
  }
  switch (g_state) {
    case State::Idle: std::snprintf(line, sizeof line, "Tap Check for updates to look for a newer version."); break;
    case State::Checking: std::snprintf(line, sizeof line, "Checking for updates..."); break;
    case State::UpToDate: std::snprintf(line, sizeof line, "Up to date (version %s).", kAppVersion); break;
    case State::Available:
      std::snprintf(line, sizeof line, "Version %s is out. Install it from the title screen.",
                    g_manifest.version.str().c_str());
      break;
    case State::Failed:
      std::snprintf(line, sizeof line, "Couldn't check: %s", g_error.empty() ? "no answer" : g_error.c_str());
      break;
  }
  return line;
}
const update::Manifest& available() { return g_manifest; }

void shutdown() {
  if (!g_thread) return;
  threadJoin(g_thread, U64_MAX);
  threadFree(g_thread);
  g_thread = nullptr;
}

bool run_install(C3D_RenderTarget* top, C3D_RenderTarget* bottom) {
  shutdown();  // the check has finished: it found this update
  static Job job;
  job = Job();
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  Thread th = threadCreate(job_main, &job, 256 * 1024, prio < 0x3F ? prio + 1 : prio, -2, false);
  if (!th) {
    job.error = "out of memory";
    job.phase = Job::Phase::Failed;
    job.finished = true;
  }
  PlainScreen scr(top, bottom);
  const std::string title = "Updating to version " + g_manifest.version.str();
  while (aptMainLoop()) {
    hidScanInput();
    const u32 down = hidKeysDown();
    if (job.phase == Job::Phase::Download && (down & KEY_B)) job.cancel = true;
    if (job.finished && job.phase == Job::Phase::Failed && (down & (KEY_A | KEY_B | KEY_START))) break;
    if (job.finished && job.phase == Job::Phase::Done) break;
    scr.begin();
    scr.text("Pokémon Infinite Fusion 3DS", 10, 8, 0.7f, kAccent);
    float y = scr.text(title, 10, 40, 0.55f, kText);
    const uint64_t got = job.got, total = job.total;
    switch (job.phase) {
      case Job::Phase::Download:
        y = scr.text("Downloading... " + mb(got) + (total ? " of " + mb(total) : std::string()), 10, y + 8, 0.48f,
                     kText);
        scr.bar(10, y + 6, 380, 14, total ? static_cast<float>(got) / static_cast<float>(total) : 0.0f);
        break;
      case Job::Phase::Verify:
        y = scr.text("Checking the download...", 10, y + 8, 0.48f, kText);
        scr.bar(10, y + 6, 380, 14, total ? static_cast<float>(got) / static_cast<float>(total) : 0.0f);
        break;
      case Job::Phase::Install:
        y = scr.text("Installing... Don't turn off the console.", 10, y + 8, 0.48f, kText);
        scr.bar(10, y + 6, 380, 14, total ? static_cast<float>(got) / static_cast<float>(total) : 0.0f);
        break;
      case Job::Phase::Done:
        scr.text("Installed. Restarting...", 10, y + 8, 0.48f, kText);
        break;
      case Job::Phase::Failed:
        y = scr.text("The update did not install: " + job.error, 10, y + 8, 0.48f, kBad);
        scr.text("Your saves and the current version are unchanged.", 10, y + 6, 0.45f, kDim);
        break;
    }
    scr.bottom();
    if (job.phase == Job::Phase::Download)
      scr.text("B  Cancel", 10, 216, 0.45f, kDim);
    else if (job.phase == Job::Phase::Failed)
      scr.text("A  Close", 10, 216, 0.45f, kDim);
    scr.end();
  }
  if (th) {
    job.cancel = true;
    threadJoin(th, U64_MAX);
    threadFree(th);
  }
  return job.phase == Job::Phase::Done;
}

}  // namespace pif::app::updater
