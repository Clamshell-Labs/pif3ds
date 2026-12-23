#include "convert/marshal_scan.h"

#include <cmath>
#include <cstdlib>

namespace pif::convert {

namespace {
constexpr int kMaxDepth = 64;
}

uint8_t MarshalScan::byte(Cursor& c) const {
  if (c.bad || c.at >= n_) {
    c.bad = true;
    return 0;
  }
  return p_[c.at++];
}

int64_t MarshalScan::fixnum(Cursor& c) const {
  const int s = static_cast<int8_t>(byte(c));
  if (s == 0) return 0;
  if (s > 4) return s - 5;
  if (s < -4) return s + 5;
  int64_t v = s > 0 ? 0 : -1;
  for (int k = 0; k < std::abs(s); ++k) {
    v &= ~(int64_t{0xFF} << (8 * k));
    v |= static_cast<int64_t>(byte(c)) << (8 * k);
  }
  return v;
}

std::string_view MarshalScan::bytes(Cursor& c) const {
  const int64_t len = fixnum(c);
  if (c.bad || len < 0 || static_cast<uint64_t>(len) > n_ - c.at) {
    c.bad = true;
    return {};
  }
  const std::string_view s(reinterpret_cast<const char*>(p_ + c.at), static_cast<size_t>(len));
  c.at += static_cast<size_t>(len);
  return s;
}

std::string_view MarshalScan::symbol(Cursor& c, std::vector<std::string_view>* add) const {
  const uint8_t t = byte(c);
  if (t == ':') {
    const std::string_view s = bytes(c);
    if (add && !c.bad) add->push_back(s);
    return s;
  }
  if (t == ';') {
    const int64_t k = fixnum(c);
    if (!c.bad && k >= 0 && static_cast<uint64_t>(k) < symbols_.size()) return symbols_[static_cast<size_t>(k)];
  }
  c.bad = true;
  return {};
}

void MarshalScan::skip(Cursor& c, int depth, bool record) {
  if (depth > kMaxDepth) c.bad = true;
  if (c.bad) return;
  const size_t at = c.at;
  auto* syms = record ? &symbols_ : nullptr;
  auto object = [&] {
    if (record) objects_.push_back(static_cast<uint32_t>(at));
  };
  auto count = [&]() -> int64_t {
    const int64_t k = fixnum(c);
    // Every element takes at least a byte.
    if (k < 0 || static_cast<uint64_t>(k) > n_ - c.at) c.bad = true;
    return c.bad ? 0 : k;
  };
  auto pairs = [&] {
    for (int64_t k = count(); k > 0 && !c.bad; --k) {
      symbol(c, syms);
      skip(c, depth + 1, record);
    }
  };
  switch (byte(c)) {
    case '0': case 'T': case 'F': break;
    case 'i': fixnum(c); break;
    case '@': {
      const int64_t k = fixnum(c);
      if (k < 0 || static_cast<uint64_t>(k) >= objects_.size()) c.bad = true;
      break;
    }
    case ':': case ';':
      --c.at;
      symbol(c, syms);
      break;
    case 'f': case '"': object(); bytes(c); break;
    case 'l': {
      object();
      byte(c);
      const int64_t k = fixnum(c);
      if (k < 0 || static_cast<uint64_t>(k) > (n_ - c.at) / 2) c.bad = true;
      else c.at += static_cast<size_t>(k) * 2;
      break;
    }
    case '[':
      object();
      for (int64_t k = count(); k > 0 && !c.bad; --k) skip(c, depth + 1, record);
      break;
    case 'o': object(); symbol(c, syms); pairs(); break;
    case 'I': skip(c, depth + 1, record); pairs(); break;
    case 'C': symbol(c, syms); skip(c, depth + 1, record); break;
    case 'u': symbol(c, syms); bytes(c); object(); break;
    default: c.bad = true;  // nothing else is in the files this is for
  }
}

bool MarshalScan::open(const uint8_t* data, size_t size) {
  *this = MarshalScan{};
  if (size < 3 || size > UINT32_MAX || data[0] != 4 || data[1] != 8) return false;
  p_ = data;
  n_ = size;
  Cursor c{2};
  skip(c, 0, true);
  if (c.bad) return false;
  root_ = 2;
  return true;
}

size_t MarshalScan::next(size_t at) const {
  Cursor c{at};
  const_cast<MarshalScan*>(this)->skip(c, 0, false);
  return c.bad ? n_ : c.at;
}

size_t MarshalScan::resolve(Ref v) const {
  for (int hops = 0; v && v < n_ && hops < 8; ++hops) {
    Cursor c{v + 1};
    switch (p_[v]) {
      case '@': {
        const int64_t k = fixnum(c);
        if (k < 0 || static_cast<uint64_t>(k) >= objects_.size()) return 0;
        v = objects_[static_cast<size_t>(k)];
        break;
      }
      case 'I': v = v + 1; break;
      case 'C': symbol(c, nullptr); v = c.bad ? 0 : c.at; break;
      default: return v;
    }
  }
  return 0;
}

std::vector<MarshalScan::Ref> MarshalScan::items(Ref v) const {
  std::vector<Ref> out;
  v = resolve(v);
  if (!v || p_[v] != '[') return out;
  Cursor c{v + 1};
  const int64_t n = fixnum(c);
  for (int64_t k = 0; k < n && c.at < n_; ++k) {
    out.push_back(c.at);
    c.at = next(c.at);
  }
  return out;
}

MarshalScan::Ref MarshalScan::ivar(Ref v, std::string_view name) const {
  // Of an object, or of the wrapper around an Array's subclass. A link leads to
  // the value inside that wrapper: these files link no such thing.
  if (!v || v >= n_) return 0;
  if (p_[v] == '@') v = resolve(v);
  if (!v) return 0;
  Cursor c{v + 1};
  if (p_[v] == 'I') c.at = next(v + 1);
  else if (p_[v] == 'o') symbol(c, nullptr);
  else return 0;
  for (int64_t k = fixnum(c); k > 0 && !c.bad && c.at < n_; --k) {
    std::string_view key = symbol(c, nullptr);
    if (!key.empty() && key[0] == '@') key.remove_prefix(1);
    if (key == name) return c.bad ? 0 : c.at;
    c.at = next(c.at);
  }
  return 0;
}

double MarshalScan::number(Ref v, double none) const {
  v = resolve(v);
  if (!v) return none;
  Cursor c{v + 1};
  if (p_[v] == 'i') return static_cast<double>(fixnum(c));
  if (p_[v] != 'f') return none;
  const double d = std::strtod(std::string(bytes(c)).c_str(), nullptr);
  return std::isfinite(d) ? d : none;
}

int MarshalScan::integer(Ref v, int none) const {
  const double d = number(v, none);
  return static_cast<int>(std::lround(d < -1e6 ? -1e6 : d > 1e6 ? 1e6 : d));
}

std::string MarshalScan::text(Ref v) const {
  v = resolve(v);
  if (!v) return "";
  Cursor c{v + 1};
  if (p_[v] == '"') return std::string(bytes(c));
  if (p_[v] == ':' || p_[v] == ';') {
    c.at = v;
    return std::string(symbol(c, nullptr));
  }
  return "";
}

std::string_view MarshalScan::dump(Ref v) const {
  v = resolve(v);
  if (!v || p_[v] != 'u') return {};
  Cursor c{v + 1};
  symbol(c, nullptr);
  return bytes(c);
}

}  // namespace pif::convert
