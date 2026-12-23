#pragma once
// Event bytecode assembler (twin of tools/exporter/lib/pif/bytecode.rb).
// Opcodes are the runtime's (world/script.h).
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "world/script.h"

namespace pif::convert {

using world::Op;

// Sounds that event text and calls name, for audio.pak (exporter AudioRefs):
// per category (bgm, me, se), names in first-seen order.
struct AudioRefs {
  std::map<std::string, std::vector<std::string>> by_cat;
  std::set<std::pair<std::string, std::string>> seen;
  void note(std::string cat, const std::string& name) {
    if (name.empty()) return;
    if (name.find("Audio/ME/") != std::string::npos) cat = "me";
    if (name.find("Audio/SE/") != std::string::npos) cat = "se";
    if (name.find("Audio/BGM/") != std::string::npos) cat = "bgm";
    if (seen.insert({cat, name}).second) by_cat[cat].push_back(name);
  }
};

class Assembler {
 public:
  using Label = int;
  static constexpr uint16_t kNoSheet = 0xFFFF;

  explicit Assembler(AudioRefs* audio = nullptr) : audio_(audio) {}

  Label label() {
    labels_.push_back(-1);
    return static_cast<Label>(labels_.size()) - 1;
  }
  Label place(Label l) {
    labels_[static_cast<size_t>(l)] = static_cast<int>(code_.size());
    return l;
  }
  Label here() { return place(label()); }
  bool placed(Label l) const { return labels_[static_cast<size_t>(l)] >= 0; }
  int pos(Label l) const { return labels_[static_cast<size_t>(l)]; }

  struct Mark {
    size_t code, fixups;
    std::map<std::string, size_t> strings;
  };
  Mark mark() const;
  void rollback(const Mark& m);

  Assembler& op(Op o) { return u8(static_cast<uint8_t>(o)); }
  Assembler& u8(int64_t v) { code_.push_back(static_cast<uint8_t>(v)); return *this; }
  Assembler& u16(int64_t v) { u8(v); return u8(v >> 8); }
  Assembler& u32(int64_t v) { u16(v); return u16(v >> 16); }
  Assembler& addr(Label l) {
    fixups_.push_back({code_.size(), l});
    return u16(0);
  }
  Assembler& str(const std::string& text);
  Assembler& jump(Op o, Label l) { return op(o).addr(l); }
  Assembler& push_int(int64_t v);
  // False (error set) if a label is unplaced or the blob is over 64 KB.
  bool finish(std::vector<uint8_t>* out, std::string* error) const;
  size_t size() const { return code_.size(); }
  AudioRefs* audio() const { return audio_; }

 private:
  AudioRefs* audio_;
  std::vector<uint8_t> code_;
  std::vector<std::pair<size_t, Label>> fixups_;
  std::vector<int> labels_;
  std::vector<std::pair<std::string, std::vector<size_t>>> strings_;  // insertion order
};

}  // namespace pif::convert
