#include "platform/system_info.h"

#include <3ds.h>
#include <sys/stat.h>

namespace pif::platform {

static constexpr const char* kPacksDir = "sdmc:/3ds/pif3ds/packs";

bool enable_new3ds_speedup() {
  bool is_new = false;
  if (R_FAILED(APT_CheckNew3DS(&is_new)) || !is_new) return false;
  osSetSpeedupEnable(true);  // 804 MHz + L2; also requested via the CIA exheader
  return true;
}

SystemInfo query_system_info(bool speedup_requested) {
  SystemInfo s;
  APT_CheckNew3DS(&s.is_new3ds);
  s.speedup_requested = speedup_requested;
  s.app_region_bytes = osGetMemRegionSize(MEMREGION_APPLICATION);
  s.app_region_used = osGetMemRegionUsed(MEMREGION_APPLICATION);
  s.heap_bytes = envGetHeapSize();
  s.linear_heap_bytes = envGetLinearHeapSize();
  s.linear_free = linearSpaceFree();
  s.vram_free = vramSpaceFree();
  s.launched_via_3dslink = __3dslink_host.s_addr != 0;
  struct stat st;
  s.packs_dir_present = stat(kPacksDir, &st) == 0 && S_ISDIR(st.st_mode);
  return s;
}

}  // namespace pif::platform
