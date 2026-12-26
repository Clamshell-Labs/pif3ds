// Goldenrod City: the "Guess That Fusion" quiz of the Radio Tower (FusionQuiz,
// GuessPokemonQuiz.rb) and the Wonder Trade (Wondertrade.rb).
#include <cctype>
#include <cstdio>
#include <cstring>

#include "core/symbol.h"
#include "mon/fusion.h"
#include "world/world.h"

namespace pif::world {

namespace {
constexpr int kVarRadioPoints = 266, kVarQuizBest = 267, kVarQuizGames = 268, kVarQuizTotal = 269;
constexpr int kVarPremiumTrades = 111, kVarStandardTrades = 248, kSwitchBeatLeague = 12;
const char* const kYesNo[2] = {"Yes", "No"};

int stat_total(const mon::Species& s) {
  int sum = 0;
  for (int v : s.base) sum += v;
  return sum;
}

// Letters and digits only, lower case: "Mr. Mime" typed as "mr mime" counts.
void plain(const char* s, char* out, size_t cap) {
  size_t n = 0;
  for (; s && *s && n + 1 < cap; ++s) {
    const unsigned char c = static_cast<unsigned char>(*s);
    if (c < 128 && std::isalnum(c)) out[n++] = static_cast<char>(std::tolower(c));
  }
  out[n] = 0;
}
}  // namespace

// ---------------------------------------------------------------------------
// Trades

bool World::start_trade(Interpreter& in, int slot, uint32_t species, int level, int ability, const char* nickname,
                        const char* trainer, Value* ret) {
  // pbStartTrade and the events' own edits after it (level, ability). The app
  // shows the trade once it is done.
  GameState& gs = *gs_;
  mon::Pokemon p;
  mon::Species s;
  if (slot < 0 || slot >= gs.party.count || !species || game_pending_) return true;
  mon::Pokemon& mine = gs.party.mons[slot];
  if (!mon::create_pokemon(*mons_, species, mine.level, gs.mon_rng.next(), gs.mon_rng, &p)) return true;
  if (ability >= 0) p.ability_index = static_cast<uint8_t>(ability);
  if (level > 0) p.level = static_cast<uint8_t>(level);
  mon::compose_id(*mons_, species, &s);
  p.ability = mon::ability_for_index(s, p.ability_index, p.personal_id);
  p.exp = mons_->min_exp(s.growth, p.level);
  mon::calc_stats(*mons_, s, &p);
  p.hp = p.stats[mon::kHp];
  gs.stamp_obtained(&p, in.map_id());
  p.memo.method = mon::Memo::Traded;
  std::snprintf(p.nickname, sizeof p.nickname, "%s", nickname);
  if (mine.item) gs.add_item(mons_->item_hash(mine.item), 1);
  game_req_ = GameRequest{};
  game_req_.kind = GameRequest::Kind::Trade;
  game_req_.slot = slot;
  game_req_.sent = mine;
  std::snprintf(game_req_.trader, sizeof game_req_.trader, "%s", trainer);
  game_pending_ = true;
  game_taken_ = false;
  game_owner_ = &in;
  mine = p;
  gs.set_dex_seen(species);
  gs.set_dex_owned(species);
  gs.touch();
  *ret = Value::of_bool(true);
  in.await_message(Interpreter::Await::Fixed, 1);
  return false;
}

// pbWonderTrade for the Pokémon in variable 1: anything whose base stats are
// at most 200 below its own, and barely above them. A premium trade only
// brings fusions someone drew. The other trainer is the sprite's artist.
bool World::wonder_trade(Interpreter& in, bool premium, Value* ret) {
  GameState& gs = *gs_;
  *ret = Value::of_bool(false);
  const int slot = gs.variable(1);
  mon::Species s;
  if (!mons_ || slot < 0 || slot >= gs.party.count) return true;
  const mon::Pokemon mine = gs.party.mons[slot];
  if (!mon::compose(*mons_, mine.body, mine.head, &s)) return true;
  const int own = stat_total(s), nb = mons_->nb_pokemon();
  const int luck = gs.mon_rng.below(5) + 1;
  static const uint32_t kNever[] = {symbol_hash("ARCEUS"), symbol_hash("MEW"),  symbol_hash("CELEBI"),
                                    symbol_hash("LUGIA"),  symbol_hash("HOOH"), symbol_hash("MEWTWO")};
  uint16_t body = 0, head = 0;
  const auto parts = [&](uint32_t id, uint16_t* b, uint16_t* h) {
    if (mon::split_fusion_id(id, nb, b, h)) return;
    *b = static_cast<uint16_t>(id);
    *h = 0;
  };
  uint32_t found = 0;
  for (int tries = 0, bonus = 0; tries < 20000 && !found; ++tries) {
    const uint32_t id = static_cast<uint32_t>(gs.mon_rng.below(nb * nb + nb)) + 1;
    if (!mon::compose_id(*mons_, id, &s)) continue;  // a part the packs don't have
    bonus += 5;
    const int total = stat_total(s);
    if (total > own + bonus - (premium ? 0 : 50) || total < own - 200) continue;
    parts(id, &body, &head);
    bool never = false;
    for (uint32_t h : kNever) {
      const uint16_t dex = mons_->species_by_hash(h);
      never |= dex != 0 && (dex == body || dex == head);
    }
    if (never) continue;
    if (premium && head && sprite_facts_ && !sprite_facts_->drawn(body, head)) continue;
    if ((is_legendary(body) || is_legendary(head)) && !gs.switch_on(kSwitchBeatLeague) && !(premium && gs.mon_rng.below(100) < luck)) continue;
    found = id;
  }
  if (!found) return true;
  gs.set_variable(premium ? kVarPremiumTrades : kVarStandardTrades,
                  gs.variable(premium ? kVarPremiumTrades : kVarStandardTrades) - 1);
  parts(found, &body, &head);
  static const char* const kTrainers[] = {"Alex", "Robin", "Sam", "Charlie", "Kim", "Jamie", "Casey", "Morgan"};
  const char* artist = sprite_facts_ ? sprite_facts_->artist(body, head) : nullptr;
  char trainer[48];
  std::snprintf(trainer, sizeof trainer, "%s", artist && artist[0] ? artist : kTrainers[gs.mon_rng.below(8)]);
  // One level lower above level 25, so that trading on doesn't pay.
  return start_trade(in, slot, found, mine.level > 25 ? mine.level - 1 : 0, -1, "", trainer, ret);
}

// ---------------------------------------------------------------------------
// The quiz. Its lines are queued and shown one after the other; when the queue
// is empty, quiz_step goes on with the round.

bool World::quiz_start(Interpreter& in, bool advanced, int rounds) {
  if (quiz_.on || !mons_) return true;
  quiz_ = Quiz{};
  quiz_.on = true;
  quiz_.owner = &in;
  quiz_.advanced = advanced;
  quiz_.rounds = rounds > 0 ? rounds : 1;
  gs_->set_variable(kVarQuizGames, gs_->variable(kVarQuizGames) + 1);
  in.await_message(Interpreter::Await::Fixed, 0);
  quiz_step();
  return !quiz_.on;
}

void World::quiz_say(const char* text, bool reveal) {
  Quiz& q = quiz_;
  if (q.queued >= Quiz::kQueue) return;
  std::snprintf(q.queue[q.queued], sizeof q.queue[0], "%s", text);
  q.reveal[q.queued++] = reveal;
}

void World::quiz_pick() {
  Quiz& q = quiz_;
  mon::Rng& rng = gs_->mon_rng;
  const int nb = mons_->nb_pokemon();
  mon::BaseSpecies s;
  for (int tries = 0; tries < 50000; ++tries) {
    q.body = static_cast<uint16_t>(rng.below(nb) + 1);
    q.head = static_cast<uint16_t>(rng.below(nb) + 1);
    if (!mons_->species(q.body, &s) || !mons_->species(q.head, &s)) continue;
    if (!sprite_facts_ || sprite_facts_->drawn(q.body, q.head)) break;
  }
  // Three wrong answers per question. The game takes them from the same egg
  // group, which the packs don't have: here they share a type.
  for (int part = 0; part < 2; ++part) {
    uint16_t* o = q.options[part];
    o[0] = part ? q.head : q.body;
    mon::BaseSpecies real;
    if (!mons_->species(o[0], &real)) return;
    int n = 1;
    for (int tries = 0; tries < 4000 && n < 4; ++tries) {
      const uint16_t id = static_cast<uint16_t>(rng.below(nb) + 1);
      bool ok = mons_->species(id, &s);
      for (int i = 0; i < n; ++i) ok &= o[i] != id;
      const bool alike = s.type1 == real.type1 || s.type1 == real.type2 || s.type2 == real.type1 || s.type2 == real.type2;
      if (ok && (alike || tries > 2000)) o[n++] = id;
    }
  }
}

void World::quiz_ask() {
  Quiz& q = quiz_;
  const int part = q.question & 1;
  const char* prompt = part ? "Which Pok\xC3\xA9mon is this fusion's head?" : "Which Pok\xC3\xA9mon is this fusion's body?";
  q.step = Quiz::Step::Answer;
  if (q.advanced) {  // the game's list of every Pokémon: the name is typed here
    text_req_ = TextRequest{};
    std::snprintf(text_req_.prompt, sizeof text_req_.prompt, "%s", prompt);
    text_req_.min_len = 1;
    text_req_.max_len = 14;
    text_pending_ = true;
    text_number_ = text_taken_ = false;
    text_owner_ = nullptr;
    return;
  }
  for (int i = 0; i < 4; ++i) q.order[i] = i;
  for (int i = 3; i > 0; --i) {
    const int j = static_cast<int>(gs_->mon_rng.below(i + 1));
    const int t = q.order[i];
    q.order[i] = q.order[j];
    q.order[j] = t;
  }
  const char* ptr[4];
  mon::BaseSpecies s;
  for (int i = 0; i < 4; ++i) ptr[i] = mons_->species(q.options[part][q.order[i]], &s) ? s.name : "???";
  show_message(prompt, true);
  show_choices(ptr, 4, -1);
}

void World::quiz_typed(const char* text) {
  Quiz& q = quiz_;
  char want[32], got[32];
  plain(text, got, sizeof got);
  mon::BaseSpecies s;
  bool known = false;
  for (int id = 1; id <= mons_->nb_pokemon() && !known; ++id) {
    if (!mons_->species(static_cast<uint16_t>(id), &s)) continue;
    plain(s.name, want, sizeof want);
    known = std::strcmp(want, got) == 0;
  }
  if (!known) {
    quiz_say("There's no Pok\xC3\xA9mon called that.");
    q.step = Quiz::Step::Ask;
    return quiz_step();
  }
  q.correct = mons_->species(q.question & 1 ? q.head : q.body, &s);
  plain(s.name, want, sizeof want);
  q.correct = q.correct && std::strcmp(want, got) == 0;
  q.step = Quiz::Step::Confirm;
  show_message("Is this your final answer?", true);
  show_choices(kYesNo, 2, 1);
}

// new_question after the answer: the points, the streak and the host's lines.
void World::quiz_answer(bool right) {
  Quiz& q = quiz_;
  static const int kPoints[2][4] = {{300, 400, 100, 100}, {500, 600, 200, 200}};
  char text[200];
  // The value was fixed when the question was asked: before this answer.
  double points = kPoints[q.advanced][q.question] * (1.0 + 0.1 * (q.round - 1));
  if (q.streak > 0) points += points * (q.streak - 1) * 0.15;
  const int worth = static_cast<int>(points + 1e-6);
  const bool again = q.question < 2;  // other_chance_later
  if (right) q.score += worth;
  if (!again) {
    mon::BaseSpecies s;
    quiz_say("And the correct answer was...");
    std::snprintf(text, sizeof text, "%s!", mons_->species(q.question & 1 ? q.head : q.body, &s) ? s.name : "???");
    quiz_say(text);
  }
  if (right) {
    ++q.streak;
    quiz_say("\\se[itemlevel]That's a correct answer!");
    std::snprintf(text, sizeof text, "You're awarded %d points for your answer. Your current score is %d.", worth, q.score);
    quiz_say(text);
  } else {
    q.streak = 0;
    quiz_say("\\se[buzzer]Unfortunately, that was a wrong answer.");
    if (again) quiz_say("But you'll get another chance at it!");
  }
  if (again) q.right[q.question] = right;
}

void World::quiz_step() {
  Quiz& q = quiz_;
  using S = Quiz::Step;
  char text[200];
  for (;;) {
    if (q.said < q.queued) {
      if (q.reveal[q.said]) q.hidden = false;
      show_message(q.queue[q.said++], false);
      return;
    }
    q.said = q.queued = 0;
    switch (q.step) {
      case S::Round:
        ++q.round;
        q.shown = false;
        if (q.round == q.rounds) quiz_say("Get ready! Here comes the final round!");
        else if (q.round == 1) quiz_say("Get ready! Here comes the first round!");
        else {
          std::snprintf(text, sizeof text, "Get ready! Here comes round %d!", q.round);
          quiz_say(text);
        }
        quiz_pick();
        q.question = 0;
        q.step = S::Ask;
        break;
      case S::Ask:
        q.shown = true;
        if (q.question < 2) q.hidden = true;
        quiz_ask();
        return;
      case S::Next:
        if (q.question == 0) {
          quiz_say("Next question!");
          q.question = 1;
          q.step = S::Ask;
        } else if (q.question == 1 && q.right[0] && q.right[1]) {
          const int bonus = q.advanced ? 100 : 50;
          // The game announces these points but forgets to add them.
          q.score += bonus;
          std::snprintf(text, sizeof text, "\\se[Applause]Wow! A perfect round! You get %d more points!", bonus);
          quiz_say(text);
          quiz_say("Let's see what this Pok\xC3\xA9mon looked like...");
          mon::Species s;
          std::snprintf(text, sizeof text, "It's... \\C[1]%s\\C[0]!", mon::compose(*mons_, q.body, q.head, &s) ? s.name : "???");
          quiz_say(text, true);
          q.step = S::RoundOver;
        } else if (q.question == 1) {
          quiz_say("Okay, now's your chance to make up for the points you missed!", true);
          q.question = q.right[0] ? 3 : 2;
          q.step = S::Ask;
        } else if (q.question == 2 && !q.right[1]) {
          quiz_say("Next question!");
          q.question = 3;
          q.step = S::Ask;
        } else {
          q.step = S::RoundOver;
        }
        break;
      case S::RoundOver: {  // current_streak_dialog, then on to the next round
        if (q.streak > 0 && q.streak % 4 == 0) {
          const int extra = q.streak / 4 * (q.advanced ? 100 : 25);
          std::snprintf(text, sizeof text, "That's %d correct answers in a row. You're %s!", q.streak,
                        q.streak >= 8 ? "on a roll" : "doing great");
          quiz_say(text);
          std::snprintf(text, sizeof text, "Here's %d extra points for maintaining a streak!", extra);
          quiz_say(text);
          q.score += extra;
        }
        if (q.round < q.rounds) {
          std::snprintf(text, sizeof text, "That's it for round %d. You've cumulated %d points so far.", q.round, q.score);
          quiz_say(text);
          q.step = S::MoveOn;
        } else {
          std::snprintf(text, sizeof text, "This concludes our quiz! You've cumulated %d points in total.", q.score);
          quiz_say(text);
          quiz_say("Thanks for playing!");
          q.step = S::Done;
        }
        break;
      }
      case S::MoveOn:
        q.shown = false;
        show_message("Are you ready to move on to the next round?", true);
        show_choices(kYesNo, 2, 1);
        return;
      case S::Quit:
        std::snprintf(text, sizeof text,
                      "You still have %d rounds to go. You'll only keep your points if you finish all %d rounds. Do you "
                      "really want to quit now?",
                      q.rounds - q.round, q.rounds);
        show_message(text, true);
        show_choices(kYesNo, 2, 1);
        return;
      case S::Done: {
        // The event's own lines after the quiz: the points, and whether the
        // player gave up (variable 3).
        const int score = q.gave_up ? 0 : q.score;
        Interpreter* owner = q.owner;
        if (q.score > gs_->variable(kVarQuizBest)) gs_->set_variable(kVarQuizBest, q.score);
        gs_->set_variable(kVarQuizTotal, gs_->variable(kVarQuizTotal) + score);
        gs_->set_variable(kVarRadioPoints, gs_->variable(kVarRadioPoints) + score);
        gs_->set_variable(1, score);
        gs_->set_variable(3, q.gave_up ? 1 : 0);
        quiz_ = Quiz{};
        if (owner) owner->message_closed(0);
        return;
      }
      default: return;  // waiting for an answer
    }
  }
}

// The message on screen has closed: `choice` answers a question.
void World::quiz_next(int choice) {
  Quiz& q = quiz_;
  using S = Quiz::Step;
  if (q.said >= q.queued) {  // it wasn't one of the queued lines
    switch (q.step) {
      case S::Answer:
        q.correct = choice >= 0 && choice < 4 && q.order[choice] == 0;
        q.step = S::Confirm;
        show_message("Is this your final answer?", true);
        show_choices(kYesNo, 2, 1);
        return;
      case S::Confirm:
        if (choice == 0) {
          quiz_answer(q.correct);
          q.step = S::Next;
        } else {
          q.step = S::Ask;
        }
        break;
      case S::MoveOn: q.step = choice == 0 ? S::Round : S::Quit; break;
      case S::Quit:
        // The game quits whatever the answer is; "No" goes on here.
        q.gave_up = choice == 0;
        q.step = choice == 0 ? S::Done : S::Round;
        break;
      default: break;
    }
  }
  quiz_step();
}

}  // namespace pif::world
