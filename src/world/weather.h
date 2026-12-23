#pragma once
#include <cstdint>

namespace pif::world {

// GameData::Weather, by id_number (what maps, events and roaming Pokémon use).
enum class Weather : uint8_t { None, Rain, Storm, Snow, Blizzard, Sandstorm, HeavyRain, Sunny, Fog, Wind, StrongWinds };
constexpr int kWeatherCount = 11;

// data.pak WTHR, in the exporters' order.
enum class WeatherArt : uint8_t {
  Rain1, Rain2, Rain3, RainSplash, Storm1, Storm2, Storm3, StormSplash, Hail1, Hail2, Hail3,
  Sand1, Sand2, Sand3, Sand4, SandTile, Wind1, Wind2, Wind3, Leaf1, Leaf2, Count
};

// The particles, tone and flashes of the weather on the top screen
// (001_Overworld_Weather.rb), at half the game's scale. Pure simulation: the
// app draws what it lists.
class WeatherFx {
 public:
  static constexpr int kW = 400, kH = 240, kMaxParticles = 120;
  struct Particle {
    float x = 0, y = 0;  // on the map, relative to where the camera was at the start
    float life = 0;      // seconds
    uint8_t opacity = 0;
    WeatherArt art = WeatherArt::Rain1;
    bool on = false;
  };

  // One frame. art_w/h: the pictures' sizes, by WeatherArt.
  void update(Weather type, int power, int cam_x, int cam_y, const uint16_t* art_w, const uint16_t* art_h);

  const Particle& particle(int i) const { return particles_[i]; }
  // The sandstorm's tile over everything: its top left corner, on the map.
  bool tile(float* x, float* y, uint8_t* opacity) const;
  void tone(int* r, int* g, int* b) const;
  uint8_t flash() const;  // white, over the screen (a storm's lightning)

 private:
  int rand(int n);
  void reset(int i, const uint16_t* art_w, const uint16_t* art_h);

  Particle particles_[kMaxParticles];
  Weather type_ = Weather::None;
  int max_ = 0;
  int cam_x_ = 0, cam_y_ = 0;
  float tile_x_ = 0, tile_y_ = 0;
  float strength_ = 0;  // 0..1: the tone and the tile fade in and out
  Weather tone_type_ = Weather::None;
  int tone_max_ = 0;
  int until_flash_ = 0, flash_ = 0, flash_len_ = 0;  // frames
  uint32_t rng_ = 0x9E3779B9u;
};

}  // namespace pif::world
