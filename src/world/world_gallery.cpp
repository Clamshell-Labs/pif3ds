// Goldenrod's art gallery (SpriteCreditsUtils.rb): each day one sprite artist
// with six of their sprites, and on the upper floor how complete each species is.
#include <cctype>
#include <cctype>
#include <cstdio>
#include <cstring>

#include "core/bytes.h"
#include "core/symbol.h"
#include "mon/fusion.h"
#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kVarArtist = 259, kVarPicked = 263, kVarPickedName = 264;

// Lower case, letters and digits only; other scripts stay as they are.
void plain(const char* s, char* out, size_t cap) {
  size_t n = 0;
  for (; *s && n + 1 < cap; ++s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c >= 128 || std::isalnum(c)) out[n++] = static_cast<char>(c < 128 ? std::tolower(c) : c);
  }
  out[n] = 0;
}

void contributors(const char* title, const GalleryData::Top& top, char* out, size_t cap) {
  int n = std::snprintf(out, cap, "%s top contributors:", title);
  for (int i = 0; i < GalleryData::kTop && top.name[i] && n > 0 && static_cast<size_t>(n) < cap; ++i)
    n += std::snprintf(out + n, cap - n, "<br>\\C[1]%s\\C[0] (%d sprites)", top.name[i], top.sprites[i]);
}
}  // namespace

void GalleryData::load(const PackRecord& r) {
  *this = GalleryData{};
  if (!r || r.size < 12) return;
  const int a = rd16(r.data), s = rd16(r.data + 2), f = rd16(r.data + 4);
  if (12u + 16u * a + 40u * s + 56u * f > r.size) return;
  rec_ = r;
  artists_ = a;
  species_ = s;
  flags_ = f;
  drawn_ = static_cast<int>(rd32(r.data + 8));
}

const char* GalleryData::text(uint32_t off) const {
  return off && off < rec_.size ? reinterpret_cast<const char*>(rec_.data + off) : "";
}

void GalleryData::top(const uint8_t* p, Top* out) const {
  for (int i = 0; i < kTop; ++i) {
    const uint32_t off = rd32(p + 4 * i);
    out->name[i] = off ? text(off) : nullptr;
    out->sprites[i] = rd16(p + 4 * kTop + 2 * i);
  }
}

bool GalleryData::artist(int i, Artist* out) const {
  if (i < 0 || i >= artists_) return false;
  const uint8_t* p = rec_.data + 12 + 16 * i;
  *out = {text(rd32(p)), text(rd32(p + 4)), rd16(p + 8), rd16(p + 10), rd16(p + 12)};
  return true;
}

bool GalleryData::species(int id, Species* out) const {
  if (id < 1 || id > species_) return false;
  const uint8_t* p = rec_.data + 12 + 16 * artists_ + 40 * (id - 1);
  out->name = text(rd32(p));
  out->sprites = rd16(p + 4);
  top(p + 8, &out->top);
  return true;
}

bool GalleryData::flag(int i, Flag* out) const {
  if (i < 0 || i >= flags_) return false;
  const uint8_t* p = rec_.data + 12 + 16 * artists_ + 40 * species_ + 56 * i;
  out->name = text(rd32(p));
  out->count = 0;
  for (int k = 0; k < kLine; ++k)
    if ((out->line[k] = rd16(p + 4 + 2 * k))) out->count = k + 1;
  top(p + 4 + 2 * kLine, &out->top);
  return true;
}

int GalleryData::find_artist(const char* name) const {
  Artist a;
  for (int i = 0; name && artist(i, &a); ++i)
    if (std::strcmp(a.name, name) == 0) return i;
  return -1;
}

// The card with this Pokémon's flag: "Team Pikachu Flag".
uint32_t World::flag_card(const char* species) const {
  // The card is named after the species' id, so "Ho-Oh" is "Hooh" there.
  auto same = [](const char* a, const char* b) {
    for (;; ++a, ++b) {
      while (*a && !std::isalnum(static_cast<unsigned char>(*a))) ++a;
      while (*b && !std::isalnum(static_cast<unsigned char>(*b))) ++b;
      if (std::tolower(static_cast<unsigned char>(*a)) != std::tolower(static_cast<unsigned char>(*b))) return false;
      if (!*a) return true;
    }
  };
  char name[64];
  std::snprintf(name, sizeof name, "Team %s Flag", species);
  CardData::Card c;
  for (int i = 0; scripts_ && scripts_->cards().get(i, &c); ++i)
    if (c.needs == CardData::kGallery && same(c.name, name)) return c.key;
  return 0;
}

bool World::gallery_call(Interpreter& in, Native id, const Value* a, int argc, Value* ret) {
  GameState& gs = *gs_;
  GameState::Gallery& g = gs.gallery;
  static const GalleryData kNone;
  const GalleryData& data = scripts_ ? scripts_->gallery() : kNone;
  auto num = [&](int i) { return i < argc && a[i].kind == Value::Int ? a[i].i : -1; };
  auto str = [&](int i) { return i < argc && a[i].kind == Value::Str ? a[i].s : ""; };
  auto say = [&](const char* text) {
    show_message(text, false);
    msg_owner_ = &in;
    in.await_message(Interpreter::Await::Fixed, 0);
    return false;
  };
  auto art_name = [&](int i) {
    static char name[64];
    mon::Species s;
    const bool ok = i >= 0 && i < GameState::Gallery::kFrames && g.art[i][0] && mons_ && mon::compose(*mons_, g.art[i][0], g.art[i][1], &s);
    std::snprintf(name, sizeof name, "%s", ok ? s.name : "");
    return name;
  };
  GalleryData::Artist who;
  const bool known = data.artist(data.find_artist(gs.variable_str(kVarArtist)), &who);
  const float all = data.species_count() * 2.0f;
  char text[512];
  switch (id) {
    case Native::GalleryNew: {  // generateArtGallery; 1: with the artist the player asked for
      const char* asked = num(0) == 1 ? gs.variable_str(kVarPicked) : nullptr;
      const char* name = nullptr;
      if (sprite_facts_ && asked) name = sprite_facts_->exhibit(asked, gs.mon_rng.next(), GameState::Gallery::kFrames, g.art);
      if (sprite_facts_ && !name) name = sprite_facts_->exhibit(nullptr, gs.mon_rng.next(), GameState::Gallery::kFrames, g.art);
      if (name) gs.set_variable_str(kVarArtist, name);
      // select_daily_team_flags: four different ones.
      const int n = data.flags() < 255 ? data.flags() : 255;
      for (int i = 0; i < GameState::Gallery::kFlags && n >= GameState::Gallery::kFlags;) {
        g.flags[i] = static_cast<uint8_t>(gs.mon_rng.below(static_cast<uint32_t>(n)));
        bool twice = false;
        for (int j = 0; j < i; ++j) twice |= g.flags[j] == g.flags[i];
        i += !twice;
      }
      gs.touch();
      return true;
    }
    case Native::GalleryInfo: {
      const char* what = str(0);
      if (*what == 't') *ret = Value::of_int(known ? who.sprites : GameState::Gallery::kFrames);
      else if (*what == 'i') *ret = Value::of_str(known ? who.favourite : art_name(0));
      else if (*what == 'f') *ret = Value::of_str(art_name(5));
      else if (*what == 'p' && std::strcmp(what, "picked") == 0) *ret = Value::of_int(gs.variable_str(kVarPicked) != nullptr);
      else if (*what == 'p') *ret = Value::of_int(known ? (who.favourite_sprites * 100 + who.sprites - 1) / who.sprites : 100);
      else {  // doesCurrentExhibitionFeaturePokemon
        bool hangs = false;
        for (const auto& s : g.art) hangs |= known && (s[0] == who.favourite_id || s[1] == who.favourite_id);
        *ret = Value::of_int(hangs);
      }
      return true;
    }
    case Native::GalleryFrame: {
      const int i = num(0);
      if (!*art_name(i)) return say("The frame is empty...");
      const char* by = gs.variable_str(kVarArtist);
      std::snprintf(text, sizeof text, "\"%s\"\\nBy %s", art_name(i), by ? by : "???");
      say(text);
      art_body_ = g.art[i][0];
      art_head_ = g.art[i][1];
      art_serial_ = msg_.serial;
      art_texts_ = 1;
      return false;
    }
    case Native::GalleryPick: {  // select_spriter: typed, as the list has thousands of names
      char want[64], have[64];
      plain(str(0), want, sizeof want);
      int found = -1, rank = 0;
      GalleryData::Artist x;
      for (int i = 0; *want && data.artist(i, &x); ++i) {  // most sprites first
        plain(x.name, have, sizeof have);
        const char* at = std::strstr(have, want);
        const int r = !at ? 0 : std::strcmp(have, want) == 0 ? 3 : at == have ? 2 : 1;
        if (r <= rank) continue;
        uint16_t art[GameState::Gallery::kFrames][2];
        if (!sprite_facts_ || !sprite_facts_->exhibit(x.name, 1, GameState::Gallery::kFrames, art)) continue;
        found = i;
        rank = r;
        if (r == 3) break;
      }
      if (data.artist(found, &x)) {
        gs.set_variable_str(kVarPicked, x.name);
        gs.set_variable_str(kVarPickedName, x.name);
      } else if (*want) {
        return say("Nobody by that name has enough artworks for an exhibition.");
      }
      return true;
    }
    case Native::GalleryArtist: {  // get_top_artists: name, or how many sprites
      int rank = num(0);
      *ret = num(1) == 1 ? Value::of_int(0) : Value::of_str("???");
      for (int i = 0; data.artist(i, &who); ++i) {
        if (std::strcmp(who.name, "Game Freak") == 0 || std::strcmp(who.name, "Anonymous") == 0 || rank-- > 0) continue;
        *ret = num(1) == 1 ? Value::of_int(who.sprites) : Value::of_str(who.name);
        break;
      }
      return true;
    }
    case Native::GalleryBattle: {  // three of the six, at the level of the player's best
      static const char* const kLines[] = {
          "Oh... I lost...", "I did my best!", "You're too strong!", "You win!", "What a fight!", "That was fun!",
          "Ohh, that's too bad", "I should've sprited some stronger Pok\xC3\xA9mon!", "So much for that!",
          "Should've seen that coming!", "I can't believe it!", "What a surprise!"};
      const char* name = gs.variable_str(kVarArtist);
      if (!name || !*art_name(0)) return true;
      BattleRequest r;
      r.kind = BattleRequest::Kind::Trainer;
      r.trainer_type = symbol_hash("PAINTER");
      std::snprintf(r.trainer_name, sizeof r.trainer_name, "%s", name);
      std::snprintf(r.end_speech, sizeof r.end_speech, "%s", kLines[symbol_hash(name) % 12]);
      r.force_level = highest_level();
      int left = 3;
      for (int i = 0; i < GameState::Gallery::kFrames && left > 0; ++i) {
        if (static_cast<int>(gs.mon_rng.below(static_cast<uint32_t>(GameState::Gallery::kFrames - i))) >= left) continue;
        const uint32_t body = g.art[i][0], head = g.art[i][1];
        r.custom[r.custom_count++] = head ? body * static_cast<uint32_t>(mons_->nb_pokemon()) + head : body;
        --left;
      }
      return request_battle(in, r, ret);
    }
    case Native::GalleryFlag: {  // displayTeamFlag, message by message; 4 = the banner
      const int frame = num(0), step = num(1);
      constexpr int kFlagPicture = 10, kFramePicture = 9, kSale = 14;
      GalleryData::Flag shown;
      uint32_t card = 0;
      if (frame == GameState::Gallery::kFlags) card = symbol_hash("Trainer Card/backgrounds/500000");
      else if (frame >= 0 && frame < GameState::Gallery::kFlags && data.flag(g.flags[frame], &shown)) card = flag_card(shown.name);
      if (step == 0) {
        Pictures::Place at;
        at.x = 150, at.y = 50, at.zoom_x = at.zoom_y = 50;
        gs.pictures.show(kFramePicture, symbol_hash("teamFlagFrame"), at);
        if (card) gs.pictures.show(kFlagPicture, card, at);
      } else if (step == kSale) {
        gs.pictures.erase(kFlagPicture);
        gs.pictures.erase(kFramePicture);
        const int price = frame == GameState::Gallery::kFlags ? 10000 : 5000;
        return !card || gs.has_card(card) || gs.money < price || sell_cards(in, price, card);
      }
      if (frame == GameState::Gallery::kFlags) {
        if (step == 0) return say("\"Half-million Milestone Banner\"");
        if (step == 1)
          return say("A banner honoring the 500,000 members of the community who have come together to inspire countless others.");
        const float n = static_cast<float>(data.species_count());
        std::snprintf(text, sizeof text, "All Pok\xC3\xA9mon completion: \\C[1]%.2f%%", n > 0 ? data.drawn() * 100.0f / (n * n + n) : 0.0f);
        return say(text);
      }
      GalleryData::Flag f;
      if (frame < 0 || frame > GameState::Gallery::kFlags || !data.flag(g.flags[frame], &f)) return true;
      GalleryData::Species s;
      if (step == 0) {
        std::snprintf(text, sizeof text, "\"Team %s Flag\"", f.name);
      } else if (step == 1) {
        std::snprintf(text, sizeof text,
                      "This flag stands as a tribute to the artists who have devoted their talents to portraying "
                      "\\C[1]%s\\C[0]%s in all its forms.", f.name, f.count > 1 ? " and its evolution line" : "");
      } else if (step < 2 + GalleryData::kLine) {
        if (f.count < 2 || step - 2 >= f.count || !data.species(f.line[step - 2], &s)) return true;
        std::snprintf(text, sizeof text, "%s completion: \\C[1]%.2f%%\\C[0]", s.name, s.sprites * 100.0f / all);
      } else if (step == 2 + GalleryData::kLine) {
        int sum = 0;
        for (int i = 0; i < f.count; ++i)
          if (data.species(f.line[i], &s)) sum += s.sprites;
        std::snprintf(text, sizeof text, "Team %s overall completion: \\C[3]%.2f%%\\C[0]", f.name, sum * 100.0f / (all * f.count));
      } else {
        char team[64];
        std::snprintf(team, sizeof team, "Team %s", f.name);
        contributors(team, f.top, text, sizeof text);
      }
      return say(text);
    }
    case Native::GalleryStats: {  // display_specific_pokemon_statistics: a typed name, then who drew it
      GalleryData::Species s;
      if (argc > 0 && a[0].kind == Value::Str) {
        char want[64], have[64];
        plain(a[0].s, want, sizeof want);
        stats_species_ = 0;
        if (!*want) return true;
        for (int i = 1; data.species(i, &s) && !stats_species_; ++i) {
          plain(s.name, have, sizeof have);
          if (std::strcmp(have, want) == 0) stats_species_ = i;
        }
        if (!stats_species_) return say("There's no Pok\xC3\xA9mon by that name.");
        data.species(stats_species_, &s);
        std::snprintf(text, sizeof text, "%s completion: \\C[1]%.2f%%\\C[0]", s.name, s.sprites * 100.0f / all);
        return say(text);
      }
      if (!data.species(stats_species_, &s)) return true;
      contributors(s.name, s.top, text, sizeof text);
      return say(text);
    }
    default: return true;
  }
}

}  // namespace pif::world
