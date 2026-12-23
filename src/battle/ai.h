#pragma once
#include "battle/battle.h"

// PokeBattle_AI (011_Battle/004_AI): how the opponent picks its moves and
// when it switches. Wild Pokémon pick a random usable move; trainers score
// every move by its effect and rough damage, scaled by their skill level
// (Trainer::skill, the trainer type's skill_level). Random numbers are drawn
// in upstream's order so the golden test can replay it (D-043).
namespace pif::battle {

// PBTrainerAI
constexpr int kSkillMinimum = 1;
constexpr int kSkillMedium = 16;  // IF 6.9 (6.4: 32)
constexpr int kSkillHigh = 32;    // IF 6.9 (6.4: 48)
constexpr int kSkillBest = 100;

class TrainerAi : public Ai {
 public:
  void choose_command(Battle& battle, int idx) override;   // pbDefaultChooseEnemyCommand
  int choose_new_enemy(Battle& battle, int idx) override;  // pbDefaultChooseNewEnemy

  // pbGetMoveScore, for tests.
  static int move_score(Battle& battle, Move& m, Battler& user, Battler& target, int skill);
};

}  // namespace pif::battle
