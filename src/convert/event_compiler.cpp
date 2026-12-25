#include "convert/event_compiler.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "convert/game.h"

namespace pif::convert {

namespace {
constexpr int kRouteJump = 14, kRouteWait = 15, kRouteSwitchOn = 27, kRouteSwitchOff = 28, kRouteSpeed = 29,
              kRouteFreq = 30, kRouteGraphic = 41, kRouteOpacity = 42;
constexpr int kRouteFlagRepeat = 1, kRouteFlagSkippable = 2;

bool is_ignored(int64_t code) {
  static const int kIgnored[] = {104, 108, 408, 221, 222, 234, 251, 133};
  return std::find(std::begin(kIgnored), std::end(kIgnored), code) != std::end(kIgnored);
}

int native_index(const char* name) {
  static const char* const kNames[] = {
#define PIF_CNATIVE(n, lo, hi) n,
#include "convert/natives_table.inc"
#undef PIF_CNATIVE
  };
  for (size_t i = 0; i < sizeof kNames / sizeof *kNames; ++i)
    if (std::strcmp(kNames[i], name) == 0) return static_cast<int>(i);
  return -1;
}

// playAnimation(Settings::SLEEP_ANIMATION_ID, @event.x, @event.y) in a move
// route: the animation, or 0.
int route_animation(const std::string& script) {
  if (script.find("playAnimation(") == std::string::npos && script.find("addUserAnimation(") == std::string::npos) return 0;
  if (script.find("SLEEP_ANIMATION_ID") != std::string::npos) return 26;
  return script.find("PUDDLE_ANIMATION_ID") != std::string::npos ? 31 : 0;
}

int64_t rounded(double v) { return std::fabs(v) < 1e9 ? static_cast<int64_t>(std::round(v)) : 0; }  // 0 for NaN too

int abcd(const std::string& s) {
  const size_t p = std::string("ABCD").find(s);
  return s.empty() || p == std::string::npos ? 0 : static_cast<int>(p);
}
}  // namespace

int EventCompiler::label_for(const std::string& name) {
  for (const auto& l : labels_)
    if (l.first == name) return l.second;
  labels_.push_back({name, a_->label()});
  return labels_.back().second;
}

void EventCompiler::route_graphics(const Marshal& m, const MNode& route, std::vector<std::string>* out) {
  for (int k : m.ivar(route, "list").items) {
    const MNode& mc = m.at(k);
    if (to_i(m.ivar(mc, "code")) != 41) continue;
    const std::string name = to_s(m, m.item(m.ivar(mc, "parameters"), 0));
    if (!name.empty()) out->push_back(name);
  }
}

bool EventCompiler::compile(const MNode& list, const MNode* route, std::vector<uint8_t>* blob, int* route_addr,
                            std::string* error) {
  Assembler asm_(audio_);
  a_ = &asm_;
  routes_.clear();
  labels_.clear();
  placed_labels_.clear();
  compile_list(list);
  a_->op(Op::End);
  for (const auto& l : labels_)
    if (!placed_labels_[l.first]) a_->place(l.second);  // missing labels jump to the end
  if (!labels_.empty()) a_->op(Op::End);
  *route_addr = -1;
  if (route) {
    *route_addr = a_->pos(a_->here());
    emit_route_body(*route);
  }
  for (const auto& r : routes_) {
    a_->place(r.first);
    emit_route_body(*r.second);
  }
  const bool ok = a_->finish(blob, error);
  a_ = nullptr;
  return ok;
}

bool EventCompiler::compile_expression(const std::string& src, std::vector<uint8_t>* blob) {
  Assembler asm_(audio_);
  ScriptCompiler sc(asm_, constant_);
  if (!sc.expression(src)) return false;
  asm_.op(Op::End);
  std::string err;
  return asm_.finish(blob, &err);
}

int EventCompiler::find_ctrl(std::vector<Ctrl>& ctrl, char kind, int64_t indent, bool any_indent) const {
  for (int i = static_cast<int>(ctrl.size()) - 1; i >= 0; --i)
    if (ctrl[static_cast<size_t>(i)].kind == kind && (any_indent || ctrl[static_cast<size_t>(i)].indent == indent)) return i;
  return -1;
}

void EventCompiler::compile_list(const MNode& list) {
  std::vector<Ctrl> ctrl;
  Assembler& a = *a_;
  const size_t n = list.items.size();
  for (size_t i = 0; i < n; ++i) {
    const MNode& cmd = m_.at(list.items[i]);
    const int64_t code = to_i(iv(cmd, "code"));
    const int64_t indent = to_i(iv(cmd, "indent"));
    const MNode& p = iv(cmd, "parameters");
    if (code != 0 && code != 401 && code != 655 && code != 408 && code != 509) ++cov_.commands;
    switch (code) {
      case 0: break;
      case 101: i = text(list, i); break;
      case 102: {
        const MNode& choices = param(p, 0);
        a.op(Op::Choices).u8(static_cast<int64_t>(choices.items.size())).u8(to_i(param(p, 1)));
        for (int t : choices.items) a.str(to_s(m_, m_.at(t)));
        ctrl.push_back({'c', indent, -1, a.label(), false});
        break;
      }
      case 402:
      case 403: {
        const int ci = find_ctrl(ctrl, 'c', indent);
        if (ci < 0) break;
        Ctrl& c = ctrl[static_cast<size_t>(ci)];
        if (c.a >= 0) {
          a.jump(Op::Jmp, c.b);
          a.place(c.a);
        }
        const int nxt = a.label();
        a.op(Op::Dup);
        a.push_int(code == 402 ? to_i(param(p, 0)) : 4);
        a.op(Op::Eq);
        a.jump(Op::Jf, nxt);
        c.a = nxt;
        break;
      }
      case 404: {
        const int ci = find_ctrl(ctrl, 'c', indent);
        if (ci < 0) break;
        const Ctrl c = ctrl[static_cast<size_t>(ci)];
        ctrl.erase(ctrl.begin() + ci);
        if (c.a >= 0) a.place(c.a);
        a.place(c.b);
        a.op(Op::Pop);
        break;
      }
      case 103:
        native_call("__input_number", {to_i(param(p, 1))});
        a.op(Op::SetVar).u16(to_i(param(p, 0)));
        break;
      case 111: {
        const int skip = a.label();
        condition(p);
        a.jump(Op::Jf, skip);
        ctrl.push_back({'i', indent, skip, a.label(), false});
        break;
      }
      case 411: {
        const int ci = find_ctrl(ctrl, 'i', indent);
        if (ci < 0) break;
        Ctrl& c = ctrl[static_cast<size_t>(ci)];
        a.jump(Op::Jmp, c.b);
        a.place(c.a);
        c.has_else = true;
        break;
      }
      case 412: {
        const int ci = find_ctrl(ctrl, 'i', indent);
        if (ci < 0) break;
        const Ctrl c = ctrl[static_cast<size_t>(ci)];
        ctrl.erase(ctrl.begin() + ci);
        if (!c.has_else) a.place(c.a);
        a.place(c.b);
        break;
      }
      case 112: {
        const int top = a.here();
        ctrl.push_back({'l', indent, top, a.label(), false});
        break;
      }
      case 413: {
        const int ci = find_ctrl(ctrl, 'l', indent);
        if (ci < 0) break;
        const Ctrl c = ctrl[static_cast<size_t>(ci)];
        ctrl.erase(ctrl.begin() + ci);
        a.jump(Op::Jmp, c.a);
        a.place(c.b);
        break;
      }
      case 113: {
        const int ci = find_ctrl(ctrl, 'l', 0, true);
        if (ci >= 0) a.jump(Op::Jmp, ctrl[static_cast<size_t>(ci)].b);
        break;
      }
      case 115: a.op(Op::End); break;
      case 116: a.op(Op::Erase); break;
      case 117: a.op(Op::CallCommon).u16(to_i(param(p, 0))); break;
      case 118: {
        const std::string name = to_s(m_, param(p, 0));
        const int l = label_for(name);
        if (!placed_labels_[name]) a.place(l);
        placed_labels_[name] = true;
        break;
      }
      case 119: a.jump(Op::Jmp, label_for(to_s(m_, param(p, 0)))); break;
      case 121:
        a.op(Op::Switches).u16(to_i(param(p, 0))).u16(to_i(param(p, 1))).u8(to_i(param(p, 2)) == 0 ? 1 : 0);
        break;
      case 122: control_variables(p); break;
      case 123:
        a.op(Op::SelfSw).u8(abcd(to_s(m_, param(p, 0)))).u8(to_i(param(p, 1)) == 0 ? 1 : 0);
        break;
      case 124: native_call("__control_timer", {to_i(param(p, 0)), to_i(param(p, 1))}); break;
      case 125: {
        if (to_i(param(p, 1)) == 0) a.push_int(to_i(param(p, 2)));
        else a.op(Op::GetVar).u16(to_i(param(p, 2)));
        if (to_i(param(p, 0)) == 1) a.op(Op::Neg);
        native_call("__add_money", {}, 1);
        a.op(Op::Pop);
        break;
      }
      case 201: {
        if (to_i(param(p, 0)) == 0) {
          a.push_int(to_i(param(p, 1)));
          a.push_int(to_i(param(p, 2)));
          a.push_int(to_i(param(p, 3)));
        } else {
          a.op(Op::GetVar).u16(to_i(param(p, 1)));
          a.op(Op::GetVar).u16(to_i(param(p, 2)));
          a.op(Op::GetVar).u16(to_i(param(p, 3)));
        }
        a.op(Op::Transfer).u8(to_i(param(p, 4))).u8(to_i(param(p, 5)) == 0 ? 1 : 0);
        break;
      }
      case 202: {
        const int64_t mode = to_i(param(p, 1));
        if (mode == 0) {
          a.push_int(to_i(param(p, 2)));
          a.push_int(to_i(param(p, 3)));
        } else if (mode == 1) {
          a.op(Op::GetVar).u16(to_i(param(p, 2)));
          a.op(Op::GetVar).u16(to_i(param(p, 3)));
        } else {
          a.push_int(to_i(param(p, 2)));
          a.push_int(0);
        }
        a.op(Op::SetEventPos).u16(to_i(param(p, 0))).u8(mode == 2 ? 2 : 0).u8(to_i(param(p, 4)));
        break;
      }
      case 106: a.op(Op::Wait).u16(clamp(to_i(param(p, 0)) * 3, 0, 0xFFFF)); break;
      case 208: a.op(Op::Transparent).u8(to_i(param(p, 0)) == 0 ? 1 : 0); break;
      case 209: {
        const int label = a.label();
        routes_.push_back({label, &param(p, 1)});
        a.op(Op::MoveRoute).u16(to_i(param(p, 0)));
        a.addr(label);
        break;
      }
      case 210: a.op(Op::WaitMove); break;
      case 223: {
        const MNode& t = param(p, 0);
        double rgba[4] = {0, 0, 0, 0};
        if (t.type == MType::UserData && t.s.size() >= 32) std::memcpy(rgba, t.s.data(), 32);  // E4 (LE hosts)
        a.op(Op::Tone);
        for (double v : rgba) a.u16(rounded(v));
        a.u16(clamp(to_i(param(p, 1)) * 3, 0, 0xFFFF));
        break;
      }
      case 204: {  // Change Map Settings; 2 = the battle background, which the maps' own data decides
        const int64_t kind = to_i(param(p, 0));
        const std::string name = to_s(m_, param(p, 1));
        if (kind == 0) {
          a.op(Op::Panorama).str(name.empty() ? "" : "Panoramas/" + name).u16(to_i(param(p, 2)));
        } else if (kind == 1) {
          a.op(Op::Fog).str(name.empty() ? "" : "Fogs/" + name);
          a.u8(clamp(to_i(param(p, 3)), 0, 255)).u8(to_i(param(p, 4))).u16(to_i(param(p, 5)));
          a.u16(to_i(param(p, 6))).u16(to_i(param(p, 7)));
        }
        break;
      }
      case 205: {
        const MNode& t = param(p, 0);
        double rgba[4] = {0, 0, 0, 0};
        if (t.type == MType::UserData && t.s.size() >= 32) std::memcpy(rgba, t.s.data(), 32);
        a.op(Op::FogTone);
        for (int k = 0; k < 3; ++k) a.u16(rounded(rgba[k]));
        a.u16(clamp(to_i(param(p, 1)) * 3, 0, 0xFFFF));
        break;
      }
      case 203: a.op(Op::Scroll).u8(to_i(param(p, 0))).u16(to_i(param(p, 1))).u8(to_i(param(p, 2))); break;
      case 224: {
        const MNode& t = param(p, 0);
        double rgba[4] = {0, 0, 0, 0};
        if (t.type == MType::UserData && t.s.size() >= 32) std::memcpy(rgba, t.s.data(), 32);  // E4 (LE hosts)
        a.op(Op::Flash);
        for (double v : rgba) a.u8(clamp(rounded(v), 0, 255));
        a.u16(clamp(to_i(param(p, 1)) * 3, 0, 0xFFFF));
        break;
      }
      case 225:
        a.op(Op::Shake).u8(to_i(param(p, 0))).u8(to_i(param(p, 1))).u16(clamp(to_i(param(p, 2)) * 3, 0, 0xFFFF));
        break;
      case 207: a.op(Op::Animation).u16(to_i(param(p, 0))).u8(to_i(param(p, 1))); break;
      case 206: a.op(Op::FogFade).u8(clamp(to_i(param(p, 0)), 0, 255)).u16(clamp(to_i(param(p, 1)) * 3, 0, 0xFFFF)); break;
      case 231:
      case 232: {  // blend modes are left out: no picture the port has uses one
        const bool show = code == 231;
        a.op(show ? Op::PicShow : Op::PicMove).u8(to_i(param(p, 0)));
        a.u8((to_i(param(p, 2)) ? world::kPicCentred : 0) | (to_i(param(p, 3)) ? world::kPicVariables : 0));
        for (size_t k = 4; k < 8; ++k) a.u16(to_i(param(p, k)));
        a.u8(clamp(to_i(param(p, 8)), 0, 255));
        if (show) a.str(to_s(m_, param(p, 1)));
        else a.u16(clamp(to_i(param(p, 1)) * 3, 0, 0xFFFF));
        break;
      }
      case 233: a.op(Op::PicRotate).u8(to_i(param(p, 0))).u16(to_i(param(p, 1))); break;
      case 235: a.op(Op::PicErase).u8(to_i(param(p, 0))); break;
      case 236: native_call("setWeather", {to_i(param(p, 0)), to_i(param(p, 1)), to_i(param(p, 2))}); a.op(Op::Pop); break;
      case 352: native_call("pbSaveScreen", {}); a.op(Op::Pop); break;
      case 354: native_call("toTitle", {}); a.op(Op::Pop); break;
      case 314: native_call("pbHealAll", {}); a.op(Op::Pop); break;
      case 241: audio_call("pbBGMPlay", "bgm", param(p, 0), true); break;
      case 245: audio_call("pbBGSPlay", "bgs", param(p, 0), true); break;
      case 249: audio_call("pbMEPlay", "me", param(p, 0), true); break;
      case 250: audio_call("pbSEPlay", "se", param(p, 0), true); break;
      case 132: audio_call("$PokemonGlobal.nextBattleBGM=", "bgm", param(p, 0), false); break;
      case 242: native_call("__bgm_fade", {to_i(param(p, 0))}); a.op(Op::Pop); break;
      case 246: native_call("__bgs_fade", {to_i(param(p, 0))}); a.op(Op::Pop); break;
      case 247: native_call("__bgm_memorize", {}); a.op(Op::Pop); break;
      case 248: native_call("__bgm_restore", {}); a.op(Op::Pop); break;
      case 355: i = script(list, i); break;
      case 655:
      case 401:
      case 509: break;
      default:
        if (!is_ignored(code)) {
          ++cov_.unsupported[std::to_string(code)];
          a.op(Op::Unsupported).u16(code);
        }
    }
  }
  // Unterminated structures (malformed lists): their exits lead here.
  for (const Ctrl& c : ctrl) {
    if (c.a >= 0 && !a.placed(c.a)) a.place(c.a);
    if (c.b >= 0 && !a.placed(c.b)) a.place(c.b);
  }
}

// The Sealed Chamber's walls: pictures of braille behind an empty message. The
// runtime has no event pictures, so the message says what they spell.
static const char* const kBraille[][2] = {
    {"braille_lore1a", "A thousand years ago\nwe had nowhere to live."},
    {"braille_lore1b", "We asked the great titan.\nIt made islands for us."},
    {"braille_lore2a", "Our population grew.\nLand became scarce."},
    {"braille_lore2b", "The exhausted great titan\ncould create no more."},
    {"braille_lore3a", "The great titan told us:\nuse what I gave you."},
    {"braille_lore3b", "Rock, ice and metal fused.\nThree new titans were born."},
    {"braille_lore4a", "With their powers united\nKanto rose from the sea."},
    {"braille_lore4b", "Their labor finished,\nthe titans now rest here."},
    {"braille_rockice", "In line to the statue\nall stones must queue."},
    {"braille_steelrock", "Most precious are the rarest.\nThey must remain untarnished."},
    {"braille_icesteel", "Go from rock bottom\nto the top of the podium."},
};

// 101 + 401 lines, joined the way Interpreter#command_101 does.
size_t EventCompiler::text(const MNode& list, size_t i) {
  const size_t n = list.items.size();
  std::string msg = to_s(m_, param(iv(m_.at(list.items[i]), "parameters"), 0));
  size_t j = i + 1;
  while (j < n && to_i(iv(m_.at(list.items[j]), "code")) == 401) {
    const std::string t = to_s(m_, param(iv(m_.at(list.items[j]), "parameters"), 0));
    if (!t.empty() && (msg.empty() || msg.back() != ' ')) msg += ' ';
    msg += t;
    ++j;
  }
  if (msg.empty() && i > 0 && to_i(iv(m_.at(list.items[i - 1]), "code")) == 231) {
    const std::string picture = to_s(m_, param(iv(m_.at(list.items[i - 1]), "parameters"), 1));
    for (const auto& b : kBraille)
      if (picture == b[0]) msg = b[1];
  }
  size_t k = j;
  while (k < n) {
    const int64_t c = to_i(iv(m_.at(list.items[k]), "code"));
    if (c != 108 && c != 408 && c != 118) break;
    ++k;
  }
  const bool keep = k < n && to_i(iv(m_.at(list.items[k]), "code")) == 102;
  a_->op(Op::Text).str(msg).u8(keep ? world::kTextKeepOpen : 0);
  return j - 1;
}

const std::vector<const char*>& frontier_sheets() {
  static const std::vector<const char*> kSheets = {
#define PIF_BT_CLASS(name, sheet) sheet,
#include "convert/frontier.inc"
#undef PIF_BT_CLASS
  };
  return kSheets;
}

size_t EventCompiler::script(const MNode& list, size_t i) {
  const size_t n = list.items.size();
  std::string src = to_s(m_, param(iv(m_.at(list.items[i]), "parameters"), 0));
  size_t j = i + 1;
  while (j < n && to_i(iv(m_.at(list.items[j]), "code")) == 655) {
    src += "\n" + to_s(m_, param(iv(m_.at(list.items[j]), "parameters"), 0));
    ++j;
  }
  // The next opponent's look: the classes' sheets in this map's atlas.
  if (src.find("pbBattleChallengeGraphic") != std::string::npos && sheet_index_) {
    std::string list_text;
    for (const char* sheet : frontier_sheets()) {
      const auto it = sheet_index_->find(sheet);
      list_text += (list_text.empty() ? "" : ",") + std::to_string(it == sheet_index_->end() ? -1 : it->second);
    }
    src = "bcGraphic(\"" + list_text + "\")";
  }
  const Assembler::Mark mark = a_->mark();
  ScriptCompiler sc(*a_, constant_);
  if (sc.statements(src)) {
    ++cov_.scripts_ok;
  } else {
    a_->rollback(mark);
    ++cov_.scripts_failed;
    a_->op(Op::ScriptUnsupported).str(src);
  }
  return j - 1;
}

void EventCompiler::condition(const MNode& p) {
  Assembler& a = *a_;
  switch (to_i(param(p, 0))) {
    case 0:
      a.op(Op::GetSw).u16(to_i(param(p, 1)));
      if (to_i(param(p, 2)) == 1) a.op(Op::Not);
      break;
    case 1: {
      a.op(Op::GetVar).u16(to_i(param(p, 1)));
      if (to_i(param(p, 2)) == 0) a.push_int(to_i(param(p, 3)));
      else a.op(Op::GetVar).u16(to_i(param(p, 3)));
      static const Op kCmp[] = {Op::Eq, Op::Ge, Op::Le, Op::Gt, Op::Lt, Op::Ne};
      const int64_t k = to_i(param(p, 4));
      a.op(k >= 0 && k < 6 ? kCmp[k] : Op::Eq);
      break;
    }
    case 2:
      a.op(Op::GetSelf).u8(abcd(to_s(m_, param(p, 1))));
      if (to_i(param(p, 2)) == 1) a.op(Op::Not);
      break;
    case 6:
      a.op(Op::GetChar).u16(to_i(param(p, 1))).u8(2);
      a.push_int(to_i(param(p, 2)));
      a.op(Op::Eq);
      break;
    case 7:
      native_call("$Trainer.money", {});
      a.push_int(to_i(param(p, 1)));
      a.op(to_i(param(p, 2)) == 0 ? Op::Ge : Op::Le);
      break;
    case 3: native_call("__timer_test", {to_i(param(p, 1)), to_i(param(p, 2))}); break;
    case 11: native_call("Input.press?", {to_i(param(p, 1))}); break;
    case 12: {
      const std::string src = to_s(m_, param(p, 1));
      const Assembler::Mark mark = a.mark();
      ScriptCompiler sc(a, constant_);
      if (sc.expression(src)) {
        ++cov_.scripts_ok;
      } else {
        a.rollback(mark);
        ++cov_.scripts_failed;
        a.op(Op::ScriptUnsupported).str(src);
        a.op(Op::PushBool).u8(0);  // untranslated conditions are false
      }
      break;
    }
    default:
      ++cov_.unsupported["111/" + std::to_string(to_i(param(p, 0)))];
      a.op(Op::PushBool).u8(0);
  }
}

void EventCompiler::control_variables(const MNode& p) {
  Assembler& a = *a_;
  switch (to_i(param(p, 3))) {
    case 0: a.push_int(to_i(param(p, 4))); break;
    case 1: a.op(Op::GetVar).u16(to_i(param(p, 4))); break;
    case 2:
      a.push_int(to_i(param(p, 4)));
      a.push_int(to_i(param(p, 5)) - to_i(param(p, 4)) + 1);
      native_call("rand", {}, 1);
      a.op(Op::Add);
      break;
    case 6: a.op(Op::GetChar).u16(to_i(param(p, 4))).u8(to_i(param(p, 5))); break;
    case 7:
      switch (to_i(param(p, 4))) {
        case 0: a.op(Op::GetChar).u16(-1).u8(6); break;
        case 1: native_call("$Trainer.pokemon_party.length", {}); break;
        case 2: native_call("$Trainer.money", {}); break;
        default:
          ++cov_.unsupported["122/7"];
          a.push_int(0);
      }
      break;
    default:
      ++cov_.unsupported["122/" + std::to_string(to_i(param(p, 3)))];
      a.push_int(0);
  }
  a.op(Op::VarOp).u16(to_i(param(p, 0))).u16(to_i(param(p, 1))).u8(to_i(param(p, 2)));
}

void EventCompiler::native_call(const char* name, const std::vector<int64_t>& args, int argc) {
  for (int64_t v : args) a_->push_int(v);
  a_->op(Op::Call).u16(native_index(name)).u8(argc >= 0 ? argc : static_cast<int>(args.size()));
}

void EventCompiler::audio_call(const char* native, const char* cat, const MNode& file, bool with_volume) {
  if (file.type == MType::Nil) return;
  const std::string name = to_s(m_, iv(file, "name"));
  if (name.empty() && std::strcmp(native, "pbBGMPlay") != 0) return;
  if (audio_) audio_->note(cat, name);
  a_->op(Op::PushStr).str(name);
  if (with_volume) {
    const MNode& vol = iv(file, "volume");
    const MNode& pitch = iv(file, "pitch");
    a_->push_int(truthy(vol) ? to_i(vol) : 100);
    a_->push_int(truthy(pitch) ? to_i(pitch) : 100);
  }
  a_->op(Op::Call).u16(native_index(native)).u8(with_volume ? 3 : 1);
  a_->op(Op::Pop);
}

void EventCompiler::emit_route_body(const MNode& route) {
  Assembler& a = *a_;
  int flags = 0;
  if (truthy(iv(route, "repeat"))) flags |= kRouteFlagRepeat;
  if (truthy(iv(route, "skippable"))) flags |= kRouteFlagSkippable;
  a.u8(flags);
  for (int k : iv(route, "list").items) {
    const MNode& mc = m_.at(k);
    const int64_t code = to_i(iv(mc, "code"));
    const MNode& p = iv(mc, "parameters");
    if (code == 0) break;
    if (code == kRouteJump) {
      a.u8(code).u8(clamp(to_i(param(p, 0)), -128, 127)).u8(clamp(to_i(param(p, 1)), -128, 127));
    } else if (code == kRouteWait) {
      a.u8(code).u16(clamp(to_i(param(p, 0)) * 3, 0, 0xFFFF));
    } else if (code == kRouteSwitchOn || code == kRouteSwitchOff) {
      a.u8(code).u16(to_i(param(p, 0)));
    } else if (code == kRouteSpeed || code == kRouteFreq) {
      a.u8(code).u8(clamp(to_i(param(p, 0)), 1, 6));
    } else if (code == kRouteGraphic) {
      const std::string name = to_s(m_, param(p, 0));
      int64_t sheet = Assembler::kNoSheet;
      if (!name.empty()) {
        if (sheet_index_) {
          auto it = sheet_index_->find(name);
          if (it != sheet_index_->end()) sheet = it->second;
        } else {
          ++cov_.unsupported["route graphic in common event"];
        }
      }
      a.u8(code).u16(sheet).u8(to_i(param(p, 2))).u8(to_i(param(p, 3)));
    } else if (code == kRouteOpacity) {
      a.u8(code).u8(clamp(to_i(param(p, 0)), 0, 255));
    } else if (code >= 1 && code <= 40) {
      a.u8(code);
    } else if (const int anim = code == 45 ? route_animation(to_s(m_, param(p, 0))) : 0) {
      a.u8(code).u8(anim);
    } else if (code == 43 || code == 44) {
      // blending, SE
    } else {
      ++cov_.unsupported["route " + std::to_string(code)];
    }
  }
  a.u8(0);
}

}  // namespace pif::convert
