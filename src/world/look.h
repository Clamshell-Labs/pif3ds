#pragma once
#include <cstdint>

namespace pif::world {

// What the player looks like (050_Outfits): ids are symbol hashes of the
// OutfitIds.rb strings, dyes are degrees around the colour wheel.
struct Look {
  uint32_t clothes = 0, hat = 0, hat2 = 0, hair = 0;  // hats: 0 = none
  uint8_t hair_version = 3, skin = 0;                 // skin: 0 = the game's default picture
  int16_t clothes_dye = 0, hat_dye = 0, hat2_dye = 0, hair_dye = 0;

  bool operator==(const Look& o) const {
    return clothes == o.clothes && hat == o.hat && hat2 == o.hat2 && hair == o.hair && hair_version == o.hair_version &&
           skin == o.skin && clothes_dye == o.clothes_dye && hat_dye == o.hat_dye && hat2_dye == o.hat2_dye &&
           hair_dye == o.hair_dye;
  }
  bool operator!=(const Look& o) const { return !(*this == o); }
};

}  // namespace pif::world
