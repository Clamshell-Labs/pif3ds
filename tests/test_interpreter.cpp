#include <cstring>
#include <string>
#include <vector>

#include "script_builder.h"
#include "test.h"
#include "world/interpreter.h"
#include "world/text.h"

using namespace pif::world;
using pif::test::ScriptAsm;

namespace {

// Records what the interpreter asks for; natives: pack id 0 = "add" (sum of
// args), 1 = "ask" (waits for a message, returns the choice).
class FakeHost : public ScriptHost {
 public:
  GameState gs;
  std::vector<std::string> messages;
  std::vector<std::string> choices;
  int cancel = -2;
  bool open = false;
  int transfers = 0, tr_map = 0, tr_x = 0, tr_y = 0, tr_dir = 0;
  bool tr_fade = false, in_transfer = false, routes = false;
  std::vector<uint8_t> route;
  std::vector<std::string> unsupported;
  std::vector<uint8_t> common;

  GameState& state() override { return gs; }
  bool switch_value(int id, int, int) override { return gs.switch_on(id); }
  void show_message(const char* text, bool) override {
    messages.emplace_back(text);
    open = true;
  }
  void show_choices(const char* const* items, int n, int c) override {
    for (int i = 0; i < n; ++i) choices.emplace_back(items[i]);
    cancel = c;
    open = true;
  }
  bool message_busy() const override { return open; }
  int32_t character_value(int target, int field, int, int) override { return target * 100 + field; }
  bool set_event_position(int, int, int, int, int, int, int) override { return true; }
  void force_move_route(int, const uint8_t* r, size_t n, int, int) override {
    route.assign(r, r + n);
    routes = true;
  }
  bool any_forced_route() const override { return routes; }
  void erase_event(int, int) override {}
  void set_player_transparent(bool) override {}
  bool request_transfer(int m, int x, int y, int d, bool f) override {
    ++transfers;
    tr_map = m, tr_x = x, tr_y = y, tr_dir = d, tr_fade = f;
    in_transfer = true;
    return true;
  }
  bool transferring() const override { return in_transfer; }
  int current_map() const override { return 1; }
  void start_tone(int, int, int, int, int) override {}
  Pictures* pictures() override { return &pics; }
  Backdrop* backdrop() override { return &back; }
  bool start_scroll(int, int, int) override { return true; }
  void start_flash(int, int, int, int, int) override {}
  void start_shake(int, int, int) override {}
  void show_animation(int target, int id, int, int) override { shown = target * 100 + id; }
  int shown = 0;
  Backdrop back;
  Pictures pics;
  Script common_event(int id) override {
    return id == 3 && !common.empty() ? Script{common.data(), static_cast<uint16_t>(common.size())} : Script{};
  }
  Native native(int pack_id) const override { return static_cast<Native>(pack_id); }
  int32_t random(int32_t) override { return 0; }
  bool call_native(Native id, Interpreter& in, const Value* a, int argc, Value* ret) override {
    if (static_cast<int>(id) == 0) {
      int32_t sum = 0;
      for (int i = 0; i < argc; ++i) sum += a[i].i;
      *ret = Value::of_int(sum);
      return true;
    }
    messages.emplace_back("ask");
    open = true;
    in.await_message(Interpreter::Await::Choice);
    return false;
  }
  void report_unsupported(const char* what, int) override { unsupported.emplace_back(what); }

  void close(Interpreter& in, int choice) {
    open = false;
    in.message_closed(choice);
  }
};

Script as_script(const std::vector<uint8_t>& v) { return Script{v.data(), static_cast<uint16_t>(v.size())}; }

}  // namespace

PIF_TEST(interp_arithmetic_and_ruby_truthiness) {
  FakeHost h;
  ScriptAsm a;
  auto skip = a.label();
  // var1 = (7 / -2) -> -4 (floor); var2 = 7 % -2 -> -1; var3 = 0 is truthy in Ruby.
  a.push(7).push(-2).op(Op::Div).op(Op::SetVar).u16(1);
  a.push(7).push(-2).op(Op::Mod).op(Op::SetVar).u16(2);
  a.push(0).jump(Op::Jf, skip).push(5).op(Op::SetVar).u16(3).place(skip);
  // false && x keeps false; true || x keeps true.
  auto and_end = a.label(), or_end = a.label();
  a.push_bool(false).jump(Op::JfKeep, and_end).push(9).place(and_end).op(Op::SetSw).u16(4);
  a.push_bool(true).jump(Op::JtKeep, or_end).push_bool(false).place(or_end).op(Op::SetSw).u16(5);
  // 1 == true is false in Ruby.
  a.push(1).push_bool(true).op(Op::Eq).op(Op::SetSw).u16(6);
  a.push_str("abc").push_str("abc").op(Op::Eq).op(Op::SetSw).u16(7);
  a.end();
  const auto code = a.finish();
  Interpreter in;
  PIF_EXPECT_EQ(in.start(as_script(code), 1, 2), true);
  in.update(h);
  PIF_EXPECT_EQ(in.running(), false);
  PIF_EXPECT_EQ(h.gs.variable(1), -4);
  PIF_EXPECT_EQ(h.gs.variable(2), -1);
  PIF_EXPECT_EQ(h.gs.variable(3), 5);
  PIF_EXPECT_EQ(h.gs.switch_on(4), false);
  PIF_EXPECT_EQ(h.gs.switch_on(5), true);
  PIF_EXPECT_EQ(h.gs.switch_on(6), false);
  PIF_EXPECT_EQ(h.gs.switch_on(7), true);
}

PIF_TEST(interp_pictures_move_turn_and_go) {
  FakeHost h;
  h.gs.set_variable(16, -288);
  h.gs.set_variable(1, 7);
  auto tail = [](ScriptAsm& a, int x, int y, int zoom, int opacity) { a.u16(x).u16(y).u16(zoom).u16(zoom).u8(opacity); };
  ScriptAsm a;
  a.op(Op::PicShow).u8(3).u8(kPicCentred);
  tail(a, 250, 200, 200, 0);
  a.str("rings");
  a.op(Op::PicShow).u8(1).u8(0);
  tail(a, 10, 20, 100, 255);
  a.str("dark");
  a.op(Op::PicMove).u8(1).u8(kPicVariables);
  tail(a, 16, 1, 50, 55);
  a.u16(4);
  a.op(Op::PicRotate).u8(3).u16(-6);
  a.op(Op::PicErase).u8(9);
  a.end();
  const auto code = a.finish();
  Interpreter in;
  PIF_EXPECT_EQ(in.start(as_script(code), 1, 2), true);
  in.update(h);
  PIF_EXPECT_EQ(in.running(), false);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(0).number), 1);  // drawn in order of number
  PIF_EXPECT_EQ(h.pics.at(0).name, symbol_hash("dark"));
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(1).number), 3);
  PIF_EXPECT_EQ(h.pics.at(1).centred, true);
  for (int i = 0; i < 4; ++i) h.pics.update();
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(0).x), -288);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(0).y), 7);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(0).zoom_x), 50);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(0).opacity), 55);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(1).angle), 352);
  h.pics.erase(1);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(0).number), 3);
  PIF_EXPECT_EQ(static_cast<int>(h.pics.at(1).number), 0);
}

PIF_TEST(interp_map_settings_change_the_backdrop) {
  FakeHost h;
  ScriptAsm a;
  a.op(Op::Panorama);
  a.str("Panoramas/sky").u16(-20);
  a.op(Op::Fog);
  a.str("Fogs/mist").u8(64).u8(2).u16(200).u16(0).u16(-6);
  a.op(Op::FogFade).u8(200).u16(4);
  a.op(Op::FogTone).u16(-90).u16(-90).u16(-90).u16(0);
  a.end();
  const auto code = a.finish();
  Interpreter in;
  PIF_EXPECT_EQ(in.start(as_script(code), 1, 2), true);
  in.update(h);
  PIF_EXPECT_EQ(in.running(), false);
  PIF_EXPECT_EQ(h.back.panorama, symbol_hash("Panoramas/sky"));
  PIF_EXPECT_EQ(static_cast<int>(h.back.hue), -20);
  PIF_EXPECT_EQ(static_cast<int>(h.back.fog.blend), 2);
  for (int i = 0; i < 4; ++i) h.back.update();
  PIF_EXPECT_EQ(static_cast<int>(h.back.fog.opacity + 0.5f), 200);
  PIF_EXPECT_EQ(static_cast<int>(h.back.fog.oy + 0.5f), 2);
  PIF_EXPECT_EQ(static_cast<int>(h.back.tone[1]), -90);
}

PIF_TEST(interp_variable_operations_follow_rpg_maker) {
  FakeHost h;
  h.gs.set_variable(2, 10);
  h.gs.set_variable(3, 99999990);
  ScriptAsm a;
  a.push(3).var_op(1, 2, 1);           // vars 1..2 += 3
  a.push(20).var_op(3, 3, 1);          // clamps at 99,999,999
  a.push(0).var_op(2, 2, 4);           // divide by zero: ignored
  a.push(4).var_op(2, 2, 5);           // 13 % 4 = 1
  a.push_str("Blue").var_op(5, 5, 0);  // string set
  a.end();
  const auto code = a.finish();
  Interpreter in;
  in.start(as_script(code), 1, 2);
  in.update(h);
  PIF_EXPECT_EQ(h.gs.variable(1), 3);
  PIF_EXPECT_EQ(h.gs.variable(2), 1);
  PIF_EXPECT_EQ(h.gs.variable(3), 99999999);
  PIF_EXPECT_EQ(std::string(h.gs.variable_str(5) ? h.gs.variable_str(5) : "") == std::string("Blue"), true);
  h.gs.set_variable(5, 1);
  PIF_EXPECT_EQ(h.gs.variable_str(5) == nullptr, true);
}

PIF_TEST(interp_text_choices_and_branches) {
  FakeHost h;
  ScriptAsm a;
  auto next = a.label(), done = a.label();
  a.text("Pick", true).choices({"A", "B"}, 5);
  a.op(Op::Dup).push(1).op(Op::Eq).jump(Op::Jf, next).switches(8, 9, true).jump(Op::Jmp, done);
  a.place(next).op(Op::Dup).push(4).op(Op::Eq).jump(Op::Jf, done).switches(10, 10, true);
  a.place(done).op(Op::Pop).text("After").end();
  const auto code = a.finish();
  Interpreter in;
  in.start(as_script(code), 1, 2);
  in.update(h);
  PIF_EXPECT_EQ(h.messages.size(), size_t(1));
  PIF_EXPECT_EQ(h.choices.size(), size_t(2));
  PIF_EXPECT_EQ(h.cancel, 4);  // "branch" cancel
  in.update(h);                // still waiting
  PIF_EXPECT_EQ(h.messages.size(), size_t(1));
  h.close(in, 1);
  in.update(h);
  PIF_EXPECT_EQ(h.gs.switch_on(8) && h.gs.switch_on(9), true);
  PIF_EXPECT_EQ(h.gs.switch_on(10), false);
  PIF_EXPECT_EQ(h.messages.back() == std::string("After"), true);
  h.close(in, -1);
  in.update(h);
  PIF_EXPECT_EQ(in.running(), false);
}

PIF_TEST(interp_waits_transfer_routes_and_common_events) {
  FakeHost h;
  ScriptAsm ce;
  ce.switches(30, 30, true).end();
  h.common = ce.finish();
  ScriptAsm a;
  auto route = a.label();
  a.wait(3).op(Op::CallCommon).u16(3).transfer(5, 6, 7, 8, false);
  a.move_route(-1, route).op(Op::WaitMove).switches(31, 31, true).end();
  a.place(route).u8(0).u8(4).u8(15).u16(6).u8(0);  // up, wait 6, end
  const auto code = a.finish();
  Interpreter in;
  in.start(as_script(code), 1, 2);
  for (int i = 0; i < 3; ++i) {
    in.update(h);
    PIF_EXPECT_EQ(h.gs.switch_on(30), false);
  }
  in.update(h);
  PIF_EXPECT_EQ(h.gs.switch_on(30), true);  // common event ran
  PIF_EXPECT_EQ(h.transfers, 1);
  PIF_EXPECT_EQ(h.tr_map * 1000 + h.tr_x * 100 + h.tr_y * 10, 5670);
  PIF_EXPECT_EQ(h.tr_fade, false);
  in.update(h);
  PIF_EXPECT_EQ(h.routes, false);  // waits for the transfer to finish
  h.in_transfer = false;
  in.update(h);
  PIF_EXPECT_EQ(h.route.size(), size_t(6));
  PIF_EXPECT_EQ(h.gs.switch_on(31), false);  // waiting for the route
  h.routes = false;
  in.update(h);
  PIF_EXPECT_EQ(h.gs.switch_on(31), true);
  PIF_EXPECT_EQ(in.running(), false);
}

PIF_TEST(interp_native_calls_and_waiting_natives) {
  FakeHost h;
  ScriptAsm a;
  a.push(2).push(3).call(0, 2).op(Op::SetVar).u16(1);
  a.call(1, 0).op(Op::SetVar).u16(2).end();
  const auto code = a.finish();
  Interpreter in;
  in.start(as_script(code), 1, 2);
  in.update(h);
  PIF_EXPECT_EQ(h.gs.variable(1), 5);
  PIF_EXPECT_EQ(in.running(), true);
  h.close(in, 3);
  in.update(h);
  PIF_EXPECT_EQ(h.gs.variable(2), 3);
  PIF_EXPECT_EQ(in.running(), false);
}

PIF_TEST(interp_copies_script_and_survives_bad_bytecode) {
  FakeHost h;
  std::vector<uint8_t> code = ScriptAsm().switches(1, 1, true).end().finish();
  uint8_t buf[64];
  Interpreter in;
  in.set_buffer(buf, sizeof buf);
  in.start(as_script(code), 1, 2);
  std::fill(code.begin(), code.end(), 0xEE);  // the map that held it is gone
  in.update(h);
  PIF_EXPECT_EQ(h.gs.switch_on(1), true);
  // Truncated instruction: reported, script abandoned, no crash.
  const std::vector<uint8_t> bad = {static_cast<uint8_t>(Op::PushI32), 1};
  in.start(as_script(bad), 1, 2);
  in.update(h);
  PIF_EXPECT_EQ(in.running(), false);
  PIF_EXPECT_EQ(h.unsupported.size(), size_t(1));
  // Too big for the buffer.
  const std::vector<uint8_t> big(100, 0);
  PIF_EXPECT_EQ(in.start(as_script(big), 1, 2), false);
}

PIF_TEST(interp_runaway_loop_yields_each_frame) {
  FakeHost h;
  ScriptAsm a;
  auto top = a.label();
  a.place(top).jump(Op::Jmp, top);
  const auto code = a.finish();
  Interpreter in;
  in.start(as_script(code), 1, 2);
  in.update(h);  // returns after the step limit instead of hanging
  PIF_EXPECT_EQ(in.running(), true);
}

PIF_TEST(text_escapes_expand) {
  GameState gs;
  std::strcpy(gs.player_name, "Alex");
  gs.set_variable(4, 12);
  gs.set_variable_str(5, "Blue");
  char out[128];
  expand_message("\\PN has \\v[4] \\c[1]balls\\c[0], meet \\V[5].\\n\\wt[5]Ok\\^\\me[x]!", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == std::string("Alex has 12 \x01" "1balls\x01" "0, meet Blue.\nOk!"), true);
  expand_message("\\rHello\\bThere\\\\", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == std::string("\x01rHello\x01" "bThere\\"), true);
  expand_message("Introducing: <b>DNA SPLICERS!</b><br><c2=043c3aff>Hi</c2> <3 a<b", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == std::string("Introducing: DNA SPLICERS!\nHi <3 a<b"), true);
  expand_message("\\f[\\v[4]]This ball contains \\V[5].", out, sizeof out, gs);  // nested brackets
  PIF_EXPECT_EQ(std::string(out) == std::string("This ball contains Blue."), true);
  expand_message("the despair of Poison\xC2\xA0 and\xC2\xA0sleep", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::strcmp(out, "the despair of Poison and sleep"), 0);
  expand_message("Long text", out, 5, gs);
  PIF_EXPECT_EQ(std::string(out) == std::string("Long"), true);
}

PIF_TEST(text_names_3ds_controls_instead_of_pc_keys) {
  GameState gs;
  char out[256];
  // Lines as Infinite Fusion 6.9.5 has them: maps 43, 478, 78, 86, then 356
  // (no debug mode here, so it stays).
  expand_message("Press 'Z' to run or set autorun in the options menu.", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == "Hold B to run, or set Default movement to Running in Options.", true);
  expand_message("You can use the \\C[1]Run Button\\C[0] to match your old  bicycle's speed", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == "You can use the \x01" "1B Button\x01" "0 to match your old  bicycle's speed", true);
  expand_message("Trainer Tips: You can change the game's control by pressing F1.", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == "Trainer Tips: Tap Pok\xC3\xA9mon, Bag or Save on the bottom screen, or press X to pick one with the D-pad.", true);
  expand_message("Trainer Tips: Is the game too slow for your liking? You can press the speed-up key in and out of battles to make it go faster!", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == "Trainer Tips: Is the game too slow for your liking? You can set Text speed to Instant in Options!", true);
  expand_message("You can also press F9 to bring up the Debug menu.", out, sizeof out, gs);
  PIF_EXPECT_EQ(std::string(out) == "You can also press F9 to bring up the Debug menu.", true);
}

namespace {
float mono(const char* s, int n, void*) {
  float w = 0;
  for (int i = 0; i < n; ++i) {
    if (s[i] == kTextColor) { ++i; continue; }
    w += 1;
  }
  return w;
}
}  // namespace

PIF_TEST(text_wraps_at_spaces_newlines_and_long_words) {
  TextLine lines[8];
  const char* t = "Hello there \x01" "1friend\x01" "0, how are you?\nFine abcdefghijkl";
  const int n = wrap_text(t, 10, mono, nullptr, lines, 8);
  std::vector<std::string> got;
  for (int i = 0; i < n; ++i) got.emplace_back(t + lines[i].start, lines[i].len);
  PIF_EXPECT_EQ(n, 8);
  PIF_EXPECT_EQ(got[0] == "Hello", true);
  PIF_EXPECT_EQ(got[1] == "there", true);
  PIF_EXPECT_EQ(got[2] == "\x01" "1friend\x01" "0,", true);  // colour codes take no width
  PIF_EXPECT_EQ(got[3] == "how are", true);
  PIF_EXPECT_EQ(got[4] == "you?", true);
  PIF_EXPECT_EQ(got[5] == "Fine", true);
  PIF_EXPECT_EQ(got[6] == "abcdefghij", true);
  PIF_EXPECT_EQ(got[7] == "kl", true);
}
