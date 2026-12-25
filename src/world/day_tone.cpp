#include "world/day_tone.h"

namespace pif::world {

namespace {
struct Hour {
  int8_t r, g, b, gray;
};
// PBDayNight::HourlyTones, from midnight.
constexpr Hour kHours[24] = {
    {-70, -90, 15, 55},   {-70, -90, 15, 55},   {-70, -90, 15, 55},   {-70, -90, 15, 55},   {-60, -70, -5, 50},
    {-40, -50, -35, 50},  {-40, -50, -35, 50},  {-40, -50, -35, 50},  {-40, -50, -35, 50},  {-20, -25, -15, 20},
    {0, 0, 0, 0},         {0, 0, 0, 0},         {0, 0, 0, 0},         {0, 0, 0, 0},         {0, 0, 0, 0},
    {0, 0, 0, 0},         {0, 0, 0, 0},         {0, 0, 0, 0},         {-5, -30, -20, 0},    {-15, -60, -10, 20},
    {-15, -60, -10, 20},  {-40, -75, 5, 40},    {-70, -90, 15, 55},   {-70, -90, 15, 55}};
constexpr Hour kDarkness = {-80, -100, 5, 55};
}  // namespace

DayTone day_tone(int minute, bool darkness) {
  minute = (minute % 1440 + 1440) % 1440;
  const Hour& a = darkness ? kDarkness : kHours[minute / 60];
  const Hour& b = darkness ? kDarkness : kHours[(minute / 60 + 1) % 24];
  const float t = static_cast<float>(minute % 60) / 60;
  auto mix = [t](int from, int to) { return static_cast<float>(from) + static_cast<float>(to - from) * t; };
  return {mix(a.r, b.r), mix(a.g, b.g), mix(a.b, b.b), mix(a.gray, b.gray)};
}

}  // namespace pif::world
