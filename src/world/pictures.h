#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// The pictures events show over the map (Game_Picture and the Interpreter's
// picture commands). Positions and sizes are the game's own, on its 512x384
// screen; src/app/picture_layer.cpp puts them on the 3DS's.
namespace pif::world {

struct EventPicture {
  uint8_t number = 0;  // the event's number for it, 0 = free
  bool centred = false;
  uint32_t name = 0;  // symbol hash of the file's name
  float x = 0, y = 0, zoom_x = 100, zoom_y = 100, opacity = 255;
  float angle = 0;  // degrees, counterclockwise
  int16_t spin = 0;
  // Move Picture: where it goes, and the frames left.
  float to_x = 0, to_y = 0, to_zoom_x = 100, to_zoom_y = 100, to_opacity = 255;
  int frames = 0;
};

class Pictures {
 public:
  static constexpr int kMax = 8;

  struct Place {
    bool centred = false;
    int x = 0, y = 0, zoom_x = 100, zoom_y = 100, opacity = 255;
  };
  void show(int number, uint32_t name, const Place& at);
  void move(int number, const Place& to, int frames);
  void rotate(int number, int speed);
  void erase(int number);
  // Changes its size and, below most, its opacity at once. Returns the size.
  int pulse(int number, int zoom, int opacity, int most);
  void clear() { pics_ = {}; }
  void update();  // once a frame

  const EventPicture& at(int i) const { return pics_[static_cast<size_t>(i)]; }  // in drawing order; number 0 ends them

 private:
  EventPicture* find(int number);

  std::array<EventPicture, kMax> pics_{};  // by number, the free ones last
};

}  // namespace pif::world
