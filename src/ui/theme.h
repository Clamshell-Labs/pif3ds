#pragma once
#include <cstdint>

// Colour tokens and metrics for the bottom-screen UI (docs/TOUCH_UI.md 7.6).
// Colours are 0xRRGGBBAA.
namespace pif::ui {

enum class Look : uint8_t { FusionLab, JohtoTouch, KantoClassic, UnovaSleek };

struct Theme {
  Look look = Look::FusionLab;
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
  // Pixel styles only. A shadow of 0 is none.
  uint32_t strong = 0;              // text of messages (0: as text)
  uint32_t shadow = 0xD0D0C8FF;     // of text on a panel
  uint32_t panel_lo = 0xD8F0F0FF;   // a panel other panels lie on
  uint32_t divider = 0xD8E4E4FF;    // between the rows of a list
  uint32_t mark = 0x2898A0FF;       // second highlight: names, a scrollbar's thumb
  uint32_t ground_ink = 0xFFFFFFFF, ground_shadow = 0x0E5A60FF;  // text on the ground and the footers
  uint32_t title_ink = 0xFFFFFFFF, title_shadow = 0x3A5668FF;    // beside a top title
  uint32_t plate_ink = 0x484850FF, plate_dim = 0x6A7880FF, plate_shadow = 0;  // on draw_plate()
};

// The current UI style (Options > UI style, D-057, D-062, D-132). All of them
// are 1x pixel art built by ui::px, numbered as in Look.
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
constexpr int kThemeStyles = 4;
void set_theme_style(int style);  // out of range = 0
int theme_style();
const char* theme_style_name(int style);
// Colour chip for a type, by its symbol hash (falls back to grey).
uint32_t type_colour(uint32_t type_hash);

}  // namespace pif::ui
