#pragma once
#include <cstdint>

#include "core/pack.h"

namespace pif::world {

// The Trainer Card's backgrounds (data.pak CARD), in the printer's order.
class CardData {
 public:
  struct Card {
    uint32_t key = 0;   // symbol hash of its picture in PICT; what a save keeps
    uint32_t city = 0;  // only sold there
    uint16_t needs = 0;  // the switch that unlocks it; kGallery = never at the printer
    const char* name = "";
  };
  static constexpr uint16_t kGallery = 0xFFFF;

  void load(const PackRecord& r);
  int count() const { return count_; }
  bool get(int i, Card* out) const;
  const char* name(uint32_t key) const;  // "" = unknown

 private:
  PackRecord rec_;
  int count_ = 0;
};

}  // namespace pif::world
