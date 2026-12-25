#include "convert/script_compiler.h"

#include <algorithm>
#include <cctype>
#include <regex>
#include <set>

#include "convert/limits.h"
#include "convert/ruby_lex.h"
#include "core/symbol.h"

namespace pif::convert {

using ruby::T;
using ruby::Tok;

// Ripper-shaped nodes (see script_compiler.rb for the shapes it walks).
enum class K : uint8_t {
  Int, Float, Str, Sym, DSym, VarRef, ConstPath, Paren, Binary, Unary, Aref, Ifop, MethodAddArg, Fcall, Vcall,
  Call, Command, CommandCall, Array, Assign, OpAssign, If, Unless, Elsif, Else, IfMod, UnlessMod, ArefField,
  VarField, Field, Body, Args
};
enum class V : uint8_t { None, Kw, IVar, GVar, Const, Ident, CVar };

struct ScriptCompiler::Node {
  K k;
  V v = V::None;
  bool interp = false;   // Str/DSym
  bool call_paren = false;  // Call: recv.()
  std::string s;         // literal text, name, operator
  std::vector<int> kids;
};

namespace {

constexpr int kLocalBase = 4064;
constexpr int kMaxLocals = 32;

const char* const kSymbolModules[] = {"PBItems", "PBSpecies", "PBTrainers", "PBMoves", "PBTypes", "PBAbilities", "Input"};

struct NativeInfo {
  const char* name;
  int lo, hi;
};
const NativeInfo kNativeTable[] = {
#define PIF_CNATIVE(name, lo, hi) {name, lo, hi},
#include "convert/natives_table.inc"
#undef PIF_CNATIVE
};
int native_id(const std::string& name) {
  for (size_t i = 0; i < sizeof kNativeTable / sizeof *kNativeTable; ++i)
    if (name == kNativeTable[i].name) return static_cast<int>(i);
  return -1;
}

bool binop(const std::string& op, Op* out) {
  static const std::pair<const char*, Op> kOps[] = {{"==", Op::Eq}, {"!=", Op::Ne}, {"<", Op::Lt}, {"<=", Op::Le},
                                                    {">", Op::Gt},  {">=", Op::Ge}, {"+", Op::Add}, {"-", Op::Sub},
                                                    {"*", Op::Mul}, {"/", Op::Div}, {"%", Op::Mod}};
  for (const auto& p : kOps)
    if (op == p.first) {
      *out = p.second;
      return true;
    }
  return false;
}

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
  int64_t v = 0;
  for (; k < t.size(); ++k) {
    const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(t[k])));
    const int d = std::isdigit(static_cast<unsigned char>(c)) ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : 99;
    if (d >= base || v > (INT64_MAX - d) / base) return false;
    v = v * base + d;
  }
  *out = v;
  return true;
}

// Ripper keeps string source text; undo the escapes the game's scripts use.
std::string unescape(const std::string& s) {
  std::string o;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '\\' && i + 1 < s.size()) {
      const char c = s[i + 1];
      switch (c) {
        case 'n': o += '\n'; break;
        case 't': o += '\t'; break;
        case '\\': o += '\\'; break;
        case '"': o += '"'; break;
        case '\'': o += '\''; break;
        default: o += '\\'; o += c;
      }
      ++i;
    } else {
      o += s[i];
    }
  }
  return o;
}

// ---- parser ---------------------------------------------------------------

using Node = ScriptCompiler::Node;

class Parser {
 public:
  Parser(const std::vector<Tok>& t, std::vector<Node>* nodes) : t_(t), n_(*nodes) {}

  bool program(std::vector<int>* out) {
    if (!stmts(out, [](const Parser&) { return false; })) return false;
    return at().t == T::End;
  }

 private:
  const std::vector<Tok>& t_;
  std::vector<Node>& n_;
  size_t p_ = 0;
  std::set<std::string> locals_;
  bool cmd_ok_ = false;
  int depth_ = 0;

  const Tok& at(size_t k = 0) const { return t_[std::min(p_ + k, t_.size() - 1)]; }
  bool op(const char* s, size_t k = 0) const { return at(k).t == T::Op && at(k).s == s; }
  bool kw(const char* s, size_t k = 0) const { return at(k).t == T::Kw && at(k).s == s; }
  bool end_of_stmt() const { return at().t == T::Newline || at().t == T::End || op(";"); }
  void skip_nl() {
    while (at().t == T::Newline) ++p_;
  }
  int add(K k, std::string s = {}, std::vector<int> kids = {}, V v = V::None) {
    Node n;
    n.k = k;
    n.s = std::move(s);
    n.kids = std::move(kids);
    n.v = v;
    n_.push_back(std::move(n));
    return static_cast<int>(n_.size()) - 1;
  }

  template <class Stop>
  bool stmts(std::vector<int>* out, Stop stop) {
    for (;;) {
      while (at().t == T::Newline || op(";")) ++p_;
      if (at().t == T::End || stop(*this)) return true;
      int s;
      if (!stmt(&s)) return false;
      out->push_back(s);
      if (!(end_of_stmt() || stop(*this))) return false;
    }
  }

  bool stmt(int* out) {
    if (!expr_stmt(out)) return false;
    for (;;) {
      if (kw("if") || kw("unless")) {
        const bool unless = kw("unless");
        ++p_;
        int c;
        if (!expr_stmt(&c)) return false;
        *out = add(unless ? K::UnlessMod : K::IfMod, "", {c, *out});
      } else if (kw("while") || kw("until") || kw("rescue")) {
        return false;
      } else {
        return true;
      }
    }
  }

  bool expr_stmt(int* out) {
    if (!not_expr(out)) return false;
    while (kw("and") || kw("or")) {
      const std::string o = at().s;
      ++p_;
      skip_nl();
      int r;
      if (!not_expr(&r)) return false;
      *out = add(K::Binary, o, {*out, r});
    }
    return true;
  }

  bool not_expr(int* out) {
    if (kw("not")) {
      ++p_;
      int e;
      if (!not_expr(&e)) return false;
      *out = add(K::Unary, "not", {e});
      return true;
    }
    return command_or_arg(out);
  }

  // The lhs of an assignment as a Ripper *_field node.
  bool lvalue(int n, int* out) {
    Node& x = n_[static_cast<size_t>(n)];
    switch (x.k) {
      case K::Vcall:
        if (x.s.empty() || x.s.back() == '?' || x.s.back() == '!') return false;
        locals_.insert(x.s);
        *out = add(K::VarField, x.s, {}, V::Ident);
        return true;
      case K::VarRef:
        if (x.v == V::Kw) return false;
        if (x.v == V::Ident) locals_.insert(x.s);
        *out = add(K::VarField, x.s, {}, x.v);
        return true;
      case K::Aref:
        *out = add(K::ArefField, "", x.kids);
        return true;
      case K::Call:
        if (x.call_paren) return false;
        *out = add(K::Field, x.s, {x.kids[0]});
        return true;
      default:
        return false;
    }
  }

  bool command_or_arg(int* out) {
    cmd_ok_ = true;
    int lhs;
    if (!arg(&lhs)) return false;
    cmd_ok_ = false;
    const K k = n_[static_cast<size_t>(lhs)].k;
    if (k == K::Command || k == K::CommandCall) {
      *out = lhs;
      return true;
    }
    if (op("=")) {
      int target;
      if (!lvalue(lhs, &target)) return false;
      ++p_;
      skip_nl();
      int rhs;
      if (!command_or_arg(&rhs)) return false;
      *out = add(K::Assign, "", {target, rhs});
      return true;
    }
    static const char* const kOpAssign[] = {"+=", "-=", "*=", "/=", "%=", "**=", "||=", "&&=", "|=", "&=", "^=", "<<=", ">>="};
    for (const char* oa : kOpAssign) {
      if (!op(oa)) continue;
      int target;
      if (!lvalue(lhs, &target)) return false;
      ++p_;
      skip_nl();
      int rhs;
      if (!command_or_arg(&rhs)) return false;
      *out = add(K::OpAssign, oa, {target, rhs});
      return true;
    }
    *out = lhs;
    return true;
  }

  bool arg(int* out) { return ternary(out); }

  bool ternary(int* out) {
    if (!range(out)) return false;
    if (!op("?")) return true;
    ++p_;
    skip_nl();
    int a, b;
    if (!ternary(&a)) return false;
    skip_nl();
    if (!op(":")) return false;
    ++p_;
    skip_nl();
    if (!ternary(&b)) return false;
    *out = add(K::Ifop, "", {*out, a, b});
    return true;
  }

  bool range(int* out) {
    if (!oror(out)) return false;
    return !(op("..") || op("..."));
  }

  template <class Next>
  bool left_assoc(int* out, std::initializer_list<const char*> ops, Next next) {
    if (!(this->*next)(out)) return false;
    for (;;) {
      const char* hit = nullptr;
      for (const char* o : ops)
        if (op(o)) hit = o;
      if (!hit) return true;
      ++p_;
      skip_nl();
      int r;
      if (!(this->*next)(&r)) return false;
      *out = add(K::Binary, hit, {*out, r});
    }
  }

  bool oror(int* out) { return left_assoc(out, {"||"}, &Parser::andand); }
  bool andand(int* out) { return left_assoc(out, {"&&"}, &Parser::equality); }
  bool equality(int* out) {
    if (!comparison(out)) return false;
    for (const char* o : {"==", "!=", "=~", "!~", "===", "<=>"}) {
      if (!op(o)) continue;
      ++p_;
      skip_nl();
      int r;
      if (!comparison(&r)) return false;
      *out = add(K::Binary, o, {*out, r});
      for (const char* o2 : {"==", "!=", "=~", "!~", "===", "<=>"})
        if (op(o2)) return false;  // non-associative
      return true;
    }
    return true;
  }
  bool comparison(int* out) { return left_assoc(out, {"<", "<=", ">", ">="}, &Parser::bor); }
  bool bor(int* out) { return left_assoc(out, {"|", "^"}, &Parser::band); }
  bool band(int* out) { return left_assoc(out, {"&"}, &Parser::shift); }
  bool shift(int* out) { return left_assoc(out, {"<<", ">>"}, &Parser::additive); }
  bool additive(int* out) { return left_assoc(out, {"+", "-"}, &Parser::mult); }
  bool mult(int* out) { return left_assoc(out, {"*", "/", "%"}, &Parser::uminus); }

  bool uminus(int* out) {
    if (op("-")) {
      ++p_;
      int e;
      if (!pow(&e)) return false;
      *out = add(K::Unary, "-@", {e});
      return true;
    }
    return pow(out);
  }

  bool pow(int* out) {
    if (!bang(out)) return false;
    if (!op("**")) return true;
    ++p_;
    skip_nl();
    int r;
    if (!uminus(&r)) return false;
    *out = add(K::Binary, "**", {*out, r});
    return true;
  }

  bool bang(int* out) {
    for (const char* u : {"!", "~", "+"}) {
      if (!op(u)) continue;
      ++p_;
      int e;
      if (!bang(&e)) return false;
      *out = add(K::Unary, std::string(u) == "+" ? "+@" : u, {e});
      return true;
    }
    if (op("-")) return uminus(out);
    return postfix(out);
  }

  // Could the token at k start a command argument (`foo 1`, `foo -1`, `foo (x)`)?
  bool starts_command_arg(size_t k) const {
    const Tok& x = at(k);
    switch (x.t) {
      case T::Newline:
      case T::End: return false;
      case T::Str: return true;
      case T::Int: case T::Float: case T::XStr: case T::Sym: case T::DSym: case T::Regex: case T::Words:
      case T::Char: case T::IVar: case T::GVar: case T::Const: case T::Ident: case T::Label: case T::StrLabel:
        return x.sp;
      case T::Kw:
        return x.sp && (x.s == "nil" || x.s == "true" || x.s == "false" || x.s == "self" || x.s == "not" ||
                        x.s == "defined?" || x.s == "__FILE__" || x.s == "__LINE__" || x.s == "super" || x.s == "yield");
      case T::Op:
        if (!x.sp) return false;
        if (x.s == "(" || x.s == "[" || x.s == "!") return true;
        if (x.s == "-" || x.s == "+" || x.s == "*" || x.s == "&" || x.s == "**" || x.s == "::" || x.s == "~" ||
            x.s == "->")
          return !at(k + 1).sp && at(k + 1).t != T::Newline;
        return false;
    }
    return false;
  }

  bool command_args(int* out) {
    std::vector<int> args;
    for (;;) {
      if (at().t == T::Label || at().t == T::StrLabel || op("*") || op("&") || op("**")) return false;
      cmd_ok_ = true;
      int a;
      if (!arg(&a)) return false;
      cmd_ok_ = false;
      args.push_back(a);
      if (!op(",")) break;
      ++p_;
      skip_nl();
    }
    *out = add(K::Args, "", std::move(args));
    return true;
  }

  // ( args ) right after a method name.
  bool paren_args(int* out) {
    ++p_;  // (
    skip_nl();
    std::vector<int> args;
    while (!op(")")) {
      if (at().t == T::Label || at().t == T::StrLabel || op("*") || op("&") || op("**")) return false;
      cmd_ok_ = true;
      int a;
      if (!arg(&a)) return false;
      cmd_ok_ = false;
      args.push_back(a);
      skip_nl();
      if (op(",")) {
        ++p_;
        skip_nl();
      } else if (!op(")")) {
        return false;
      }
    }
    ++p_;
    *out = add(K::Args, "", std::move(args));
    return true;
  }

  // [ items ] (array literal or index arguments).
  bool bracket_items(std::vector<int>* items) {
    ++p_;  // [
    skip_nl();
    while (!op("]")) {
      if (at().t == T::Label || at().t == T::StrLabel || op("*") || op("&") || op("**")) return false;
      int a;
      cmd_ok_ = false;
      if (!arg(&a)) return false;
      items->push_back(a);
      skip_nl();
      if (op(",")) {
        ++p_;
        skip_nl();
      } else if (!op("]")) {
        return false;
      }
    }
    ++p_;
    return true;
  }

  bool postfix(int* out) {
    const bool chain_cmd = cmd_ok_;
    cmd_ok_ = false;
    if (!primary(out, chain_cmd)) return false;
    for (;;) {
      if (n_[static_cast<size_t>(*out)].k == K::Command || n_[static_cast<size_t>(*out)].k == K::CommandCall) return true;
      size_t nl = 0;
      while (at(nl).t == T::Newline) ++nl;
      if (nl && (op(".", nl) || op("&.", nl))) p_ += nl;
      if (op(".") || op("&.")) {
        ++p_;
        skip_nl();
        if (op("(")) {  // recv.()
          int call = add(K::Call, "call", {*out});
          n_[static_cast<size_t>(call)].call_paren = true;
          int args;
          if (!paren_args(&args)) return false;
          *out = add(K::MethodAddArg, "", {call, args});
          continue;
        }
        if (at().t != T::Ident && at().t != T::Const && at().t != T::Kw) return false;
        const std::string meth = at().s;
        ++p_;
        if (op("(") && !at().sp) {
          const int call = add(K::Call, meth, {*out});
          int args;
          if (!paren_args(&args)) return false;
          *out = add(K::MethodAddArg, "", {call, args});
        } else if (chain_cmd && starts_command_arg(0)) {
          int args;
          if (!command_args(&args)) return false;
          *out = add(K::CommandCall, meth, {*out, args});
        } else {
          *out = add(K::Call, meth, {*out});
        }
        continue;
      }
      if (op("::")) {
        ++p_;
        if (at().t == T::Const && !(op("(", 1) && !at(1).sp)) {
          *out = add(K::ConstPath, at().s, {*out});
          ++p_;
          continue;
        }
        if (at().t != T::Ident && at().t != T::Const) return false;
        const std::string meth = at().s;
        ++p_;
        const int call = add(K::Call, meth, {*out});
        if (op("(") && !at().sp) {
          int args;
          if (!paren_args(&args)) return false;
          *out = add(K::MethodAddArg, "", {call, args});
        } else {
          *out = call;
        }
        continue;
      }
      if (op("[") && !at().sp) {
        std::vector<int> items;
        if (!bracket_items(&items)) return false;
        const int args = add(K::Args, "", std::move(items));
        *out = add(K::Aref, "", {*out, args});
        continue;
      }
      if (op("{") || kw("do")) return false;  // blocks
      return true;
    }
  }

  bool if_expr(int* out) {
    const bool unless = kw("unless");
    ++p_;
    int cond;
    if (!expr_stmt(&cond)) return false;
    if (kw("then")) ++p_;
    else if (!end_of_stmt()) return false;
    std::vector<int> body;
    auto stop = [](const Parser& p) { return p.kw("elsif") || p.kw("else") || p.kw("end"); };
    if (!stmts(&body, stop)) return false;
    int rest = -1;
    if (kw("elsif")) {
      if (unless) return false;
      if (!elsif_chain(&rest)) return false;
    } else if (kw("else")) {
      ++p_;
      std::vector<int> eb;
      if (!stmts(&eb, [](const Parser& p) { return p.kw("end"); })) return false;
      rest = add(K::Else, "", {add(K::Body, "", std::move(eb))});
    }
    if (!kw("end")) return false;
    ++p_;
    std::vector<int> kids = {cond, add(K::Body, "", std::move(body))};
    if (rest >= 0) kids.push_back(rest);
    *out = add(unless ? K::Unless : K::If, "", std::move(kids));
    return true;
  }

  bool elsif_chain(int* out) {  // at "elsif"
    ++p_;
    int cond;
    if (!expr_stmt(&cond)) return false;
    if (kw("then")) ++p_;
    else if (!end_of_stmt()) return false;
    std::vector<int> body;
    auto stop = [](const Parser& p) { return p.kw("elsif") || p.kw("else") || p.kw("end"); };
    if (!stmts(&body, stop)) return false;
    std::vector<int> kids = {cond, add(K::Body, "", std::move(body))};
    if (kw("elsif")) {
      int rest;
      if (!elsif_chain(&rest)) return false;
      kids.push_back(rest);
    } else if (kw("else")) {
      ++p_;
      std::vector<int> eb;
      if (!stmts(&eb, [](const Parser& p) { return p.kw("end"); })) return false;
      kids.push_back(add(K::Else, "", {add(K::Body, "", std::move(eb))}));
    }
    *out = add(K::Elsif, "", std::move(kids));
    return true;
  }

  bool primary(int* out, bool cmd) {
    if (depth_ >= kMaxExprDepth) return false;
    ++depth_;
    const bool ok = primary_at(out, cmd);
    --depth_;
    return ok;
  }

  bool primary_at(int* out, bool cmd) {
    const Tok& x = at();
    switch (x.t) {
      case T::Int:
        ++p_;
        *out = add(K::Int, x.s);
        return true;
      case T::Float:
        ++p_;
        *out = add(K::Float, x.s);
        return true;
      case T::Str: {
        if (at(1).t == T::Str) return false;  // "a" "b" is a string_concat
        ++p_;
        *out = add(K::Str, x.s);
        n_[static_cast<size_t>(*out)].interp = x.interp;
        return true;
      }
      case T::Sym:
        ++p_;
        *out = add(K::Sym, x.s);
        return true;
      case T::DSym:
        ++p_;
        *out = add(K::DSym, x.s);
        n_[static_cast<size_t>(*out)].interp = x.interp;
        return true;
      case T::IVar:
        ++p_;
        *out = add(K::VarRef, x.s, {}, x.s.rfind("@@", 0) == 0 ? V::CVar : V::IVar);
        return true;
      case T::GVar:
        ++p_;
        *out = add(K::VarRef, x.s, {}, V::GVar);
        return true;
      case T::Const:
        ++p_;
        if (op("(") && !at().sp) {
          const int f = add(K::Fcall, x.s);
          int args;
          if (!paren_args(&args)) return false;
          *out = add(K::MethodAddArg, "", {f, args});
          return true;
        }
        if (cmd && starts_command_arg(0)) return false;  // `Foo 1`
        *out = add(K::VarRef, x.s, {}, V::Const);
        return true;
      case T::Ident: {
        const std::string name = x.s;
        ++p_;
        if (op("(") && !at().sp) {
          const int f = add(K::Fcall, name);
          int args;
          if (!paren_args(&args)) return false;
          *out = add(K::MethodAddArg, "", {f, args});
          return true;
        }
        if (locals_.count(name)) {
          *out = add(K::VarRef, name, {}, V::Ident);
          return true;
        }
        if (cmd && starts_command_arg(0)) {
          int args;
          if (!command_args(&args)) return false;
          *out = add(K::Command, name, {args});
          return true;
        }
        *out = add(K::Vcall, name);
        return true;
      }
      case T::Kw:
        if (x.s == "true" || x.s == "false" || x.s == "nil" || x.s == "self") {
          ++p_;
          *out = add(K::VarRef, x.s, {}, V::Kw);
          return true;
        }
        if (x.s == "if" || x.s == "unless") return if_expr(out);
        return false;
      case T::Op:
        if (x.s == "(") {
          ++p_;
          std::vector<int> list;
          if (!stmts(&list, [](const Parser& p) { return p.op(")"); })) return false;
          if (!op(")") || list.empty()) return false;
          ++p_;
          *out = add(K::Paren, "", std::move(list));
          return true;
        }
        if (x.s == "[") {
          std::vector<int> items;
          if (!bracket_items(&items)) return false;
          *out = add(K::Array, "", std::move(items));
          return true;
        }
        return false;
      default:
        return false;
    }
  }
};

// ---- rewrites (rewrites.inc) ------------------------------------------------

enum class Mode : uint8_t { W, S };
struct Rewrite {
  Mode mode;
  const char *needle, *pattern, *replacement;
};
const Rewrite kRewrites[] = {
#define PIF_REWRITE(mode, needle, pattern, replacement) {Mode::mode, needle, pattern, replacement},
#include "convert/rewrites.inc"
#undef PIF_REWRITE
};

// ${1} and ${6:default}; anything else is literal.
std::string expand(const std::string& rep, const std::smatch& m) {
  std::string out;
  for (size_t i = 0; i < rep.size(); ++i) {
    const size_t close = rep.compare(i, 2, "${") == 0 ? rep.find('}', i) : std::string::npos;
    if (close == std::string::npos) {
      out += rep[i];
      continue;
    }
    const std::string body = rep.substr(i + 2, close - i - 2);
    const std::ssub_match& g = m[static_cast<size_t>(body[0] - '0')];
    if (g.matched) out += g.str();
    else if (body.size() > 2) out += body.substr(2);
    i = close;
  }
  return out;
}

std::string trim(const std::string& s) {
  const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

// The party pickers take a block that says which Pokémon qualify. It becomes
// a string of tests joined by ";" (World::mon_matches): T type, L minimum
// level, S species, M move, P variable holding a personal id, E fully evolved.
bool choose_filter(const std::string& flat, std::string* out) {
  if (flat.find("proc") == std::string::npos) return false;
  static const std::regex call(
      "(?:Kernel\\.)?(pbChoosePokemon|PokemonSelection\\.choose)\\((.*?), ?proc ?\\{ ?\\| ?(\\w+) ?\\| ?(.*?) ?\\} ?\\)");
  std::smatch m;
  if (!std::regex_match(flat, m, call)) return false;
  const std::string v = m[3].str();
  // Two statements without "&&": only the last one counts.
  const std::string body = std::regex_replace(m[4].str(), std::regex("^!" + v + "\\.egg\\? (?=" + v + "\\.)"), "");
  const std::regex drop("!" + v + "\\.egg\\?|!\\(" + v + "\\.isShadow\\? rescue false\\)|!" + v + "\\.isShadow\\?");
  const std::pair<char, std::regex> tests[] = {
      {'T', std::regex(v + "\\.hasType\\?\\([:\"](\\w+)\"?\\)")},
      {'L', std::regex(v + "\\.level ?>= ?(\\d+)")},
      {'S', std::regex(v + "\\.species ?== ?(?:PBSpecies::|:)(\\w+)")},
      {'M', std::regex(v + "\\.knowsMove\\?\\(:(\\w+)\\)")},
      {'P', std::regex(v + "\\.personalID == pbGet\\((\\d+)\\)")},
      {'C', std::regex("GameData::Species\\.get\\(" + v + "\\.dexNum\\)\\.catch_rate ?<= ?(\\d+)")},
      {'E', std::regex("\\(pbGetEvolvedFormData\\(" + v + "\\.species\\)\\.length == 0 \\|\\| pbGetEvolvedFormData\\(" + v +
                       "\\.species\\) == nil\\)()")}};
  std::string filter;
  for (size_t at = 0; at <= body.size();) {
    const size_t next = std::min(body.find("&&", at), body.size());
    const std::string clause = trim(body.substr(at, next - at));
    at = next + 2;
    if (std::regex_match(clause, drop)) continue;
    std::smatch c;
    bool known = false;
    for (const auto& t : tests) {
      if (!std::regex_match(clause, c, t.second)) continue;
      filter += (filter.empty() ? "" : ";") + std::string(1, t.first) + c[1].str();
      known = true;
      break;
    }
    if (!known) return false;
  }
  *out = m[1].str() + "(" + m[2].str() + ", \"" + filter + "\")";
  return true;
}

}  // namespace

// ---- compiler -------------------------------------------------------------

const ScriptCompiler::Node& ScriptCompiler::N(int i) const { return (*nodes_)[static_cast<size_t>(i)]; }

bool ScriptCompiler::fail(const std::string& why) {
  if (reason_.empty()) reason_ = why;
  return false;
}

std::string ScriptCompiler::rewrite(const std::string& src) {
  // src.gsub(/\s+/, " ").strip
  std::string flat;
  bool space = false;
  for (char c : src) {
    if (c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v') {
      space = true;
      continue;
    }
    if (space && !flat.empty()) flat += ' ';
    space = false;
    flat += c;
  }
  std::string text = src;
  if (choose_filter(flat, &text)) return text;
  bool whole = false;  // a W entry matched: its result only goes through S entries
  for (const Rewrite& r : kRewrites) {
    const std::string& subject = r.mode == Mode::W ? flat : text;
    if ((r.mode == Mode::W && whole) || subject.find(r.needle) == std::string::npos) continue;
    const std::regex re(r.pattern);
    if (r.mode == Mode::W) {
      std::smatch m;
      if (!std::regex_match(flat, m, re)) continue;
      text = expand(r.replacement, m);
      for (char& c : text)
        if (c == '~') c = '\n';
      whole = true;
      continue;
    }
    std::string out;
    auto at = text.cbegin();
    for (std::sregex_iterator it(text.cbegin(), text.cend(), re), end; it != end; ++it) {
      out.append(at, (*it)[0].first);
      out += expand(r.replacement, *it);
      at = (*it)[0].second;
    }
    out.append(at, text.cend());
    text = out;
  }
  return text;
}

bool ScriptCompiler::parse(const std::string& src, std::vector<int>* stmts) {
  static std::vector<Node> storage;  // one script at a time
  storage.clear();
  nodes_ = &storage;
  if (src.size() > kMaxEventScript) return fail("script too long");
  const std::vector<Tok> toks = ruby::lex(rewrite(src));
  // Bounds the depth of the tree, which the compiler walks recursively.
  if (toks.size() > kMaxEventTokens) return fail("script too long");
  Parser p(toks, nodes_);
  if (!p.program(stmts)) return fail("syntax error");
  return true;
}

bool ScriptCompiler::statements(const std::string& src) {
  std::vector<int> list;
  return parse(src, &list) && stmts(list);
}

bool ScriptCompiler::expression(const std::string& src) {
  std::vector<int> list;
  if (!parse(src, &list)) return false;
  if (list.empty()) return fail("empty condition");
  for (size_t i = 0; i + 1 < list.size(); ++i)
    if (!stmt(list[i])) return false;
  return expr(list.back());
}

bool ScriptCompiler::stmts(const std::vector<int>& list) {
  for (int s : list)
    if (!stmt(s)) return false;
  return true;
}

bool ScriptCompiler::stmt(int n) {
  const Node& x = N(n);
  switch (x.k) {
    case K::Assign: return assign(x.kids[0], x.kids[1]);
    case K::OpAssign: return opassign(n);
    case K::If:
    case K::Unless: return if_stmt(n);
    case K::IfMod:
    case K::UnlessMod: return if_mod(n);
    case K::MethodAddArg: case K::Fcall: case K::Vcall: case K::Call: case K::Command: case K::CommandCall: {
      bool handled = false;
      if (!setter_call(n, &handled)) return false;
      if (handled) return true;
      if (!expr(n)) return false;
      a_.op(Op::Pop);
      return true;
    }
    default:
      if (!expr(n)) return false;
      a_.op(Op::Pop);
      return true;
  }
}

bool ScriptCompiler::setter_call(int n, bool* handled) {
  std::string name;
  std::vector<int> args, recv;
  if (!call_parts(n, &name, &args, &recv)) return false;
  if (name != "pbSet" || args.size() != 2) return true;
  int64_t id;
  if (!int_literal(args[0], &id) || !expr(args[1])) return false;
  a_.op(Op::SetVar).u16(id);
  *handled = true;
  return true;
}

bool ScriptCompiler::assign(int target, int value) {
  const Node& t = N(target);
  if (t.k == K::ArefField) {
    const std::string recv = gvar(t.kids[0]);
    std::vector<int> idx;
    if (!arg_list(t.kids[1], &idx)) return false;
    if ((recv == "$game_switches" || recv == "$game_variables") && idx.size() == 1) {
      int64_t id;
      if (!int_literal(idx[0], &id) || !expr(value)) return false;
      a_.op(recv == "$game_switches" ? Op::SetSw : Op::SetVar).u16(id);
      return true;
    }
    if (N(t.kids[0]).k == K::Call) {
      std::string p;
      if (!path(t.kids[0], &p)) return false;
      idx.push_back(value);
      if (!call_native(p + "[]=", idx, {})) return false;
      a_.op(Op::Pop);
      return true;
    }
  } else if (t.k == K::VarField) {
    if (t.v == V::Ident) {
      if (!expr(value)) return false;
      int id;
      if (!local(t.s, true, &id)) return false;
      a_.op(Op::SetVar).u16(id);
      return true;
    }
  } else if (t.k == K::Field) {
    std::string p;
    if (!path(t.kids[0], &p)) return false;
    if (!call_native(p + "." + t.s + "=", {value}, {})) return false;
    a_.op(Op::Pop);
    return true;
  }
  return fail("assignment");
}

bool ScriptCompiler::opassign(int n) {
  const Node& x = N(n);
  const Node& t = N(x.kids[0]);
  if (t.k != K::ArefField || gvar(t.kids[0]) != "$game_variables") return fail("opassign");
  std::vector<int> idx;
  if (!arg_list(t.kids[1], &idx) || idx.empty()) return fail("opassign");
  int64_t id;
  if (!int_literal(idx[0], &id)) return false;
  Op code;
  if (!binop(x.s.substr(0, x.s.size() - 1), &code)) return fail("op " + x.s);
  a_.op(Op::GetVar).u16(id);
  if (!expr(x.kids[1])) return false;
  a_.op(code);
  a_.op(Op::SetVar).u16(id);
  return true;
}

bool ScriptCompiler::if_stmt(int n) {
  const Assembler::Label done = a_.label();
  int branch = n;
  for (;;) {
    const Node& b = N(branch);
    const Assembler::Label skip = a_.label();
    if (!expr(b.kids[0])) return false;
    if (b.k == K::Unless) a_.op(Op::Not);
    a_.jump(Op::Jf, skip);
    if (!stmts(N(b.kids[1]).kids)) return false;
    a_.jump(Op::Jmp, done);
    a_.place(skip);
    if (b.kids.size() < 3) break;
    const Node& rest = N(b.kids[2]);
    if (rest.k == K::Else) {
      if (!stmts(N(rest.kids[0]).kids)) return false;
      break;
    }
    branch = b.kids[2];  // elsif
  }
  a_.place(done);
  return true;
}

bool ScriptCompiler::if_mod(int n) {
  const Node& x = N(n);
  const Assembler::Label skip = a_.label();
  if (!expr(x.kids[0])) return false;
  if (x.k == K::UnlessMod) a_.op(Op::Not);
  a_.jump(Op::Jf, skip);
  if (!stmt(x.kids[1])) return false;
  a_.place(skip);
  return true;
}

bool ScriptCompiler::expr(int n) {
  const Node& x = N(n);
  switch (x.k) {
    case K::Int: {
      int64_t v;
      if (!parse_int(x.s, &v)) return fail("int");
      a_.push_int(v);
      return true;
    }
    case K::Str: {
      std::string s;
      if (!string_literal(n, &s)) return false;
      a_.op(Op::PushStr).str(s);
      return true;
    }
    case K::Sym:
    case K::DSym: {
      std::string s;
      return symbol_name(n, &s) && symbol(s);
    }
    case K::VarRef: return var_ref(n);
    case K::ConstPath: {
      std::string parent;
      if (!path(x.kids[0], &parent)) return false;
      if (std::find(std::begin(kSymbolModules), std::end(kSymbolModules), parent) == std::end(kSymbolModules))
        return fail("constant " + parent + "::" + x.s);
      a_.push_int(pif::symbol_hash(x.s.c_str()));
      return true;
    }
    case K::Paren: return expr(x.kids.back());
    case K::Binary: return binary(n);
    case K::Unary: return unary(n);
    case K::Aref: return aref(n);
    case K::Ifop: return ifop(n);
    case K::MethodAddArg: case K::Fcall: case K::Vcall: case K::Call: case K::Command: case K::CommandCall:
      return call(n);
    case K::Array: return symbol_array(n);
    default: return fail("expression");
  }
}

bool ScriptCompiler::var_ref(int n) {
  const Node& x = N(n);
  switch (x.v) {
    case V::Kw:
      if (x.s == "true") {
        a_.op(Op::PushBool).u8(1);
        return true;
      }
      if (x.s == "false" || x.s == "nil") {
        a_.op(Op::PushBool).u8(0);
        return true;
      }
      return fail("keyword " + x.s);
    case V::IVar:
      if (x.s != "@event_id") return fail("ivar " + x.s);
      a_.op(Op::GetEventId);
      return true;
    case V::Const: return constant(x.s);
    case V::Ident: {
      int id;
      if (!local(x.s, false, &id)) return false;
      a_.op(Op::GetVar).u16(id);
      return true;
    }
    default: return fail("var " + x.s);
  }
}

bool ScriptCompiler::constant(const std::string& name) {
  const RValue* v = constant_ ? constant_(name) : nullptr;
  if (!v) return fail("constant " + name);
  switch (v->kind) {
    case RValue::Kind::Int: a_.push_int(v->i); return true;
    case RValue::Kind::Str: a_.op(Op::PushStr).str(v->s); return true;
    case RValue::Kind::Sym: return symbol(v->s);
    case RValue::Kind::True: a_.op(Op::PushBool).u8(1); return true;
    case RValue::Kind::False: a_.op(Op::PushBool).u8(0); return true;
    case RValue::Kind::Array: {
      std::string joined;
      for (size_t i = 0; i < v->items.size(); ++i) {
        if (v->items[i].kind != RValue::Kind::Sym) return fail("constant " + name);
        joined += (i ? "," : "") + v->items[i].s;
      }
      a_.op(Op::PushStr).str(joined);
      return true;
    }
    default: return fail("constant " + name);
  }
}

bool ScriptCompiler::binary(int n) {
  const Node& x = N(n);
  if (x.s == "&&" || x.s == "and" || x.s == "||" || x.s == "or") {
    const bool is_and = x.s == "&&" || x.s == "and";
    const Assembler::Label done = a_.label();
    if (!expr(x.kids[0])) return false;
    a_.jump(is_and ? Op::JfKeep : Op::JtKeep, done);
    if (!expr(x.kids[1])) return false;
    a_.place(done);
    return true;
  }
  Op code;
  if (!binop(x.s, &code)) return fail("operator " + x.s);
  if (!expr(x.kids[0]) || !expr(x.kids[1])) return false;
  a_.op(code);
  return true;
}

bool ScriptCompiler::unary(int n) {
  const Node& x = N(n);
  if (!expr(x.kids[0])) return false;
  if (x.s == "!" || x.s == "not") a_.op(Op::Not);
  else if (x.s == "-@") a_.op(Op::Neg);
  else return fail("unary " + x.s);
  return true;
}

bool ScriptCompiler::ifop(int n) {
  const Node& x = N(n);
  const Assembler::Label other = a_.label(), done = a_.label();
  if (!expr(x.kids[0])) return false;
  a_.jump(Op::Jf, other);
  if (!expr(x.kids[1])) return false;
  a_.jump(Op::Jmp, done);
  a_.place(other);
  if (!expr(x.kids[2])) return false;
  a_.place(done);
  return true;
}

bool ScriptCompiler::aref(int n) {
  const Node& x = N(n);
  const std::string recv = gvar(x.kids[0]);
  std::vector<int> idx;
  if (!arg_list(x.kids[1], &idx)) return false;
  if (idx.size() != 1) return fail("index");
  int64_t id;
  if (recv == "$game_switches") {
    if (!int_literal(idx[0], &id)) return false;
    a_.op(Op::GetSw).u16(id);
    return true;
  }
  if (recv == "$game_variables") {
    if (!int_literal(idx[0], &id)) return false;
    a_.op(Op::GetVar).u16(id);
    return true;
  }
  return fail("index");
}

bool ScriptCompiler::tone_new(int n) {
  const Node& x = N(n);
  if (x.k != K::MethodAddArg || N(x.kids[0]).k != K::Call) return false;
  std::string p;
  if (!path(N(x.kids[0]).kids[0], &p)) return false;
  return p == "Tone" && N(x.kids[0]).s == "new" && !N(x.kids[0]).call_paren;
}

bool ScriptCompiler::call(int n) {
  std::string name;
  std::vector<int> args, recv;
  if (!call_parts(n, &name, &args, &recv)) return false;
  if (name == "pbGet") {
    if (args.size() != 1) return fail("pbGet arity");
    int64_t id;
    if (!int_literal(args[0], &id)) return false;
    a_.op(Op::GetVar).u16(id);
    return true;
  }
  if (name == "pbSet") return fail("pbSet as a value");
  if (name == "_I" || name == "_INTL") {
    if (args.size() != 1) return fail(name + " with arguments");
    return expr(args[0]);
  }
  if (name == "get_character") {
    if (args.size() != 1) return fail("get_character arity");
    return expr(args[0]);
  }
  if (name == "pbToneChangeAll" && args.size() == 2) {
    // Ruby's tone_new? lets a receiver it can't spell raise.
    const Node& t = N(args[0]);
    if (t.k == K::MethodAddArg && N(t.kids[0]).k == K::Call && !N(t.kids[0]).call_paren) {
      std::string p;
      if (!path(N(t.kids[0]).kids[0], &p)) return false;
    }
    if (tone_new(args[0])) {
      std::vector<int> targs;
      if (!arg_list(N(args[0]).kids[1], &targs)) return false;
      targs.push_back(args[1]);
      args = targs;
    }
  }
  return call_native(name, args, recv);
}

bool ScriptCompiler::call_native(const std::string& name, const std::vector<int>& args, const std::vector<int>& recv_args) {
  std::vector<int> all = recv_args;
  all.insert(all.end(), args.begin(), args.end());
  const int id = native_id(name);
  if (id < 0) return fail("call " + name);
  const NativeInfo& info = kNativeTable[id];
  if (static_cast<int>(all.size()) < info.lo || static_cast<int>(all.size()) > info.hi)
    return fail(name + " arity");
  if (a_.audio() && !all.empty() && N(all[0]).k == K::Str) {
    const char* cat = name == "pbBGMPlay" ? "bgm" : name == "pbMEPlay" ? "me" : name == "pbSEPlay" ? "se" : name == "pbBGSPlay" ? "bgs"
                      : name == "$PokemonGlobal.nextBattleBGM=" ? "bgm" : nullptr;
    if (cat) {
      std::string s;
      if (!string_literal(all[0], &s)) return false;
      a_.audio()->note(cat, s);
    }
  }
  for (int x : all)
    if (!expr(x)) return false;
  a_.op(Op::Call).u16(id).u8(static_cast<int64_t>(all.size()));
  return true;
}

namespace {
std::string strip_kernel(const std::string& s) { return s.rfind("Kernel.", 0) == 0 ? s.substr(7) : s; }
}  // namespace

bool ScriptCompiler::call_parts(int n, std::string* name, std::vector<int>* args, std::vector<int>* recv_args) {
  const Node& x = N(n);
  switch (x.k) {
    case K::Vcall:
    case K::Fcall:
      *name = strip_kernel(x.s);
      args->clear();
      recv_args->clear();
      return true;
    case K::Command:
      *name = strip_kernel(x.s);
      recv_args->clear();
      return arg_list(x.kids[0], args);
    case K::MethodAddArg: {
      std::vector<int> ignored;
      if (!call_parts(x.kids[0], name, &ignored, recv_args)) return false;
      return arg_list(x.kids[1], args);
    }
    case K::Call:
    case K::CommandCall: {
      const std::string meth = x.call_paren ? "call" : x.s;
      args->clear();
      if (x.k == K::CommandCall && !arg_list(x.kids[1], args)) return false;
      std::string p;
      const std::string saved = reason_;
      if (path(x.kids[0], &p)) {
        *name = strip_kernel(p + "." + meth);
        return path_args_into(x.kids[0], recv_args);
      }
      reason_ = saved;  // path_or_nil
      *name = "." + meth;
      *recv_args = {x.kids[0]};
      return true;
    }
    default: return fail("call");
  }
}

bool ScriptCompiler::path(int n, std::string* out) {
  const Node& x = N(n);
  switch (x.k) {
    case K::VarRef:
      if (x.v == V::GVar || x.v == V::Const) {
        *out = x.s;
        return true;
      }
      break;
    case K::ConstPath: {
      std::string p;
      if (!path(x.kids[0], &p)) return false;
      *out = p + "::" + x.s;
      return true;
    }
    case K::Vcall:
    case K::Fcall:
      *out = x.s;
      return true;
    case K::MethodAddArg: {
      std::string inner;
      if (!path(x.kids[0], &inner)) return false;
      if (inner == "get_character") {
        *out = inner + "()";
        return true;
      }
      std::vector<int> a;
      if (!arg_list(x.kids[1], &a)) return false;
      if (a.empty()) {
        *out = inner;
        return true;
      }
      break;
    }
    case K::Call:
      if (!x.call_paren) {
        std::string p;
        if (!path(x.kids[0], &p)) return false;
        *out = p + "." + x.s;
        return true;
      }
      break;
    default: break;
  }
  return fail("receiver");
}

bool ScriptCompiler::path_args_into(int n, std::vector<int>* out) {
  const Node& x = N(n);
  out->clear();
  if (x.k == K::MethodAddArg) {
    if (!path_args_into(x.kids[0], out)) return false;
    std::vector<int> a;
    if (!arg_list(x.kids[1], &a)) return false;
    out->insert(out->end(), a.begin(), a.end());
  } else if (x.k == K::Call) {
    return path_args_into(x.kids[0], out);
  }
  return true;
}

bool ScriptCompiler::arg_list(int n, std::vector<int>* out) {
  *out = N(n).kids;  // splats, blocks and keyword args never parse
  return true;
}

bool ScriptCompiler::local(const std::string& name, bool create, int* out) {
  auto it = locals_.find(name);
  if (it != locals_.end()) {
    *out = it->second;
    return true;
  }
  if (!create) return fail("unknown local " + name);
  if (static_cast<int>(locals_.size()) >= kMaxLocals) return fail("too many locals");
  *out = kLocalBase + static_cast<int>(locals_.size());
  locals_[name] = *out;
  return true;
}

std::string ScriptCompiler::gvar(int n) const {
  const Node& x = N(n);
  return x.k == K::VarRef && x.v == V::GVar ? x.s : std::string();
}

bool ScriptCompiler::int_literal(int n, int64_t* out) {
  const Node& x = N(n);
  if (x.k == K::Int) return parse_int(x.s, out) || fail("int");
  if (x.k == K::VarRef && x.v == V::Const && constant_) {
    const RValue* v = constant_(x.s);
    if (v && v->kind == RValue::Kind::Int) {
      *out = v->i;
      return true;
    }
  }
  return fail("non-literal index");
}

bool ScriptCompiler::string_literal(int n, std::string* out) {
  const Node& x = N(n);
  if (x.k != K::Str && x.k != K::DSym) return fail("string");
  if (x.interp) return fail("string interpolation");
  *out = unescape(x.s);
  return true;
}

bool ScriptCompiler::symbol(const std::string& name) {
  // :B<body>H<head> is a fusion's dex number (body * NB_POKEMON + head).
  if (name.size() >= 4 && name[0] == 'B' && constant_) {
    const size_t h = name.find('H', 1);
    bool digits = h != std::string::npos && h > 1 && h + 1 < name.size();
    for (size_t i = 1; digits && i < name.size(); ++i)
      if (i != h && !std::isdigit(static_cast<unsigned char>(name[i]))) digits = false;
    if (digits) {
      const RValue* nb = constant_("NB_POKEMON");
      if (nb && nb->kind == RValue::Kind::Int) {
        a_.push_int(std::atoll(name.substr(1, h - 1).c_str()) * nb->i + std::atoll(name.substr(h + 1).c_str()));
        return true;
      }
    }
  }
  a_.push_int(pif::symbol_hash(name.c_str()));
  return true;
}

bool ScriptCompiler::symbol_array(int n) {
  std::string joined;
  const Node& x = N(n);
  for (size_t i = 0; i < x.kids.size(); ++i) {
    const K k = N(x.kids[i]).k;
    if (k != K::Sym && k != K::DSym) return fail("array expression");
    std::string s;
    if (!symbol_name(x.kids[i], &s)) return false;
    joined += (i ? "," : "") + s;
  }
  a_.op(Op::PushStr).str(joined);
  return true;
}

bool ScriptCompiler::symbol_name(int n, std::string* out) {
  const Node& x = N(n);
  if (x.k == K::Sym) {
    *out = x.s;
    return true;
  }
  return string_literal(n, out);
}

}  // namespace pif::convert
