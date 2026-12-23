#include "world/pictures.h"

#include <algorithm>
#include <cmath>

namespace pif::world {

EventPicture* Pictures::find(int number) {
  for (EventPicture& p : pics_)
    if (p.number && p.number == number) return &p;
  return nullptr;
}

void Pictures::show(int number, uint32_t name, const Place& at) {
  if (number <= 0 || number > 255) return;
  EventPicture* p = find(number);
  if (!p) {
    p = &pics_.back();
    if (p->number) return;
  }
  *p = EventPicture{};
  p->number = static_cast<uint8_t>(number);
  p->name = name;
  move(number, at, 0);
  std::sort(pics_.begin(), pics_.end(),
            [](const EventPicture& a, const EventPicture& b) { return (a.number ? a.number : 256) < (b.number ? b.number : 256); });
}

void Pictures::move(int number, const Place& to, int frames) {
  EventPicture* p = find(number);
  if (!p) return;
  p->centred = to.centred;
  p->to_x = static_cast<float>(to.x);
  p->to_y = static_cast<float>(to.y);
  p->to_zoom_x = static_cast<float>(to.zoom_x);
  p->to_zoom_y = static_cast<float>(to.zoom_y);
  p->to_opacity = static_cast<float>(to.opacity);
  p->frames = frames;
  if (frames > 0) return;
  p->x = p->to_x;
  p->y = p->to_y;
  p->zoom_x = p->to_zoom_x;
  p->zoom_y = p->to_zoom_y;
  p->opacity = p->to_opacity;
}

void Pictures::rotate(int number, int speed) {
  if (EventPicture* p = find(number)) p->spin = static_cast<int16_t>(speed);
}

int Pictures::pulse(int number, int zoom, int opacity, int most) {
  EventPicture* p = find(number);
  if (!p) return 0;
  Place at{p->centred, static_cast<int>(p->x), static_cast<int>(p->y), static_cast<int>(p->zoom_x) + zoom,
           static_cast<int>(p->zoom_y) + zoom, static_cast<int>(p->opacity)};
  if (at.opacity < most) at.opacity += opacity;
  move(number, at, 0);
  return at.zoom_x;
}

void Pictures::erase(int number) {
  EventPicture* p = find(number);
  if (!p) return;
  std::move(p + 1, pics_.data() + kMax, p);
  pics_.back() = EventPicture{};
}

void Pictures::update() {
  for (EventPicture& p : pics_) {
    if (!p.number) return;
    if (p.frames > 0) {  // Game_Picture#update: 1/d of the way each frame
      const float d = static_cast<float>(p.frames);
      auto step = [d](float& v, float to) { v = (v * (d - 1) + to) / d; };
      step(p.x, p.to_x);
      step(p.y, p.to_y);
      step(p.zoom_x, p.to_zoom_x);
      step(p.zoom_y, p.to_zoom_y);
      step(p.opacity, p.to_opacity);
      --p.frames;
    }
    // Half the speed in degrees, 40 times a second.
    if (p.spin) p.angle = std::fmod(p.angle + static_cast<float>(p.spin) / 3 + 360, 360.0f);
  }
}

}  // namespace pif::world
