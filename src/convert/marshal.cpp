#include "convert/marshal.h"

#include <cstdlib>
#include <cstring>

namespace pif::convert {

constexpr int kMaxDepth = 1000;

const MNode& Marshal::nil() {
  static const MNode n;
  return n;
}

void Marshal::set_items(int node, const std::vector<int>& v) {
  Span<int>& s = nodes_[static_cast<size_t>(node)].items;
  s.off = static_cast<uint32_t>(kids_.size());
  s.n = static_cast<uint32_t>(v.size());
  kids_.insert(kids_.end(), v.begin(), v.end());
}

void Marshal::set_pairs(int node, const std::vector<std::pair<int, int>>& v) {
  Span<std::pair<int, int>>& s = nodes_[static_cast<size_t>(node)].pairs;
  s.off = static_cast<uint32_t>(kv_.size());
  s.n = static_cast<uint32_t>(v.size());
  kv_.insert(kv_.end(), v.begin(), v.end());
}

int Marshal::add(MNode n) {
  nodes_.push_back(std::move(n));
  return static_cast<int>(nodes_.size() - 1);
}

bool Marshal::byte(uint8_t* out) {
  if (pos_ >= n_) {
    bad_ = true;
    return false;
  }
  *out = p_[pos_++];
  return true;
}

// Ruby's w_long encoding.
bool Marshal::fixnum(int64_t* out) {
  uint8_t c;
  if (!byte(&c)) return false;
  const int8_t s = static_cast<int8_t>(c);
  if (s == 0) {
    *out = 0;
  } else if (s >= 5) {
    *out = s - 5;
  } else if (s <= -5) {
    *out = s + 5;
  } else if (s > 0) {
    int64_t v = 0;
    for (int k = 0; k < s; ++k) {
      uint8_t b;
      if (!byte(&b)) return false;
      v |= static_cast<int64_t>(b) << (8 * k);
    }
    *out = v;
  } else {
    int64_t v = -1;
    for (int k = 0; k < -s; ++k) {
      uint8_t b;
      if (!byte(&b)) return false;
      v &= ~(static_cast<int64_t>(0xFF) << (8 * k));
      v |= static_cast<int64_t>(b) << (8 * k);
    }
    *out = v;
  }
  return true;
}

bool Marshal::bytes(std::string* out) {
  int64_t len;
  if (!fixnum(&len) || len < 0 || pos_ + static_cast<size_t>(len) > n_) {
    bad_ = true;
    return false;
  }
  out->assign(reinterpret_cast<const char*>(p_ + pos_), static_cast<size_t>(len));
  pos_ += static_cast<size_t>(len);
  return true;
}

// A Symbol (':' or ';' link); returns a Symbol node.
int Marshal::symbol() {
  if (depth_ > kMaxDepth) bad_ = true;
  if (bad_) return 0;
  uint8_t t;
  if (!byte(&t)) return 0;
  MNode n;
  n.type = MType::Symbol;
  if (t == ':') {
    if (!bytes(&n.s)) return 0;
    symbols_.push_back(n.s);
  } else if (t == ';') {
    int64_t k;
    if (!fixnum(&k) || k < 0 || static_cast<size_t>(k) >= symbols_.size()) {
      bad_ = true;
      return 0;
    }
    n.s = symbols_[static_cast<size_t>(k)];
  } else if (t == 'I') {  // a symbol with an encoding ivar
    ++depth_;
    const int inner = symbol();
    --depth_;
    int64_t cnt;
    if (!fixnum(&cnt)) return 0;
    for (int64_t k = 0; k < cnt && !bad_; ++k) {
      symbol();
      value();
    }
    return inner;
  } else {
    bad_ = true;
    return 0;
  }
  return add(std::move(n));
}

int Marshal::value() {
  if (bad_) return 0;
  if (++depth_ > kMaxDepth) {
    bad_ = true;
    return 0;
  }
  uint8_t t;
  if (!byte(&t)) return 0;
  int out = 0;
  MNode n;
  switch (t) {
    case '0': out = 0; break;
    case 'T': n.type = MType::True; n.i = 1; out = add(std::move(n)); break;
    case 'F': n.type = MType::False; out = add(std::move(n)); break;
    case 'i':
      n.type = MType::Int;
      fixnum(&n.i);
      out = add(std::move(n));
      break;
    case ':': case ';':
      --pos_;
      out = symbol();
      break;
    case '@': {
      int64_t k;
      if (!fixnum(&k) || k < 0 || static_cast<size_t>(k) >= objects_.size()) {
        bad_ = true;
        break;
      }
      out = objects_[static_cast<size_t>(k)];
      break;
    }
    case 'l': {  // bignum: sign, length in shorts, bytes
      uint8_t sign;
      int64_t len;
      if (!byte(&sign) || !fixnum(&len) || len < 0 || pos_ + static_cast<size_t>(len) * 2 > n_) {
        bad_ = true;
        break;
      }
      uint64_t v = 0;
      for (int64_t k = 0; k < len * 2; ++k)
        if (k < 8) v |= static_cast<uint64_t>(p_[pos_ + static_cast<size_t>(k)]) << (8 * k);
      pos_ += static_cast<size_t>(len) * 2;
      n.type = MType::Int;
      n.i = static_cast<int64_t>(sign == '-' ? 0 - v : v);
      out = add(std::move(n));
      objects_.push_back(out);
      break;
    }
    case 'f': {
      std::string s;
      if (!bytes(&s)) break;
      n.type = MType::Float;
      if (s == "inf") n.f = 1e308 * 10;
      else if (s == "-inf") n.f = -1e308 * 10;
      else if (s == "nan") n.f = 0;
      else n.f = std::strtod(s.c_str(), nullptr);
      out = add(std::move(n));
      objects_.push_back(out);
      break;
    }
    case '"':
      n.type = MType::String;
      out = add(std::move(n));
      objects_.push_back(out);
      bytes(&nodes_[static_cast<size_t>(out)].s);
      break;
    case 'I': {  // object with ivars (a String's encoding)
      out = value();
      int64_t cnt;
      if (!fixnum(&cnt)) break;
      for (int64_t k = 0; k < cnt && !bad_; ++k) {
        symbol();
        value();
      }
      break;
    }
    case '[': {
      n.type = MType::Array;
      out = add(std::move(n));
      objects_.push_back(out);
      int64_t cnt;
      if (!fixnum(&cnt) || cnt < 0) {
        bad_ = true;
        break;
      }
      std::vector<int> tmp;
      for (int64_t k = 0; k < cnt && !bad_; ++k) tmp.push_back(value());
      set_items(out, tmp);
      break;
    }
    case '{': case '}': {
      n.type = MType::Hash;
      out = add(std::move(n));
      objects_.push_back(out);
      int64_t cnt;
      if (!fixnum(&cnt) || cnt < 0) {
        bad_ = true;
        break;
      }
      std::vector<std::pair<int, int>> tmp;
      for (int64_t k = 0; k < cnt && !bad_; ++k) {
        const int key = value();
        const int v = value();
        tmp.emplace_back(key, v);
      }
      set_pairs(out, tmp);
      if (t == '}') {
        const int d = value();
        nodes_[static_cast<size_t>(out)].hash_default = d;
      }
      break;
    }
    case 'o': case 'S': {
      n.type = t == 'o' ? MType::Object : MType::Struct;
      out = add(std::move(n));
      objects_.push_back(out);
      const int cls = symbol();
      nodes_[static_cast<size_t>(out)].cls = nodes_[static_cast<size_t>(cls)].s;
      int64_t cnt;
      if (!fixnum(&cnt) || cnt < 0) {
        bad_ = true;
        break;
      }
      std::vector<std::pair<int, int>> tmp;
      for (int64_t k = 0; k < cnt && !bad_; ++k) {
        const int key = symbol();
        const int v = value();
        tmp.emplace_back(key, v);
      }
      set_pairs(out, tmp);
      break;
    }
    case 'u': {  // _dump: Table, Color, Tone keep their raw bytes
      const int cls = symbol();
      n.type = MType::UserData;
      n.cls = nodes_[static_cast<size_t>(cls)].s;
      bytes(&n.s);
      out = add(std::move(n));
      objects_.push_back(out);
      break;
    }
    case 'U': {  // marshal_load: the class, then one dumped value
      const int cls = symbol();
      n.type = MType::Object;
      n.cls = nodes_[static_cast<size_t>(cls)].s;
      out = add(std::move(n));
      objects_.push_back(out);
      const std::vector<int> tmp{value()};
      set_items(out, tmp);
      break;
    }
    case 'e': {  // extended by a module: skip the module name
      symbol();
      out = value();
      break;
    }
    case 'C': {  // subclass of String/Array/Hash
      const int cls = symbol();
      out = value();
      if (out > 0) nodes_[static_cast<size_t>(out)].cls = nodes_[static_cast<size_t>(cls)].s;
      break;
    }
    case '/': {  // regexp: source + options
      n.type = MType::Other;
      bytes(&n.s);
      uint8_t opts;
      byte(&opts);
      out = add(std::move(n));
      objects_.push_back(out);
      break;
    }
    case 'c': case 'm': case 'M': {
      n.type = MType::Other;
      bytes(&n.cls);
      out = add(std::move(n));
      objects_.push_back(out);
      break;
    }
    default:
      bad_ = true;
      error_ = "unsupported Marshal type '" + std::string(1, static_cast<char>(t)) + "'";
      break;
  }
  --depth_;
  return out;
}

bool Marshal::parse(const uint8_t* data, size_t size) {
  *this = Marshal{};
  p_ = data;
  n_ = size;
  nodes_.emplace_back();  // 0 = nil
  if (size < 2 || data[0] != 4 || data[1] != 8) {
    error_ = "not Marshal 4.8";
    return false;
  }
  pos_ = 2;
  root_ = value();
  nodes_.shrink_to_fit();
  kids_.shrink_to_fit();
  kv_.shrink_to_fit();
  for (MNode& n : nodes_) {
    n.items.p = kids_.data() + n.items.off;
    n.pairs.p = kv_.data() + n.pairs.off;
  }
  if (bad_ && error_.empty()) error_ = "truncated or corrupt Marshal data";
  return !bad_;
}

const MNode& Marshal::ivar(const MNode& obj, const char* name) const {
  const char* bare = name[0] == '@' ? name + 1 : name;
  for (const auto& [k, v] : obj.pairs) {
    const std::string& key = at(k).s;
    const char* kb = !key.empty() && key[0] == '@' ? key.c_str() + 1 : key.c_str();
    if (std::strcmp(kb, bare) == 0) return at(v);
  }
  return nil();
}

const MNode& Marshal::get_sym(const MNode& hash, const char* sym) const {
  for (const auto& [k, v] : hash.pairs)
    if (at(k).type == MType::Symbol && at(k).s == sym) return at(v);
  return nil();
}

const MNode& Marshal::get_int(const MNode& hash, int64_t key) const {
  for (const auto& [k, v] : hash.pairs)
    if (at(k).type == MType::Int && at(k).i == key) return at(v);
  return nil();
}

const MNode& Marshal::get_str(const MNode& hash, const char* key) const {
  for (const auto& [k, v] : hash.pairs)
    if (at(k).type == MType::String && at(k).s == key) return at(v);
  return nil();
}

const MNode& Marshal::item(const MNode& arr, size_t i) const {
  return i < arr.items.size() ? at(arr.items[i]) : nil();
}

}  // namespace pif::convert
