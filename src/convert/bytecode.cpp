#include "convert/bytecode.h"

#include <algorithm>
#include <cctype>

#include "convert/game.h"

namespace pif::convert {

Assembler::Mark Assembler::mark() const {
  Mark m{code_.size(), fixups_.size(), {}};
  for (const auto& s : strings_) m.strings[s.first] = s.second.size();
  return m;
}

void Assembler::rollback(const Mark& m) {
  code_.resize(m.code);
  fixups_.resize(m.fixups);
  std::vector<std::pair<std::string, std::vector<size_t>>> kept;
  for (auto& s : strings_) {
    auto it = m.strings.find(s.first);
    if (it == m.strings.end()) continue;
    s.second.resize(it->second);
    kept.push_back(std::move(s));
  }
  strings_ = std::move(kept);
}

Assembler& Assembler::str(const std::string& raw) {
  const std::string text = scrub_utf8(raw);
  if (audio_) {
    // \me[name] / \se[name] (case-insensitive) in message text.
    for (size_t p = 0; (p = text.find('\\', p)) != std::string::npos; ++p) {
      if (p + 3 >= text.size()) break;
      std::string kind = text.substr(p + 1, 2);
      for (char& c : kind) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
      if ((kind != "me" && kind != "se") || text[p + 3] != '[') continue;
      const size_t e = text.find(']', p + 4);
      if (e == std::string::npos) continue;
      audio_->note(kind, text.substr(p + 4, e - p - 4));
      p = e;
    }
  }
  auto it = std::find_if(strings_.begin(), strings_.end(), [&](const auto& s) { return s.first == text; });
  if (it == strings_.end()) {
    strings_.push_back({text, {}});
    it = strings_.end() - 1;
  }
  it->second.push_back(code_.size());
  return u16(0);
}

Assembler& Assembler::push_int(int64_t v) {
  if (v >= 0x80000000ll && v <= 0xFFFFFFFFll) v -= 0x100000000ll;  // symbol hashes are u32
  v = std::max<int64_t>(-0x80000000ll, std::min<int64_t>(0x7FFFFFFFll, v));
  op(Op::PushI32);
  return u32(v);
}

bool Assembler::finish(std::vector<uint8_t>* out, std::string* error) const {
  *out = code_;
  for (const auto& f : fixups_) {
    const int p = labels_[static_cast<size_t>(f.second)];
    if (p < 0) {
      *error = "unplaced label";
      return false;
    }
    (*out)[f.first] = static_cast<uint8_t>(p);
    (*out)[f.first + 1] = static_cast<uint8_t>(p >> 8);
  }
  for (const auto& s : strings_) {
    const size_t a = out->size();
    const size_t len = std::min<size_t>(s.first.size(), 0xFFFF);
    out->push_back(static_cast<uint8_t>(len));
    out->push_back(static_cast<uint8_t>(len >> 8));
    out->insert(out->end(), s.first.begin(), s.first.begin() + static_cast<long>(len));
    out->push_back(0);
    for (size_t p : s.second) {
      (*out)[p] = static_cast<uint8_t>(a);
      (*out)[p + 1] = static_cast<uint8_t>(a >> 8);
    }
  }
  if (out->size() > 0xFFFF) {
    *error = "event blob too large";
    return false;
  }
  return true;
}

}  // namespace pif::convert
