#pragma once
#include <cstdint>

namespace pif::platform {

// Snapshot of the things M1 needs to prove: which console we're on, whether the
// New 3DS speed-up took, and how much memory the launcher actually gave us.
struct SystemInfo {
  bool is_new3ds = false;
  bool speedup_requested = false;
  uint32_t app_region_bytes = 0;   // MEMREGION_APPLICATION size (64 MB, 124 MB, ...)
  uint32_t app_region_used = 0;   // osGetMemRegionUsed; can exceed size under some emulators
  uint32_t heap_bytes = 0;         // __ctru_heap_size
  uint32_t linear_heap_bytes = 0;  // __ctru_linear_heap_size
  uint32_t linear_free = 0;        // linearSpaceFree()
  uint32_t vram_free = 0;          // vramSpaceFree()
  bool launched_via_3dslink = false;
  bool packs_dir_present = false;  // sdmc:/3ds/pif3ds/packs
};

// Enables the New 3DS 804 MHz clock + L2 cache when available. Safe on Old 3DS.
// Returns true if the console is a New 3DS (the call is a no-op otherwise).
bool enable_new3ds_speedup();

SystemInfo query_system_info(bool speedup_requested);

}  // namespace pif::platform
