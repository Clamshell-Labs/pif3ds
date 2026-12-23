#pragma once
#include <citro2d.h>

#include "app/battler_cache.h"
#include "battle/fx_pack.h"
#include "screens/battle.h"

namespace pif::app {

// Draws battle.pak on the top screen: the battle's background and the
// pictures of its animations, each kept as a texture while it is in use.
class BattleArtLayer : public screens::BattleArt {
 public:
  explicit BattleArtLayer(BattlerCache* battlers) : battlers_(battlers) {}
  ~BattleArtLayer() override;
  bool open(const char* path) { return pack_.open(path); }
  // Picks a battle's background (FxPack::backdrop) and reads it.
  void enter(int map, bool surfing, int terrain, int time);
  void leave() { back_ = base_ = battle::kNoFx; }
  void next_frame();

  const battle::FxPack* pack() const override { return pack_.is_open() ? &pack_ : nullptr; }
  bool backdrop() override;
  bool prepare(const battle::FxAnim& a) override;
  void plane(const battle::FxPlane& p) override;
  void sprite(const battle::FxSprite& s, int handle) override;

 private:
  static constexpr int kSlots = 10;
  struct Slot {
    int id = battle::kNoFx;  // free
    uint32_t used = 0;
    battle::FxPicture pic;
    C3D_Tex tex{};
  };
  Slot* find(int id);
  Slot* get(int id);  // reads it if it isn't there
  void free(Slot& s);
  static Tex3DS_SubTexture part(const Slot& s, int x, int y, int w, int h);

  BattlerCache* battlers_;
  battle::FxPack pack_;
  Slot slots_[kSlots];
  uint32_t clock_ = 3;
  int back_ = battle::kNoFx, base_ = battle::kNoFx, sheet_ = battle::kNoFx;
  std::vector<battle::FxCut> cuts_;
};

}  // namespace pif::app
