#include "world/options.h"

namespace pif::world {

namespace {
constexpr uint8_t kMagic[4] = {'P', 'I', 'F', 'O'};
// 1 had no volumes, 2 no last slot (they read as the defaults). 3 and 4
// numbered the code-drawn UI styles, removed in D-071: those files get Fusion Lab.
// 6 added the battle effects.
constexpr uint8_t kVersion = 6;
constexpr uint8_t kUiStyles = 4;  // Fusion Lab + the three planned styles (ui::kThemeStyles <= this)
}  // namespace

// "PIFO", version, 8 option bytes.
size_t Options::encode(uint8_t* out, size_t cap) const {
  if (cap < kBytes) return 0;
  for (int i = 0; i < 4; ++i) out[i] = kMagic[i];
  out[4] = kVersion;
  out[5] = ui_style;
  out[6] = text_speed;
  out[7] = run_style;
  out[8] = show_perf;
  out[9] = music_volume;
  out[10] = se_volume;
  out[11] = last_slot;
  out[12] = battle_effects;
  return kBytes;
}

bool Options::decode(const uint8_t* in, size_t n) {
  if (n < kLeastBytes) return false;
  for (int i = 0; i < 4; ++i)
    if (in[i] != kMagic[i]) return false;
  if (in[4] < 1 || in[4] > kVersion) return false;
  Options o;
  // Before version 5 every style but Fusion Lab was a code-drawn one (2026-12-21).
  o.ui_style = in[4] >= 5 && in[5] < kUiStyles ? in[5] : 0;
  o.text_speed = in[6] < kTextSpeeds ? in[6] : static_cast<uint8_t>(kTextFast);
  o.run_style = in[7] ? 1 : 0;
  o.show_perf = in[8] ? 1 : 0;
  if (in[4] >= 2) {
    o.music_volume = in[9] <= kMaxVolume ? in[9] : static_cast<uint8_t>(kMaxVolume);
    o.se_volume = in[10] <= kMaxVolume ? in[10] : static_cast<uint8_t>(kMaxVolume);
  }
  if (in[4] >= 3) o.last_slot = in[11] < 8 ? in[11] : 0;
  if (in[4] >= 6 && n >= kBytes) o.battle_effects = in[12] ? 1 : 0;
  *this = o;
  return true;
}

}  // namespace pif::world
