#include "world/interpreter.h"

#include <cstring>

#include "core/bytes.h"

namespace pif::world {

namespace {

constexpr int32_t kVarLimit = 99999999;

// Ruby Integer#/ and #% round toward negative infinity.
int32_t floor_div(int32_t a, int32_t b) {
  int32_t q = a / b;
  if ((a % b != 0) && ((a < 0) != (b < 0))) --q;
  return q;
}
int32_t floor_mod(int32_t a, int32_t b) {
  const int32_t m = a % b;
  return (m != 0 && ((m < 0) != (b < 0))) ? m + b : m;
}

bool values_equal(const Value& a, const Value& b) {
  if (a.kind == Value::Str || b.kind == Value::Str)
    return a.kind == b.kind && std::strcmp(a.s, b.s) == 0;
  if (a.kind != b.kind) return false;  // true != 1 in Ruby
  return a.i == b.i;
}

}  // namespace

bool Interpreter::start(Script s, int map_id, int event_id) {
  stop();
  if (!s) return false;
  if (buf_) {
    if (s.size > buf_size_) return false;
    std::memcpy(buf_, s.base, s.size);
    s.base = buf_;
  }
  frames_[0] = Frame{s, 0};
  depth_ = 1;
  map_id_ = map_id;
  event_id_ = event_id;
  return true;
}

void Interpreter::stop() {
  depth_ = 0;
  sp_ = 0;
  wait_ = 0;
  waiting_ = Wait::None;
  await_ = Await::None;
  reply_ready_ = false;
}

void Interpreter::message_closed(int choice) {
  if (waiting_ != Wait::Message) return;
  reply_ = choice;
  reply_ready_ = true;
}

bool Interpreter::moves_event_later(int event_id) const {
  if (depth_ == 0) return false;
  const Frame& f = frames_[depth_ - 1];
  for (size_t pc = f.pc; pc < f.s.size;) {
    const uint8_t* p = f.s.base + pc;
    const size_t n = op_size(p, f.s.size - pc);
    const Op op = static_cast<Op>(p[0]);
    if (op == Op::End || n == 0 || pc + n > f.s.size) return false;
    if (op == Op::MoveRoute || op == Op::SetEventPos) {
      const int target = static_cast<int16_t>(rd16(p + 1));
      if (target == event_id || (target == kCharThis && event_id_ == event_id)) return true;
    }
    pc += n;
  }
  return false;
}

void Interpreter::update(ScriptHost& host) {
  for (int steps = 0; depth_ > 0 && steps < kMaxStepsPerFrame; ++steps) {
    switch (waiting_) {
      case Wait::Message:
        if (!reply_ready_) return;
        reply_ready_ = false;
        waiting_ = Wait::None;
        switch (await_) {
          case Await::Choice: push_int(reply_); break;
          case Await::YesNo: push_bool(reply_ == 0); break;
          case Await::Fixed: push(Value::of_int(await_fixed_)); break;
          case Await::Str: push(Value::of_str(await_str_)); break;
          case Await::None: break;
        }
        await_ = Await::None;
        break;
      case Wait::Transfer:
        if (host.transferring()) return;
        waiting_ = Wait::None;
        break;
      case Wait::Move:
        if (host.any_forced_route()) return;
        waiting_ = Wait::None;
        break;
      case Wait::None: break;
    }
    if (wait_ > 0) {
      --wait_;
      return;
    }
    if (!step(host)) return;
  }
}

bool Interpreter::step(ScriptHost& host) {
  Frame& f = frames_[depth_ - 1];
  const Script& s = f.s;
  auto need = [&](int n) { return static_cast<int>(f.pc) + n <= static_cast<int>(s.size); };
  if (!need(1)) {
    --depth_;
    return true;
  }
  const uint8_t* p = s.base + f.pc;
  const Op op = static_cast<Op>(p[0]);
  // Operand helpers; every caller checked need() for its full length.
  auto u8 = [&](int at) { return p[at]; };
  auto u16 = [&](int at) { return rd16(p + at); };
  auto s16 = [&](int at) { return static_cast<int16_t>(rd16(p + at)); };
  auto i32 = [&](int at) { return static_cast<int32_t>(rd32(p + at)); };
  auto advance = [&](int n) { f.pc = static_cast<uint16_t>(f.pc + n); };
  auto jump = [&](uint16_t addr) { f.pc = addr; };
  GameState& gs = host.state();

  switch (op) {
    case Op::End:
      --depth_;
      if (depth_ == 0) sp_ = 0;
      return true;
    case Op::Jmp:
      if (!need(3)) break;
      jump(u16(1));
      return true;
    case Op::Jf:
      if (!need(3)) break;
      if (!pop().truthy()) jump(u16(1));
      else advance(3);
      return true;
    case Op::JfKeep:
      if (!need(3)) break;
      if (!top().truthy()) jump(u16(1));
      else { pop(); advance(3); }
      return true;
    case Op::JtKeep:
      if (!need(3)) break;
      if (top().truthy()) jump(u16(1));
      else { pop(); advance(3); }
      return true;
    case Op::Pop: pop(); advance(1); return true;
    case Op::Dup: push(top()); advance(1); return true;
    case Op::PushI32:
      if (!need(5)) break;
      push_int(i32(1));
      advance(5);
      return true;
    case Op::PushBool:
      if (!need(2)) break;
      push_bool(u8(1) != 0);
      advance(2);
      return true;
    case Op::PushStr:
      if (!need(3)) break;
      push(Value::of_str(s.str(u16(1))));
      advance(3);
      return true;
    case Op::GetSw:
      if (!need(3)) break;
      push_bool(host.switch_value(u16(1), map_id_, event_id_));
      advance(3);
      return true;
    case Op::GetVar:
      if (!need(3)) break;
      if (const char* str = gs.variable_str(u16(1))) push(Value::of_str(str));
      else push_int(gs.variable(u16(1)));
      advance(3);
      return true;
    case Op::GetSelf:
      if (!need(2)) break;
      push_bool(event_id_ > 0 && gs.self_switch(map_id_, event_id_, u8(1)));
      advance(2);
      return true;
    case Op::GetEventId: push_int(event_id_); advance(1); return true;
    case Op::SetSw: {
      if (!need(3)) break;
      gs.set_switch(u16(1), pop().truthy());
      advance(3);
      return true;
    }
    case Op::SetVar: {
      if (!need(3)) break;
      const Value v = pop();
      if (v.kind == Value::Str) gs.set_variable_str(u16(1), v.s);
      else gs.set_variable(u16(1), v.i);
      advance(3);
      return true;
    }
    case Op::GetChar:
      if (!need(4)) break;
      push_int(host.character_value(s16(1), u8(3), map_id_, event_id_));
      advance(4);
      return true;
    case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
    case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Mod: {
      const Value b = pop(), a = pop();
      advance(1);
      if (op == Op::Eq) { push_bool(values_equal(a, b)); return true; }
      if (op == Op::Ne) { push_bool(!values_equal(a, b)); return true; }
      const int32_t x = a.i, y = b.i;
      switch (op) {
        case Op::Lt: push_bool(x < y); break;
        case Op::Le: push_bool(x <= y); break;
        case Op::Gt: push_bool(x > y); break;
        case Op::Ge: push_bool(x >= y); break;
        case Op::Add: push_int(x + y); break;
        case Op::Sub: push_int(x - y); break;
        case Op::Mul: push_int(x * y); break;
        case Op::Div: push_int(y == 0 ? 0 : floor_div(x, y)); break;
        case Op::Mod: push_int(y == 0 ? 0 : floor_mod(x, y)); break;
        default: break;
      }
      return true;
    }
    case Op::Not: push_bool(!pop().truthy()); advance(1); return true;
    case Op::Neg: push_int(-pop().i); advance(1); return true;
    case Op::Call: {
      if (!need(4)) break;
      const int argc = u8(3);
      if (argc > sp_) { sp_ = 0; advance(4); push_int(0); return true; }
      Value args[16];
      const int n = argc < 16 ? argc : 16;
      for (int i = 0; i < n; ++i) args[i] = stack_[sp_ - argc + i];
      sp_ -= argc;
      advance(4);
      const Native id = host.native(u16(1));
      Value ret = Value::of_int(0);
      await_ = Await::None;
      if (host.call_native(id, *this, args, n, &ret)) {
        push(ret);
        return depth_ > 0 && waiting_ == Wait::None;
      }
      waiting_ = Wait::Message;
      if (await_ == Await::None) await_ = Await::Fixed;
      return false;
    }
    case Op::Text: {
      if (!need(4)) break;
      const bool keep = (u8(3) & kTextKeepOpen) != 0;
      host.show_message(s.str(u16(1)), keep);
      advance(4);
      if (keep) return true;
      waiting_ = Wait::Message;
      await_ = Await::None;
      return false;
    }
    case Op::Choices: {
      if (!need(3)) break;
      const int n = u8(1), cancel = u8(2);
      if (!need(3 + 2 * n)) break;
      const char* items[8];
      const int shown = n < 8 ? n : 8;
      for (int i = 0; i < shown; ++i) items[i] = s.str(u16(3 + 2 * i));
      // RPG Maker: 0 = cannot cancel, 1..n = cancelling picks that choice,
      // otherwise the "when cancel" branch (value 4).
      const int cancel_value = cancel == 0 ? -1 : (cancel <= n ? cancel - 1 : 4);
      host.show_choices(items, shown, cancel_value);
      advance(3 + 2 * n);
      waiting_ = Wait::Message;
      await_ = Await::Choice;
      return false;
    }
    case Op::Wait:
      if (!need(3)) break;
      wait_ = u16(1);
      advance(3);
      return true;  // the wait count starts this frame (Interpreter#update)
    case Op::Switches: {
      if (!need(6)) break;
      const int lo = u16(1), hi = u16(3);
      const bool on = u8(5) != 0;
      for (int i = lo; i <= hi && i < GameState::kSwitches; ++i)
        if (gs.switch_on(i) != on) gs.set_switch(i, on);
      advance(6);
      return true;
    }
    case Op::VarOp: {
      if (!need(6)) break;
      const Value v = pop();
      const int lo = u16(1), hi = u16(3), oper = u8(5);
      for (int i = lo; i <= hi && i < GameState::kVariables; ++i) {
        if (oper == 0 && v.kind == Value::Str) {
          gs.set_variable_str(i, v.s);
          continue;
        }
        const int32_t val = v.i;
        int32_t cur = gs.variable(i);
        switch (oper) {
          case 0: if (gs.variable_str(i) == nullptr && cur == val) continue; cur = val; break;
          case 1: if (cur >= kVarLimit) continue; cur += val; break;
          case 2: if (cur <= -kVarLimit) continue; cur -= val; break;
          case 3: if (val == 1) continue; cur *= val; break;
          case 4: if (val == 1 || val == 0) continue; cur = floor_div(cur, val); break;
          case 5: if (val == 1 || val == 0) continue; cur = floor_mod(cur, val); break;
          default: continue;
        }
        if (cur > kVarLimit) cur = kVarLimit;
        if (cur < -kVarLimit) cur = -kVarLimit;
        gs.set_variable(i, cur);
      }
      advance(6);
      return true;
    }
    case Op::SelfSw:
      if (!need(3)) break;
      if (event_id_ > 0 && gs.self_switch(map_id_, event_id_, u8(1)) != (u8(2) != 0))
        gs.set_self_switch(map_id_, event_id_, u8(1), u8(2) != 0);
      advance(3);
      return true;
    case Op::Transfer: {
      if (!need(3)) break;
      if (host.transferring() || host.message_busy()) return false;  // retried next frame
      const int y = pop().i, x = pop().i, map = pop().i;
      if (!host.request_transfer(map, x, y, u8(1), u8(2) != 0)) {
        push_int(map), push_int(x), push_int(y);
        return false;
      }
      advance(3);
      waiting_ = Wait::Transfer;
      return false;
    }
    case Op::SetEventPos: {
      if (!need(5)) break;
      const int y = pop().i, x = pop().i;
      host.set_event_position(s16(1), u8(3), x, y, u8(4), map_id_, event_id_);
      advance(5);
      return true;
    }
    case Op::MoveRoute: {
      if (!need(5)) break;
      const uint16_t addr = u16(3);
      if (addr < s.size) {
        const size_t n = route_size(s.base + addr, s.size - addr);
        if (n) host.force_move_route(s16(1), s.base + addr, n, map_id_, event_id_);
      }
      advance(5);
      return true;
    }
    case Op::WaitMove:
      advance(1);
      waiting_ = Wait::Move;
      return true;  // checked at the top of the next step
    case Op::Erase:
      host.erase_event(map_id_, event_id_);
      advance(1);
      return false;  // Interpreter#command_116 ends the frame
    case Op::CallCommon: {
      if (!need(3)) break;
      const Script ce = host.common_event(u16(1));
      advance(3);
      if (ce && depth_ < kDepth) frames_[depth_++] = Frame{ce, 0};
      return true;
    }
    case Op::Tone:
      if (!need(11)) break;
      host.start_tone(s16(1), s16(3), s16(5), s16(7), u16(9));
      advance(11);
      return true;
    case Op::PicShow:
    case Op::PicMove: {
      if (!need(14)) break;
      const uint8_t flags = u8(2);
      Pictures::Place at;
      at.centred = flags & kPicCentred;
      at.x = flags & kPicVariables ? host.state().variable(s16(3)) : s16(3);
      at.y = flags & kPicVariables ? host.state().variable(s16(5)) : s16(5);
      at.zoom_x = u16(7);
      at.zoom_y = u16(9);
      at.opacity = u8(11);
      if (Pictures* p = host.pictures()) {
        if (op == Op::PicShow) p->show(u8(1), symbol_hash(f.s.str(u16(12))), at);
        else p->move(u8(1), at, u16(12));
      }
      advance(14);
      return true;
    }
    case Op::PicRotate:
      if (!need(4)) break;
      if (Pictures* p = host.pictures()) p->rotate(u8(1), s16(2));
      advance(4);
      return true;
    case Op::Panorama:
      if (!need(5)) break;
      if (Backdrop* b = host.backdrop()) {
        const char* name = f.s.str(u16(1));
        b->panorama = *name ? symbol_hash(name) : 0;
        b->hue = static_cast<int16_t>(s16(3));
      }
      advance(5);
      return true;
    case Op::Fog:
      if (!need(11)) break;
      if (Backdrop* b = host.backdrop()) {
        const char* name = f.s.str(u16(1));
        b->fog.name = *name ? symbol_hash(name) : 0;
        b->fog.opacity = u8(3);
        b->fog.blend = u8(4);
        b->zoom = u16(5);
        b->fog.sx = s16(7);
        b->fog.sy = s16(9);
      }
      advance(11);
      return true;
    case Op::FogFade:
      if (!need(4)) break;
      if (Backdrop* b = host.backdrop()) b->fade(u8(1), u16(2));
      advance(4);
      return true;
    case Op::FogTone:
      if (!need(9)) break;
      if (Backdrop* b = host.backdrop()) b->start_tone(s16(1), s16(3), s16(5), u16(7));
      advance(9);
      return true;
    case Op::Scroll:
      if (!need(5)) break;
      if (!host.start_scroll(u8(1), u16(2), u8(4))) return false;
      advance(5);
      return true;
    case Op::Flash:
      if (!need(7)) break;
      host.start_flash(u8(1), u8(2), u8(3), u8(4), u16(5));
      advance(7);
      return true;
    case Op::Shake:
      if (!need(5)) break;
      host.start_shake(u8(1), u8(2), u16(3));
      advance(5);
      return true;
    case Op::Animation:
      if (!need(4)) break;
      host.show_animation(s16(1), u8(3), map_id_, event_id_);
      advance(4);
      return true;
    case Op::PicErase:
      if (!need(2)) break;
      if (Pictures* p = host.pictures()) p->erase(u8(1));
      advance(2);
      return true;
    case Op::Transparent:
      if (!need(2)) break;
      host.set_player_transparent(u8(1) != 0);
      advance(2);
      return true;
    case Op::Unsupported:
      if (!need(3)) break;
      host.report_unsupported("command", u16(1));
      advance(3);
      return true;
    case Op::ScriptUnsupported:
      if (!need(3)) break;
      host.report_unsupported(s.str(u16(1)), -1);
      advance(3);
      return true;
  }
  // Truncated or unknown instruction: abandon this script.
  host.report_unsupported("bad bytecode", static_cast<int>(op));
  --depth_;
  return true;
}

int32_t Interpreter::evaluate(Script s, ScriptHost& host, int map_id, int event_id) {
  Interpreter in;
  if (!in.start(s, map_id, event_id)) return 0;
  // Expression scripts never wait; stop at the first wait or the END.
  for (int steps = 0; steps < 256 && in.depth_ > 0; ++steps) {
    if (in.frames_[0].pc < s.size && static_cast<Op>(s.base[in.frames_[0].pc]) == Op::End) break;
    if (!in.step(host)) return 0;
  }
  return in.sp_ > 0 && in.top().truthy() ? 1 : 0;
}

}  // namespace pif::world
