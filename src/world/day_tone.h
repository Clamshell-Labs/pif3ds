#pragma once
#include <cstdint>

// The colour of the time of day on outdoor maps (PBDayNight): added to each
// pixel's red, green and blue after greying it by gray / 255.
namespace pif::world {

struct DayTone {
  float r = 0, g = 0, b = 0, gray = 0;
  bool none() const { return r == 0 && g == 0 && b == 0 && gray == 0; }
};

// minute: of the day, 0..1439. darkness: Darkrai's, whatever the time.
DayTone day_tone(int minute, bool darkness);

}  // namespace pif::world
