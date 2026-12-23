#pragma once
#include <cstddef>
#include <cstdint>

// Preferences (Options in the start menu, D-057), after IF's own options
// screen ($PokemonSystem, 052_AddOns/GameOptions.rb) where they apply to the
// console. Stored in their own small file next to the save, so they hold for
// New Game and the title screen too.
namespace pif::world {

struct Options {
  enum TextSpeed : uint8_t { kTextNormal = 0, kTextFast = 1, kTextInstant = 2 };
  uint8_t ui_style = 0;       // ui::set_theme_style
  uint8_t text_speed = kTextFast;  // $PokemonSystem.textspeed default 1 = "Fast" in IF's list
  uint8_t run_style = 0;      // Default Movement: 0 walking, 1 running (B inverts)
  uint8_t show_perf = 0;      // Debug tools: frame times, map id, L/R/SELECT shortcuts
  uint8_t music_volume = 8;   // 0..10 ($PokemonSystem.bgmvolume / 10)
  uint8_t se_volume = 8;      // 0..10 ($PokemonSystem.sevolume / 10)
  uint8_t last_slot = 0;      // the save slot last played (D-061), for Continue
  uint8_t battle_effects = 1;  // "Battle Effects": what moves look like ($PokemonSystem.battlescene)
  static constexpr int kMaxVolume = 10;

  static constexpr int kTextSpeeds = 3;
  // Message text revealed per frame (MessageConfig.pbSettingToTextSpeed:
  // 1 char/frame, 3 chars/frame, instant).
  int reveal_per_frame() const { return text_speed == kTextNormal ? 1 : (text_speed == kTextFast ? 3 : 4096); }

  static constexpr size_t kBytes = 13;
  static constexpr size_t kLeastBytes = 12;  // before version 6
  size_t encode(uint8_t* out, size_t cap) const;
  bool decode(const uint8_t* in, size_t n);  // false (and unchanged) on a bad file
};

}  // namespace pif::world
