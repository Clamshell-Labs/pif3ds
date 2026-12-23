// PIF-3DS entry point.
// If exported packs are present on the SD card, run the overworld (M3);
// otherwise show the M1 system/info screen with instructions.
// No allocation inside the frame loop: world memory is reserved once here.
#include <3ds.h>
#include <citro2d.h>
#include <malloc.h>

#include <cstdio>

#include "app/overworld.h"
#include "app/net.h"
#include "app/setup.h"
#include "app/startup_log.h"
#include "app/updater.h"
#include "core/arena.h"
#include "core/crc32.h"
#include "core/version.h"
#include "platform/system_info.h"

// libctru's split of the app's memory: this much for textures and sound, the
// rest for everything else. Left alone it takes 32 MB, and with 64 MB in all
// (D-108) the rest is then too small.
u32 __ctru_linear_heap_size = 28u << 20;

namespace {

constexpr u32 kClearTop = C2D_Color32(0x18, 0x1C, 0x2A, 0xFF);
constexpr u32 kClearBottom = C2D_Color32(0x10, 0x12, 0x1A, 0xFF);
constexpr u32 kTextColor = C2D_Color32(0xF0, 0xF0, 0xF0, 0xFF);
constexpr u32 kAccent = C2D_Color32(0xFF, 0xC8, 0x40, 0xFF);

// data.pak (terrain, player sprites, Pokémon tables) and the mons.pak
// authors stay resident: 7 MB with the whole game (startup.log has the number).
// Too small, and every sprite is a "?"; too big, and the game does not fit in
// the 64 MB some consoles give it (D-108).
constexpr size_t kDataArenaBytes = 8u << 20;

// stdout over the network when started by `3dslink -s`.
bool g_linked = false;

void init_3dslink_stdio() {
  if (__3dslink_host.s_addr == 0) return;
  g_linked = pif::app::net::begin();
  if (g_linked) link3dsStdio();
}

void shutdown_3dslink_stdio() {
  if (g_linked) pif::app::net::end();
  g_linked = false;
}

void parse(C2D_TextBuf buf, C2D_Text* out, const char* s) {
  C2D_TextParse(out, buf, s);
  C2D_TextOptimize(out);
}

// Shown when the packs are there but the game could not start: why, and the
// numbers that help to find out.
struct InfoScreen {
  C2D_Text title, version, hint, sys[8];
  int lines = 0;

  void init(C2D_TextBuf buf, const pif::platform::SystemInfo& info, const char* viewer_status) {
    char line[160], problem[240];
    std::snprintf(problem, sizeof problem,
                  "The game could not start:\n%s\nDetails: sdmc:/3ds/pif3ds/startup.log", viewer_status);
    parse(buf, &title, pif::kAppName);
    std::snprintf(line, sizeof line, "v%s  (built %s)", pif::kVersion, pif::kBuildDate);
    parse(buf, &version, line);
    parse(buf, &hint, problem);
    std::snprintf(line, sizeof line, "Console: %s   speed-up: %s",
                  info.is_new3ds ? "New 3DS" : "Old 3DS (unsupported)",
                  info.speedup_requested ? "on (804 MHz + L2)" : "off");
    parse(buf, &sys[lines++], line);
    std::snprintf(line, sizeof line, "APPLICATION region: %lu KB (%lu KB used)",
                  static_cast<unsigned long>(info.app_region_bytes / 1024),
                  static_cast<unsigned long>(info.app_region_used / 1024));
    parse(buf, &sys[lines++], line);
    std::snprintf(line, sizeof line, "heap %lu KB   linear heap %lu KB",
                  static_cast<unsigned long>(info.heap_bytes / 1024),
                  static_cast<unsigned long>(info.linear_heap_bytes / 1024));
    parse(buf, &sys[lines++], line);
    std::snprintf(line, sizeof line, "linear free %lu KB   VRAM free %lu KB",
                  static_cast<unsigned long>(info.linear_free / 1024),
                  static_cast<unsigned long>(info.vram_free / 1024));
    parse(buf, &sys[lines++], line);
    std::snprintf(line, sizeof line, "game: %s", viewer_status);
    parse(buf, &sys[lines++], line);
    std::snprintf(line, sizeof line, "crc32(\"123456789\") = %08lX (expect CBF43926)",
                  static_cast<unsigned long>(pif::crc32("123456789", 9)));
    parse(buf, &sys[lines++], line);
    parse(buf, &sys[lines++], "START: exit");
  }

  void draw(C3D_RenderTarget* top, C3D_RenderTarget* bottom, const C2D_Text& stats) const {
    C2D_TargetClear(top, kClearTop);
    C2D_SceneBegin(top);
    C2D_DrawText(&title, C2D_WithColor | C2D_AlignCenter, 200.0f, 60.0f, 0.0f, 1.2f, 1.2f, kAccent);
    C2D_DrawText(&version, C2D_WithColor | C2D_AlignCenter, 200.0f, 105.0f, 0.0f, 0.6f, 0.6f, kTextColor);
    C2D_DrawText(&hint, C2D_WithColor | C2D_AlignCenter, 200.0f, 135.0f, 0.0f, 0.5f, 0.5f, kTextColor);
    C2D_DrawText(&stats, C2D_WithColor, 8.0f, 218.0f, 0.0f, 0.45f, 0.45f, kTextColor);
    C2D_TargetClear(bottom, kClearBottom);
    C2D_SceneBegin(bottom);
    C2D_DrawText(&version, C2D_WithColor, 8.0f, 8.0f, 0.0f, 0.5f, 0.5f, kAccent);
    for (int i = 0; i < lines; ++i)
      C2D_DrawText(&sys[i], C2D_WithColor, 8.0f, 36.0f + 26.0f * static_cast<float>(i), 0.0f, 0.45f, 0.45f,
                   kTextColor);
  }
};

}  // namespace

int main() {
  const bool speedup = pif::platform::enable_new3ds_speedup();

  gfxInitDefault();
  init_3dslink_stdio();
  const bool has_romfs = R_SUCCEEDED(romfsInit());  // only a bundled CIA has one
  C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
  C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
  C2D_Prepare();

  C3D_RenderTarget* top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
  C3D_RenderTarget* bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);

  // Setup first, while the whole heap is free: find the player's game files and
  // convert them into packs if needed (C4). After a conversion the app restarts
  // itself so the game starts with a clean heap.
  pif::app::startup_log::begin();
  pif::app::startup_log::line("%s v%s (%s)", pif::kAppName, pif::kVersion, pif::kBuildDate);
  pif::app::startup_log::line("memory mode %lu, app region %lu KB (%lu KB used), heap %lu KB, linear %lu KB",
                              static_cast<unsigned long>(OS_KernelConfig->app_memtype),
                              static_cast<unsigned long>(osGetMemRegionSize(MEMREGION_APPLICATION) / 1024),
                              static_cast<unsigned long>(osGetMemRegionUsed(MEMREGION_APPLICATION) / 1024),
                              static_cast<unsigned long>(envGetHeapSize() / 1024),
                              static_cast<unsigned long>(envGetLinearHeapSize() / 1024));
  pif::app::SetupResult setup;
  do setup = pif::app::run_setup(top, bottom);
  while (setup == pif::app::SetupResult::Again);
  if (setup != pif::app::SetupResult::Play) {
    if (setup == pif::app::SetupResult::Restart) aptSetChainloaderToSelf();
    C2D_Fini();
    C3D_Fini();
    if (has_romfs) romfsExit();
    shutdown_3dslink_stdio();
    gfxExit();
    return 0;
  }

  pif::app::updater::cleanup_staged();
  pif::app::updater::start_check();  // in the background; the title shows a button if one is out

  // Map slots for the current map and its neighbours (Overworld::kMemoryBytes).
  void* world_mem = memalign(16, pif::app::Overworld::kMemoryBytes);
  void* data_mem = memalign(16, kDataArenaBytes);
  pif::Arena data_arena(data_mem, data_mem ? kDataArenaBytes : 0);

  static pif::app::Overworld viewer;  // large; keep off the stack
  const bool has_memory = world_mem && data_mem;
  const bool has_maps = has_memory && viewer.init(world_mem, data_arena);
  const char* start_status = has_maps ? "ok" : has_memory ? viewer.status() : "not enough memory";
  pif::app::startup_log::line("game: %s, linear free %lu KB, heap used %lu KB, data %lu of %lu KB", start_status,
                              static_cast<unsigned long>(linearSpaceFree() / 1024),
                              static_cast<unsigned long>(mallinfo().uordblks / 1024),
                              static_cast<unsigned long>(data_arena.used() / 1024),
                              static_cast<unsigned long>(data_arena.capacity() / 1024));

  const pif::platform::SystemInfo info = pif::platform::query_system_info(speedup);
  std::printf("new3ds=%d speedup=%d app_region=%luKB heap=%luKB linear=%luKB\n", info.is_new3ds,
              info.speedup_requested, static_cast<unsigned long>(info.app_region_bytes / 1024),
              static_cast<unsigned long>(info.heap_bytes / 1024),
              static_cast<unsigned long>(info.linear_heap_bytes / 1024));

  C2D_TextBuf static_buf = C2D_TextBufNew(1536);
  C2D_TextBuf dynamic_buf = C2D_TextBufNew(128);
  InfoScreen info_screen;
  info_screen.init(static_buf, info, start_status);

  char line[160];
  C2D_Text stats;
  parse(dynamic_buf, &stats, "frame: --");
  u64 window_start = osGetTime();
  const u64 t0 = window_start;
  u32 frames = 0;
  float worst_ms = 0.0f;
  u64 last_tick = svcGetSystemTick();

  while (aptMainLoop()) {
    hidScanInput();
    const u32 down = hidKeysDown();
    if (!has_maps && (down & KEY_START)) break;  // the system screen; in the game START opens the menu
    if (has_maps && viewer.wants_exit()) break;

    const u64 now_tick = svcGetSystemTick();
    const float frame_ms = static_cast<float>(now_tick - last_tick) / CPU_TICKS_PER_MSEC;
    last_tick = now_tick;
    if (frame_ms > worst_ms) worst_ms = frame_ms;
    ++frames;
    const u64 now = osGetTime();
    if (now - window_start >= 1000) {
      std::snprintf(line, sizeof line, "%lu fps  worst %.1f ms  GPU %.0f%%  CPU %.0f%%",
                    static_cast<unsigned long>(frames), static_cast<double>(worst_ms),
                    static_cast<double>(C3D_GetDrawingTime() * 6.0f),
                    static_cast<double>(C3D_GetProcessingTime() * 6.0f));
      C2D_TextBufClear(dynamic_buf);
      parse(dynamic_buf, &stats, line);
      frames = 0;
      worst_ms = 0.0f;
      window_start = now;
    }

    if (has_maps) viewer.update(down, hidKeysHeld());

    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    if (has_maps) {
      viewer.draw_top(top, static_cast<uint32_t>(now - t0));
      if (viewer.show_perf()) {
        C2D_DrawRectSolid(0.0f, 222.0f, 0.95f, 400.0f, 18.0f, C2D_Color32(0, 0, 0, 0x90));
        C2D_DrawText(&stats, C2D_WithColor, 4.0f, 224.0f, 0.96f, 0.4f, 0.4f, kTextColor);
      }
      viewer.draw_bottom(bottom);
    } else {
      info_screen.draw(top, bottom, stats);
    }
    C3D_FrameEnd(0);
  }

  const bool update = has_maps && viewer.wants_update();
  viewer.shutdown();
  C2D_TextBufDelete(dynamic_buf);
  C2D_TextBufDelete(static_buf);
  free(data_mem);
  free(world_mem);
  data_mem = world_mem = nullptr;
  if (update && pif::app::updater::run_install(top, bottom)) aptSetChainloaderToSelf();
  pif::app::updater::shutdown();
  C2D_Fini();
  C3D_Fini();
  if (has_romfs) romfsExit();
  shutdown_3dslink_stdio();
  gfxExit();
  return 0;
}
