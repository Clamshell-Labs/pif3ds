#pragma once
// Test-only assembler for event bytecode (mirrors tools/exporter/lib/pif/bytecode.rb).
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "world/script.h"

namespace pif::test {

class ScriptAsm {
 public:
  using Op = world::Op;
  struct Label {
    int id;
  };

  Label label() {
    labels_.push_back(-1);
    return Label{static_cast<int>(labels_.size() - 1)};
  }
  ScriptAsm& place(Label l) {
    labels_[static_cast<size_t>(l.id)] = static_cast<int>(code_.size());
    return *this;
  }
  ScriptAsm& op(Op o) {
    code_.push_back(static_cast<uint8_t>(o));
    return *this;
  }
  ScriptAsm& u8(int v) {
    code_.push_back(static_cast<uint8_t>(v));
    return *this;
  }
  ScriptAsm& u16(int v) {
    code_.push_back(static_cast<uint8_t>(v & 0xFF));
    code_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
    return *this;
  }
  ScriptAsm& i32(int32_t v) {
    u16(v & 0xFFFF);
    return u16((static_cast<uint32_t>(v) >> 16) & 0xFFFF);
  }
  ScriptAsm& addr(Label l) {
    fixups_.emplace_back(code_.size(), l.id);
    return u16(0);
  }
  ScriptAsm& str(const std::string& s) {
    strings_.emplace_back(code_.size(), s);
    return u16(0);
  }
  ScriptAsm& jump(Op o, Label l) { return op(o).addr(l); }

  // Common instructions.
  ScriptAsm& push(int32_t v) { return op(Op::PushI32).i32(v); }
  ScriptAsm& push_bool(bool v) { return op(Op::PushBool).u8(v ? 1 : 0); }
  ScriptAsm& push_str(const std::string& s) { return op(Op::PushStr).str(s); }
  ScriptAsm& text(const std::string& s, bool keep_open = false) {
    return op(Op::Text).str(s).u8(keep_open ? world::kTextKeepOpen : 0);
  }
  ScriptAsm& choices(const std::vector<std::string>& items, int cancel) {
    op(Op::Choices).u8(static_cast<int>(items.size())).u8(cancel);
    for (const auto& s : items) str(s);
    return *this;
  }
  ScriptAsm& transfer(int map, int x, int y, int dir, bool fade = true) {
    return push(map).push(x).push(y).op(Op::Transfer).u8(dir).u8(fade ? 1 : 0);
  }
  ScriptAsm& switches(int lo, int hi, bool on) { return op(Op::Switches).u16(lo).u16(hi).u8(on ? 1 : 0); }
  ScriptAsm& self_switch(int ch, bool on) { return op(Op::SelfSw).u8(ch).u8(on ? 1 : 0); }
  ScriptAsm& var_op(int lo, int hi, int oper) { return op(Op::VarOp).u16(lo).u16(hi).u8(oper); }
  ScriptAsm& wait(int frames) { return op(Op::Wait).u16(frames); }
  ScriptAsm& call(int native_pack_id, int argc) { return op(Op::Call).u16(native_pack_id).u8(argc); }
  ScriptAsm& move_route(int target, Label route) { return op(Op::MoveRoute).u16(static_cast<uint16_t>(target)).addr(route); }
  ScriptAsm& end() { return op(Op::End); }

  std::vector<uint8_t> finish() const {
    std::vector<uint8_t> out = code_;
    for (const auto& f : fixups_) {
      const int at = labels_[static_cast<size_t>(f.second)];
      out[f.first] = static_cast<uint8_t>(at & 0xFF);
      out[f.first + 1] = static_cast<uint8_t>(at >> 8);
    }
    for (const auto& s : strings_) {
      const size_t at = out.size();
      out.push_back(static_cast<uint8_t>(s.second.size() & 0xFF));
      out.push_back(static_cast<uint8_t>(s.second.size() >> 8));
      out.insert(out.end(), s.second.begin(), s.second.end());
      out.push_back(0);
      out[s.first] = static_cast<uint8_t>(at & 0xFF);
      out[s.first + 1] = static_cast<uint8_t>(at >> 8);
    }
    return out;
  }

 private:
  std::vector<uint8_t> code_;
  std::vector<int> labels_;
  std::vector<std::pair<size_t, int>> fixups_;
  std::vector<std::pair<size_t, std::string>> strings_;
};

}  // namespace pif::test
