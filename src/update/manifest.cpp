#include "update/manifest.h"

#include <cstdio>
#include <cstdlib>

namespace pif::update {

namespace {

// Just enough JSON for update.json: objects, strings, numbers, literals, and
// arrays skipped whole. Fields are read from the top level and from "cia".
class Reader {
 public:
  Reader(const std::string& s, Manifest* m) : s_(s), m_(m) {}
  bool run(std::string* err) {
    ws();
    if (!object("")) {
      *err = "update.json: bad JSON near byte " + std::to_string(i_);
      return false;
    }
    ws();
    if (i_ != s_.size()) {
      *err = "update.json: trailing data";
      return false;
    }
    return true;
  }
  bool have_version = false, have_size = false;

 private:
  void ws() {
    while (i_ < s_.size() && (s_[i_] == ' ' || s_[i_] == '\n' || s_[i_] == '\r' || s_[i_] == '\t')) ++i_;
  }
  bool eat(char c) {
    ws();
    if (i_ < s_.size() && s_[i_] == c) {
      ++i_;
      return true;
    }
    return false;
  }
  bool string(std::string* out) {
    ws();
    if (i_ >= s_.size() || s_[i_] != '"') return false;
    ++i_;
    out->clear();
    while (i_ < s_.size()) {
      const char c = s_[i_++];
      if (c == '"') return true;
      if (c != '\\') {
        *out += c;
        continue;
      }
      if (i_ >= s_.size()) return false;
      const char e = s_[i_++];
      switch (e) {
        case 'n': *out += '\n'; break;
        case 't': *out += '\t'; break;
        case 'r': break;
        case 'b': case 'f': break;
        case 'u': {
          if (i_ + 4 > s_.size()) return false;
          const unsigned cp = static_cast<unsigned>(std::strtoul(s_.substr(i_, 4).c_str(), nullptr, 16));
          i_ += 4;
          if (cp < 0x80) {
            *out += static_cast<char>(cp);
          } else if (cp < 0x800) {
            *out += static_cast<char>(0xC0 | (cp >> 6));
            *out += static_cast<char>(0x80 | (cp & 0x3F));
          } else {  // surrogate pairs are not needed for release notes; kept as-is
            *out += static_cast<char>(0xE0 | (cp >> 12));
            *out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            *out += static_cast<char>(0x80 | (cp & 0x3F));
          }
          break;
        }
        default: *out += e;
      }
    }
    return false;
  }
  bool number(double* out) {
    ws();
    const char* begin = s_.c_str() + i_;
    char* end = nullptr;
    *out = std::strtod(begin, &end);
    if (end == begin) return false;
    i_ += static_cast<size_t>(end - begin);
    return true;
  }
  bool value(const std::string& path) {
    ws();
    if (i_ >= s_.size()) return false;
    const char c = s_[i_];
    if (c == '{') return object(path);
    if (c == '[') {
      ++i_;
      if (eat(']')) return true;
      do {
        if (!value("")) return false;
      } while (eat(','));
      return eat(']');
    }
    if (c == '"') {
      std::string v;
      if (!string(&v)) return false;
      if (path == "version") have_version = parse_version(v, &m_->version);
      else if (path == "notes") m_->notes = v;
      else if (path == "cia.name") m_->cia_name = v;
      else if (path == "cia.sha256") m_->cia_sha256 = v;
      return true;
    }
    for (const char* lit : {"true", "false", "null"}) {
      const std::string l(lit);
      if (s_.compare(i_, l.size(), l) == 0) {
        i_ += l.size();
        return true;
      }
    }
    double d = 0;
    if (!number(&d)) return false;
    if (path == "min_data_format") m_->min_data_format = static_cast<int>(d);
    if (path == "cia.size" && d >= 0) {
      m_->cia_size = static_cast<uint64_t>(d);
      have_size = true;
    }
    return true;
  }
  bool object(const std::string& path) {
    if (!eat('{')) return false;
    if (eat('}')) return true;
    do {
      std::string key;
      if (!string(&key) || !eat(':')) return false;
      if (!value(path.empty() ? key : path + "." + key)) return false;
    } while (eat(','));
    return eat('}');
  }

  const std::string& s_;
  Manifest* m_;
  size_t i_ = 0;
};

bool is_hex64(const std::string& s) {
  if (s.size() != 64) return false;
  for (char c : s)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  return true;
}

}  // namespace

std::string Version::str() const {
  char b[32];
  std::snprintf(b, sizeof b, "%d.%d.%d", major, minor, micro);
  return b;
}

bool parse_version(const std::string& s, Version* out) {
  const char* p = s.c_str();
  if (*p == 'v' || *p == 'V') ++p;
  int v[3];
  for (int i = 0; i < 3; ++i) {
    if (*p < '0' || *p > '9') return false;
    char* end = nullptr;
    const long n = std::strtol(p, &end, 10);
    if (n < 0 || n > 63) return false;
    v[i] = static_cast<int>(n);
    p = end;
    if (i < 2) {
      if (*p != '.') return false;
      ++p;
    }
  }
  if (*p != '\0' || v[2] > 15) return false;
  out->major = v[0];
  out->minor = v[1];
  out->micro = v[2];
  return true;
}

bool parse_manifest(const std::string& json, Manifest* out, std::string* err) {
  Manifest m;
  Reader r(json, &m);
  if (!r.run(err)) return false;
  if (!r.have_version) {
    *err = "update.json: missing or bad version";
    return false;
  }
  if (m.cia_name.empty() || m.cia_name.find('/') != std::string::npos || !r.have_size || m.cia_size == 0) {
    *err = "update.json: missing or bad cia name or size";
    return false;
  }
  for (char& c : m.cia_sha256) c = static_cast<char>(c >= 'A' && c <= 'F' ? c + 32 : c);
  if (!is_hex64(m.cia_sha256)) {
    *err = "update.json: bad cia sha256";
    return false;
  }
  *out = m;
  return true;
}

std::string download_url(const Manifest& m) {
  return "https://github.com/clamshell-labs/pif3ds/releases/download/v" + m.version.str() + "/" + m.cia_name;
}

}  // namespace pif::update
