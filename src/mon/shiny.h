#pragma once
#include <cstdint>

#include "mon/breeding.h"
#include "mon/pokemon.h"
#include "mon/sprite_pack.h"

// Shiny colours (052_AddOns/FusionSprites.rb, ShinyColorOffsets.rb): the game
// has no shiny drawings. It turns the colours of the normal one around the
// colour wheel, by an angle that depends on the species and, for a fusion, on
// which halves were shiny. The packs need nothing for it.
namespace pif::mon {

// How far to turn, in degrees as Bitmap#hue_change takes them; 0 = not shiny.
// shiny: Pokemon::shiny. head == 0: the unfused species `body`.
int shiny_hue(uint16_t body, uint16_t head, uint8_t shiny, int nb_pokemon);

// Bitmap#hue_change on the palette.
void turn_hue(IndexedSprite* s, int degrees);

// For ui::SpriteSource, next to art_body and the others: an egg gives nothing away.
inline uint8_t art_shiny(const Pokemon& p) { return p.egg() ? 0 : p.shiny; }

}  // namespace pif::mon
