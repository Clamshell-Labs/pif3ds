#include "convert/ruby_literal.h"

#include "convert/limits.h"
#include "convert/ruby_lex.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>

namespace pif::convert {

bool RValue::operator==(const RValue& o) const {
  if (kind != o.kind) return false;
  switch (kind) {
    case Kind::Int: return i == o.i;
    case Kind::Str:
    case Kind::Sym: return s == o.s;
    case Kind::Array: return items == o.items;
    case Kind::Hash: return pairs == o.pairs;
    default: return true;
  }
}

const RValue* RValue::get(const char* sym) const {
  if (kind != Kind::Hash) return nullptr;
  for (const auto& kv : pairs)
    if (kv.first.kind == Kind::Sym && kv.first.s == sym) return &kv.second;
  return nullptr;
}

namespace {
std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) {
    switch (c) {
      case '\\': o += "\\\\"; break;
      case '\n': o += "\\n"; break;
      case '\t': o += "\\t"; break;
      case '\r': o += "\\r"; break;
      default: o += c;
    }
  }
  return o;
}
}  // namespace

std::string dump(const RValue& v) {
  using K = RValue::Kind;
  switch (v.kind) {
    case K::Nil: return "nil";
    case K::True: return "true";
    case K::False: return "false";
    case K::Int: return std::to_string(v.i);
    case K::Str: return "\"" + esc(v.s) + "\"";
    case K::Sym: return ":" + esc(v.s);
    case K::Array: {
      std::string o = "[";
      for (size_t k = 0; k < v.items.size(); ++k) o += (k ? "," : "") + dump(v.items[k]);
      return o + "]";
    }
    case K::Hash: {
      std::string o = "{";
      for (size_t k = 0; k < v.pairs.size(); ++k)
        o += (k ? "," : "") + dump(v.pairs[k].first) + "=>" + dump(v.pairs[k].second);
      return o + "}";
    }
  }
  return "";
}

namespace ruby {
namespace {

// ---- literal parser -----------------------------------------------------

bool parse_int(const std::string& text, int64_t* out) {
  std::string t;
  for (char c : text)
    if (c != '_') t += c;
  int base = 10;
  size_t k = 0;
  if (t.size() > 1 && t[0] == '0') {
    const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(t[1])));
    if (b == 'x') base = 16, k = 2;
    else if (b == 'b') base = 2, k = 2;
    else if (b == 'o') base = 8, k = 2;
    else if (b == 'd') base = 10, k = 2;
    else base = 8, k = 1;
  }
  if (k >= t.size()) return false;
  uint64_t v = 0;
  for (; k < t.size(); ++k) {
    const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(t[k])));
    const int d = std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : 99;
    if (d >= base) return false;
    if (v > (UINT64_MAX - static_cast<uint64_t>(d)) / static_cast<uint64_t>(base)) return false;
    v = v * static_cast<uint64_t>(base) + static_cast<uint64_t>(d);
  }
  if (v > static_cast<uint64_t>(INT64_MAX)) return false;
  *out = static_cast<int64_t>(v);
  return true;
}

class Parser {
 public:
  explicit Parser(const std::vector<Tok>& toks) : t_(toks) {}

  const Tok& at(size_t i) const { return t_[std::min(i, t_.size() - 1)]; }
  bool op(size_t i, const char* o) const { return at(i).t == T::Op && at(i).s == o; }
  bool kw(size_t i, const char* k) const { return at(i).t == T::Kw && at(i).s == k; }
  size_t skip_nl(size_t i) const {
    while (at(i).t == T::Newline) ++i;
    return i;
  }

  // Skips one expression: to the , or closing bracket at depth 0.
  size_t skip_expr(size_t i) const {
    int depth = 0;
    for (;; ++i) {
      const Tok& k = at(i);
      if (k.t == T::End) return i;
      if (k.t == T::Op) {
        if (k.s == "(" || k.s == "[" || k.s == "{") ++depth;
        else if (k.s == ")" || k.s == "]" || k.s == "}") {
          if (depth == 0) return i;
          --depth;
        } else if (k.s == "," && depth == 0) {
          return i;
        }
      } else if (k.t == T::Kw) {
        if (k.s == "do" || k.s == "case" || k.s == "begin" || k.s == "def" || k.s == "class" || k.s == "module" ||
            k.s == "for" || ((k.s == "if" || k.s == "unless" || k.s == "while" || k.s == "until") && k.vpos))
          ++depth;
        else if (k.s == "end")
          --depth;
      }
    }
  }

  // Skips to just past the ) matching an open ( already consumed.
  size_t skip_to_close(size_t i) const {
    int depth = 0;
    for (;; ++i) {
      const Tok& k = at(i);
      if (k.t == T::End) return i;
      if (k.t != T::Op) continue;
      if (k.s == "(" || k.s == "[" || k.s == "{") ++depth;
      else if (k.s == ")" || k.s == "]" || k.s == "}") {
        if (depth == 0) return i + 1;
        --depth;
      }
    }
  }

  static void hash_set(RValue* h, RValue k, RValue v) {
    for (auto& kv : h->pairs)
      if (kv.first == k) {
        kv.second = std::move(v);
        return;
      }
    h->pairs.emplace_back(std::move(k), std::move(v));
  }

  // Hash entries up to `close`; i just past the opening token.
  bool hash_body(size_t& i, const char* close, bool lenient, RValue* out) const {
    out->kind = RValue::Kind::Hash;
    for (;;) {
      i = skip_nl(i);
      if (op(i, close)) {
        ++i;
        return true;
      }
      const size_t entry = i;
      RValue key, val;
      bool ok = true;
      if (at(i).t == T::Label) {
        key.kind = RValue::Kind::Sym;
        key.s = at(i).s;
        ++i;
      } else if (at(i).t == T::StrLabel) {
        key.kind = RValue::Kind::Sym;
        key.s = at(i).s;
        ok = !at(i).interp;
        ++i;
      } else {
        ok = value(i, lenient, &key);
        if (ok) {
          i = skip_nl(i);
          ok = op(i, "=>");
          ++i;
        }
      }
      if (ok) ok = value(i, lenient, &val);
      if (ok) {
        i = skip_nl(i);
        ok = op(i, ",") || op(i, close);
      }
      if (!ok) {
        if (!lenient) return false;
        i = skip_expr(entry);
        if (at(i).t == T::End) return false;
      } else {
        hash_set(out, std::move(key), std::move(val));
      }
      if (op(i, ",")) {
        ++i;
      } else if (!op(i, close)) {
        return false;
      }
    }
  }

  bool value(size_t& i, bool lenient, RValue* out) const {
    if (depth_ >= kMaxLiteralDepth) return false;
    ++depth_;
    const bool ok = value_at(i, lenient, out);
    --depth_;
    return ok;
  }

  bool value_at(size_t& i, bool lenient, RValue* out) const {
    using K = RValue::Kind;
    i = skip_nl(i);
    const Tok& k = at(i);
    *out = RValue();
    switch (k.t) {
      case T::Int:
        out->kind = K::Int;
        ++i;
        return parse_int(k.s, &out->i);
      case T::Str:
        if (k.interp) return false;
        out->kind = K::Str;
        out->s = k.s;
        ++i;
        return true;
      case T::DSym:
        if (k.interp) return false;
        out->kind = K::Sym;
        out->s = k.s;
        ++i;
        return true;
      case T::Sym:
        out->kind = K::Sym;
        out->s = k.s;
        ++i;
        return true;
      case T::Kw:
        ++i;
        if (k.s == "true") out->kind = K::True;
        else if (k.s == "false") out->kind = K::False;
        else if (k.s == "nil") out->kind = K::Nil;
        else return false;
        return true;
      case T::Ident:
        if ((k.s == "_INTL" || k.s == "_I") && op(i + 1, "(") && !at(i + 1).sp) {
          i += 2;
          if (!value(i, lenient, out)) return false;
          i = skip_nl(i);
          if (op(i, ")")) {
            ++i;
            return true;
          }
          if (!op(i, ",")) return false;
          i = skip_to_close(i + 1);
          return true;
        }
        return false;
      case T::Op:
        if (k.s == "-") {
          ++i;
          if (!value(i, lenient, out)) return false;
          if (out->kind == K::Int) {
            out->i = -out->i;
            return true;
          }
          return out->kind == K::Str;
        }
        if (k.s == "[") {
          ++i;
          out->kind = K::Array;
          for (;;) {
            i = skip_nl(i);
            if (op(i, "]")) {
              ++i;
              return true;
            }
            RValue e;
            if (!value(i, lenient, &e)) return false;
            out->items.push_back(std::move(e));
            i = skip_nl(i);
            if (op(i, ",")) ++i;
            else if (!op(i, "]")) return false;
          }
        }
        if (k.s == "{") {
          ++i;
          return hash_body(i, "}", lenient, out);
        }
        if (k.s == "(") {
          ++i;
          if (!value(i, lenient, out)) return false;
          i = skip_nl(i);
          if (!op(i, ")")) return false;
          ++i;
          return true;
        }
        return false;
      default:
        return false;
    }
  }

  // After the right-hand side of `NAME = value`: does the statement end here?
  bool statement_ends(size_t i) const {
    const Tok& k = at(i);
    if (k.t == T::End) return true;
    if (k.t == T::Newline) {
      const size_t n = skip_nl(i);
      return !(op(n, ".") || op(n, "&."));
    }
    if (k.t == T::Op) return k.s == ";" || k.s == ")" || k.s == "}" || k.s == "]";
    if (k.t == T::Kw)
      return k.s == "end" || k.s == "if" || k.s == "unless" || k.s == "while" || k.s == "until" || k.s == "and" ||
             k.s == "or";
    return false;
  }

  // Token i is a constant being assigned with plain `=`.
  bool is_assign(size_t i) const {
    if (at(i).t != T::Const || !op(i + 1, "=")) return false;
    if (i == 0) return true;
    const Tok& p = t_[i - 1];
    return !(p.t == T::Op && (p.s == "." || p.s == "&." || p.s == "::" || p.s == "," || p.s == "*"));
  }

  bool rhs(size_t i, RValue* out) const {  // i = index of the constant
    size_t j = i + 2;
    return value(j, false, out) && statement_ends(j);
  }

  // Matches `<receiver...>.<method>(` at i; returns the index just past "(".
  size_t call_at(size_t i, const std::vector<std::string>& receiver, const std::string& method) const {
    if (receiver.empty() || at(i).t != T::Const || at(i).s != receiver[0]) return 0;
    if (i > 0) {
      const Tok& p = t_[i - 1];
      if (p.t == T::Op && (p.s == "." || p.s == "&.")) return 0;
      if (p.t == T::Op && p.s == "::" && i > 1 &&
          (t_[i - 2].t == T::Const || t_[i - 2].t == T::Ident || (t_[i - 2].t == T::Op && t_[i - 2].s == ")")))
        return 0;
    }
    size_t j = i + 1;
    for (size_t r = 1; r < receiver.size(); ++r) {
      if (!op(j, "::") || at(j + 1).t != T::Const || at(j + 1).s != receiver[r]) return 0;
      j += 2;
    }
    if (!(op(j, ".") || op(j, "&.") || op(j, "::"))) return 0;
    if (at(j + 1).t != T::Ident || at(j + 1).s != method) return 0;
    if (!op(j + 2, "(") || at(j + 2).sp) return 0;
    return j + 3;
  }

  bool first_arg(size_t i, bool lenient, RValue* out) const {
    i = skip_nl(i);
    if (op(i, ")") || at(i).t == T::End) return false;
    if (at(i).t == T::Label || at(i).t == T::StrLabel) return hash_body(i, ")", false, out);
    if (!value(i, lenient, out)) return false;
    i = skip_nl(i);
    return op(i, ",") || op(i, ")");
  }

 private:
  const std::vector<Tok>& t_;
  mutable int depth_ = 0;
};

}  // namespace

bool constant(const std::string& src, const std::string& name, bool* found, RValue* out) {
  const std::vector<Tok> toks = lex(src);
  Parser p(toks);
  for (size_t i = 0; i < toks.size(); ++i) {
    if (toks[i].t == T::Const && toks[i].s == name && p.is_assign(i)) {
      *found = true;
      return p.rhs(i, out);
    }
  }
  *found = false;
  return false;
}

bool call_args(const std::string& src, const std::vector<std::string>& receiver, const std::string& method,
               bool lenient, std::vector<RValue>* out) {
  const std::vector<Tok> toks = lex(src);
  Parser p(toks);
  for (size_t i = 0; i < toks.size(); ++i) {
    const size_t a = p.call_at(i, receiver, method);
    if (!a) continue;
    RValue v;
    if (!p.first_arg(a, lenient, &v)) return false;
    out->push_back(std::move(v));
  }
  return true;
}

}  // namespace ruby

bool ScriptLiterals::load(const GameFiles& files) {
  using namespace ruby;
  std::vector<std::string> paths;
  for (const std::string& f : files.list_recursive("Data/Scripts"))
    if (f.size() > 3 && f.compare(f.size() - 3, 3, ".rb") == 0) paths.push_back(f);
  std::sort(paths.begin(), paths.end());
  constants_.clear();
  tables_.clear();
  std::vector<uint8_t> buf;
  for (const std::string& path : paths) {
    if (!files.read(path, buf)) return false;
    const std::string src(buf.begin(), buf.end());
    const std::vector<Tok> toks = lex(src);
    Parser p(toks);
    std::map<std::string, bool> seen;  // first assignment of each name in this file decides
    for (size_t i = 0; i < toks.size(); ++i) {
      const Tok& k = toks[i];
      if (k.t == T::Const && p.is_assign(i)) {
        if (seen.count(k.s)) continue;
        seen[k.s] = true;
        if (constants_.count(k.s)) continue;
        RValue v;
        if (p.rhs(i, &v)) constants_[k.s] = std::move(v);
      } else if (k.t == T::Const && k.s == "GameData" && p.op(i + 1, "::") && p.at(i + 2).t == T::Const) {
        const std::string name = p.at(i + 2).s;
        const size_t a = p.call_at(i, {"GameData", name}, "register");
        if (!a || src.find("GameData::" + name + ".register") == std::string::npos) continue;
        Table& t = tables_[name];
        for (int lenient = 0; lenient < 2; ++lenient) {
          RValue v;
          if (p.first_arg(a, lenient != 0, &v)) t.rows[lenient].push_back(std::move(v));
          else t.ok[lenient] = false;
        }
      }
    }
  }
  return true;
}

const RValue* ScriptLiterals::constant(const std::string& name) const {
  auto it = constants_.find(name);
  return it == constants_.end() ? nullptr : &it->second;
}

bool ScriptLiterals::table(const std::string& name, bool lenient, std::vector<RValue>* out) const {
  out->clear();
  auto it = tables_.find(name);
  if (it == tables_.end()) return true;
  if (!it->second.ok[lenient ? 1 : 0]) return false;
  *out = it->second.rows[lenient ? 1 : 0];
  return true;
}

std::vector<std::string> ScriptLiterals::table_names() const {
  std::vector<std::string> out;
  for (const auto& kv : tables_) out.push_back(kv.first);
  return out;
}

}  // namespace pif::convert
