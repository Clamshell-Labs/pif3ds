#include <algorithm>
#include <cstdio>

#include "battle/battle.h"
#include "core/symbol.h"

// PokeBattle_SafariZone: the player's Pokémon stay out of it. Each turn is a
// Safari Ball, bait, a rock or running, and the wild Pokémon may flee.
namespace pif::battle {

namespace {
constexpr int kBoxesFullTurn = -1;

// pbEscapeRate
int escape_rate(int catch_rate) {
  if (catch_rate <= 45) return 125;
  if (catch_rate <= 60) return 100;
  if (catch_rate <= 120) return 75;
  if (catch_rate <= 250) return 50;
  return 25;
}
}  // namespace

void Battle::start_safari() {
  Pokemon& foe = party[1][0];
  battlers[1].initialize(&foe, 0);
  if (peer) peer->set_seen(foe.species_id(data->nb_pokemon()));
  scene->start_battle(*this);
  char name[mon::kNicknameBytes + 40];  // the catch empties the foe's slot
  std::snprintf(name, sizeof name, "%s", mon_name(foe));
  displayf("Wild {1} appeared!", name);
  mon::Species s;
  mon::compose(*data, foe.body, foe.head, &s);
  const bool never_flees = foe.shiny || (!foe.fused() && foe.body == data->species_by_hash("VOLCARONA"_h));
  int catch_factor = std::clamp(s.catch_rate * 100 / 1275, 3, 20);
  int escape_factor = std::clamp(escape_rate(s.catch_rate) * 100 / 1275, 2, 20);
  while (decision == 0) {
    int cmd = scene->command_menu(*this, 0, true);
    switch (cmd) {
      case 0:
        if (peer && peer->party_size() >= kMaxParty && peer->storage_full()) {
          display("The boxes are full! You can't catch any more Pokémon!");
          cmd = kBoxesFullTurn;
          break;
        }
        --safari_balls;
        safari_catch_rate = catch_factor * 1275 / 100;
        throw_poke_ball(1, "SAFARIBALL"_h);
        if (caught_count > 0) {
          record_and_store_caught();
          decision = 4;
        }
        break;
      case 1:
        displayf("{1} threw some bait at the {2}!", player_name, name);
        if (random(100) < 90) catch_factor /= 2;  // harder to catch
        escape_factor /= 2;                       // less likely to flee
        break;
      case 2:
        displayf("{1} threw a rock at the {2}!", player_name, name);
        catch_factor *= 2;                         // easier to catch
        if (random(100) < 90) escape_factor *= 2;  // likelier to flee
        break;
      default:
        display("You got away safely!");
        decision = 3;
        break;
    }
    if (cmd == kBoxesFullTurn) continue;
    catch_factor = std::clamp(catch_factor, 3, 20);
    escape_factor = std::clamp(escape_factor, 2, 20);
    if (decision == 0) {
      if (safari_balls <= 0) {
        display("PA: You have no Safari Balls left! Game over!");
        decision = 2;
      } else if (!never_flees && random(100) < 5 * escape_factor) {
        displayf("{1} fled!", name);
        decision = 3;
      } else {
        displayf(cmd == 1 ? "{1} is eating!" : cmd == 2 ? "{1} is angry!" : "{1} is watching carefully!", name);
      }
    }
    ++turn_count;
  }
  scene->end_battle(decision);
}

}  // namespace pif::battle
