#pragma once
#include <cstddef>
#include <cstdint>

#include "world/backdrop.h"
#include "world/game_state.h"
#include "world/script.h"

namespace pif::world {

class Interpreter;

// A value on the interpreter stack. Ruby truthiness applies: only false (and
// nil, which the exporter turns into false) is false; every integer and string
// is true. Strings point into the running script, GameState, or other storage
// that outlives the instruction.
struct Value {
  enum Kind : uint8_t { Int, Bool, Str };
  int32_t i = 0;
  const char* s = nullptr;
  Kind kind = Int;

  static Value of_int(int32_t v) { return Value{v, nullptr, Int}; }
  static Value of_bool(bool v) { return Value{v ? 1 : 0, nullptr, Bool}; }
  static Value of_str(const char* v) { return Value{0, v ? v : "", Str}; }
  bool truthy() const { return kind != Bool || i != 0; }
};

// What the interpreter needs from the game. World implements it; host tests
// use a fake.
class ScriptHost {
 public:
  virtual ~ScriptHost() = default;
  virtual GameState& state() = 0;
  // Switch value including "s:" script switches evaluated for this event.
  virtual bool switch_value(int id, int map_id, int event_id) = 0;

  // Messages. keep_open: choices follow, show them under this text.
  virtual void show_message(const char* text, bool keep_open) = 0;
  virtual void show_choices(const char* const* items, int count, int cancel_value) = 0;
  virtual bool message_busy() const = 0;

  // Characters: target is kCharPlayer, kCharThis or an event id on map_id.
  virtual int32_t character_value(int target, int field, int map_id, int event_id) = 0;
  virtual bool set_event_position(int target, int mode, int x, int y, int dir, int map_id, int event_id) = 0;
  // Starts a forced move route; route points at a route in the script (the
  // host copies it).
  virtual void force_move_route(int target, const uint8_t* route, size_t size, int map_id, int event_id) = 0;
  virtual bool any_forced_route() const = 0;
  virtual void erase_event(int map_id, int event_id) = 0;
  virtual void set_player_transparent(bool on) = 0;

  // Transfer Player; returns false while another transfer is under way.
  virtual bool request_transfer(int map_id, int x, int y, int dir, bool fade) = 0;
  virtual bool transferring() const = 0;
  virtual int current_map() const = 0;

  virtual void start_tone(int r, int g, int b, int gray, int frames) = 0;
  virtual Pictures* pictures() = 0;  // nullptr: none are shown
  virtual Backdrop* backdrop() = 0;  // the current map's, or nullptr
  // Scroll Map; false while the last one goes on.
  virtual bool start_scroll(int dir, int tiles, int speed) = 0;
  virtual void start_flash(int r, int g, int b, int a, int frames) = 0;
  virtual void start_shake(int power, int speed, int frames) = 0;
  // Show Animation over a character.
  virtual void show_animation(int target, int id, int map_id, int event_id) = 0;
  virtual Script common_event(int id) = 0;
  virtual Native native(int pack_id) const = 0;
  virtual int32_t random(int32_t n) = 0;  // 0 <= r < n (n > 0)

  // Native call. Return true when done (*ret set). Return false to make the
  // interpreter wait for a message: it then pushes the value chosen by
  // in.await_message().
  virtual bool call_native(Native id, Interpreter& in, const Value* args, int argc, Value* ret) = 0;

  // Diagnostics: an untranslated script or unsupported command was reached.
  virtual void report_unsupported(const char* what, int code) = 0;
};

// Runs one event command list (RPG Maker's Interpreter): a call stack of
// scripts for common events, a value stack, and the waits for messages, move
// routes, timers and transfers. Fixed size; no allocation.
class Interpreter {
 public:
  static constexpr int kStack = 32;
  static constexpr int kDepth = 6;
  static constexpr int kMaxStepsPerFrame = 10000;  // runaway-loop guard

  // When a buffer is set, start() copies the top-level script into it so it
  // survives the map it came from being unloaded (the main interpreter).
  void set_buffer(uint8_t* buf, size_t size) {
    buf_ = buf;
    buf_size_ = size;
  }

  // Returns false if the script does not fit the buffer.
  bool start(Script s, int map_id, int event_id);
  void stop();
  bool running() const { return depth_ > 0; }

  // Whether the running command list still holds a move route or a new
  // position for this event further on (in any branch).
  bool moves_event_later(int event_id) const;

  // Runs until the script waits or ends. Returns true if it ran anything.
  void update(ScriptHost& host);

  int map_id() const { return map_id_; }
  int event_id() const { return event_id_; }
  // RPG Maker drops the event reference when the player leaves its map.
  void forget_event() { event_id_ = 0; }

  // For natives that show a message: how the reply becomes the call's value.
  enum class Await : uint8_t { None, Choice, YesNo, Fixed, Str };
  void await_message(Await how, int32_t fixed = 0) {
    await_ = how;
    await_fixed_ = fixed;
  }
  // Await::Str: the string the reply pushes (must outlive the push).
  void set_await_str(const char* s) { await_str_ = s; }
  // Natives that pause the script (pbWait) or wait for move routes.
  void wait_frames(int frames) { wait_ = frames > 0 ? frames : 0; }
  void wait_moves() { waiting_ = Wait::Move; }
  void wait_transfer() { waiting_ = Wait::Transfer; }
  // Delivers the player's choice (or -1 after a plain message).
  void message_closed(int choice);

  // Evaluates an expression script (script switches) to completion. Natives
  // that would wait return 0. Returns the value left on the stack.
  static int32_t evaluate(Script s, ScriptHost& host, int map_id, int event_id);

 private:
  enum class Wait : uint8_t { None, Message, Transfer, Move };

  struct Frame {
    Script s;
    uint16_t pc;
  };

  bool step(ScriptHost& host);  // one instruction; false = stop for this frame
  void push(Value v) {
    if (sp_ < kStack) stack_[sp_++] = v;
  }
  void push_int(int32_t v) { push(Value::of_int(v)); }
  void push_bool(bool v) { push(Value::of_bool(v)); }
  Value pop() { return sp_ > 0 ? stack_[--sp_] : Value{}; }
  Value& top() { return stack_[sp_ > 0 ? sp_ - 1 : 0]; }

  Frame frames_[kDepth] = {};
  int depth_ = 0;
  Value stack_[kStack] = {};
  int sp_ = 0;
  int map_id_ = 0, event_id_ = 0;
  int wait_ = 0;
  Wait waiting_ = Wait::None;
  Await await_ = Await::None;
  int32_t await_fixed_ = 0;
  const char* await_str_ = "";
  bool reply_ready_ = false;
  int reply_ = -1;
  uint8_t* buf_ = nullptr;
  size_t buf_size_ = 0;
};

}  // namespace pif::world
