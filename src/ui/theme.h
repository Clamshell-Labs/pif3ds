#pragma once
#include <cstdint>

// Colour tokens and metrics for the bottom-screen UI (docs/TOUCH_UI.md 7.6).
// Colours are 0xRRGGBBAA.
namespace pif::ui {

struct Theme {
  uint32_t bg = 0x10121AFF;
  uint32_t panel = 0x1E2233FF;
  uint32_t panel_hi = 0x2C3350FF;
  uint32_t pressed = 0x3C4670FF;
  uint32_t edge = 0x3A4160FF;
  uint32_t text = 0xF0F0F0FF;
  uint32_t dim = 0x9098B0FF;
  uint32_t accent = 0xFFC840FF;
  uint32_t primary = 0x3E7BFAFF;
  uint32_t danger = 0xE0504AFF;
  uint32_t ok = 0x5BC05BFF;
  uint32_t up = 0xF08A7AFF;    // nature-raised stat
  uint32_t down = 0x7AA8F0FF;  // nature-lowered stat
  int radius = 4, focus_w = 2, header = 24, footer = 32;
  int border = 0;  // > 0: buttons get an outline in `edge` (the boxed classic look)
  int pixel = 0;   // 1: the pixel-art kit (ui::px) and the Power Green font draw the UI (D-062)
};

// The current UI style (Options > UI style, D-057, D-062). Style 0, Fusion
// Lab, is 1x pixel art built by ui::px; the others are colour and frame sets
// drawn in code, after the menus of the classic games.
const Theme& theme();

// Menu sounds (D-058): the app plays the cursor SE when the D-pad moves the
// focus and the decision SE when a button activates.
enum class UiSound : uint8_t { Cursor, Decision };
using SoundHook = void (*)(UiSound, void* user);
void set_sound_hook(SoundHook fn, void* user);
void play_ui_sound(UiSound s);
// A sound of the game by its file name: a sound effect, or a jingle (ME).
using NamedSoundHook = void (*)(const char* name, bool jingle, void* user);
void set_named_sound_hook(NamedSoundHook fn, void* user);
void play_named_sound(const char* name, bool jingle = false);
// Fusion Lab only (D-062, D-071): the code-drawn styles were removed; the
// option stays for Johto Touch, Kanto Classic and Unova Sleek.
constexpr int kThemeStyles = 1;
void set_theme_style(int style);  // out of range = 0
int theme_style();
const char* theme_style_name(int style);
// Colour chip for a type, by its symbol hash (falls back to grey).
uint32_t type_colour(uint32_t type_hash);

}  // namespace pif::ui
