#pragma once
#include "world/game_state.h"

namespace pif::screens {

// PokemonStorage#allWallpapers. The first sixteen are there from the start.
constexpr const char* kWallpaperNames[world::GameState::kWallpapers] = {
    "Forest", "City", "Desert", "Savanna", "Crag", "Volcano", "Snow", "Cave",
    "Beach", "Seafloor", "River", "Sky", "Pok\xC3\xA9 Center", "Machine", "Checks", "Simple",
    "Space", "Backyard", "Nostalgic 1", "Torchic", "Trio 1", "PikaPika 1", "Legend 1", "Team Galactic 1",
    "Distortion", "Contest", "Nostalgic 2", "Croagunk", "Trio 2", "PikaPika 2", "Legend 2", "Team Galactic 2",
    "Heart", "Soul", "Big Brother", "Pok\xC3\xA9""athlon", "Trio 3", "Spiky Pika", "Kimono Girl", "Rocket",
    "Noctowl", "Pink Moon", "Entree Forest", "Pok\xC3\xA9 Ball Mayhem", "Discord", "HELLO", "Sky 2", "Ice Fishing",
    "Rafflesia", "Dancing Frog", "Crab", "Flannery", "Norman", "Roxanne", "Tate & Liza", "Wallace",
    "Rotom Dex 1", "Rotom Dex 2", "Happy Hypno", "Fossil Shark", "Camping", "Swimming", "Nostalgic 3", "Graffiti",
    "Ruins", "Marsh", "Galactic", "Sinnoh", "PC", "Ancient Sea", "Cat Playroom", "Softboiled",
    "Electric Mouse", "Sailing", "Forest 2", "Graveyard", "Eon", "Quest", "Pink Stars", "Party Hard",
    "Espurr", "Nostalgic 4", "Dark Forest", "My Bud Skipun",
};
static_assert(kWallpaperNames[world::GameState::kWallpapers - 1] != nullptr);

}  // namespace pif::screens
