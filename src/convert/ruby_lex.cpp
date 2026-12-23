#include "convert/ruby_lex.h"

#include "convert/limits.h"

#include <cctype>
#include <cstdint>
#include <algorithm>
#include <cstring>

namespace pif::convert::ruby {
namespace {

bool ident_start(unsigned char c) { return c == '_' || std::isalpha(c) || c >= 0x80; }
bool ident_char(unsigned char c) { return c == '_' || std::isalnum(c) || c >= 0x80; }

const char* const kKeywords[] = {"alias", "and", "begin", "BEGIN", "break", "case", "class", "def", "defined?", "do",
                                 "else", "elsif", "end", "END", "ensure", "false", "for", "if", "in", "module",
                                 "next", "nil", "not", "or", "redo", "rescue", "retry", "return", "self", "super",
                                 "then", "true", "undef", "unless", "until", "when", "while", "yield", "__FILE__",
                                 "__LINE__", "__ENCODING__"};
bool is_keyword(const std::string& s) {
  for (const char* k : kKeywords)
    if (s == k) return true;
  return false;
}
// Keywords after which an operand comes.
bool keyword_ends_value(const std::string& s) {
  return s == "end" || s == "self" || s == "true" || s == "false" || s == "nil" || s == "__FILE__" ||
         s == "__LINE__" || s == "__ENCODING__" || s == "redo" || s == "retry";
}

const char* const kOps[] = {"**=", "<=>", "===", "...", "<<=", ">>=", "&&=", "||=", "&.", "**", "==", "!=", ">=",
                            "<=", "&&", "||", "<<", ">>", "=~", "!~", "+=", "-=", "*=", "/=", "%=", "|=", "&=",
                            "^=", "=>", "->", "..", "::"};
const char* const kSymOps[] = {"[]=", "[]", "<=>", "===", "==", "=~", "!=", "!~", "**", "+@", "-@", "<<", ">>",
                               "<=", ">=", "+", "-", "*", "/", "%", "<", ">", "!", "&", "|", "^", "~"};

class Lexer {
 public:
  explicit Lexer(const std::string& src) : s_(src) {}

  std::vector<Tok> run() {
    lex(false);
    Tok e;
    e.t = T::End;
    toks_.push_back(e);
    return std::move(toks_);
  }

 private:
  struct Heredoc {
    std::string id;
    bool indent;    // <<- or <<~ (terminator may be indented)
    bool literal;   // plain <<ID / <<-ID without interpolation can be a literal; <<~ never (dedent)
    bool dq;        // interpolating (not <<'ID')
    size_t tok;     // index of its Str token, or SIZE_MAX
  };

  const std::string& s_;
  size_t p_ = 0;
  int interp_depth_ = 0;
  std::vector<Tok> toks_;
  bool vx_ = true;  // a value (operand) is expected next
  bool sp_ = false;
  bool discard_ = false;  // inside #{...}: tokens are not kept
  std::vector<Heredoc> heredocs_;

  char at(size_t k) const { return k < s_.size() ? s_[k] : '\0'; }

  void emit(T t, std::string text, bool interp = false) {
    Tok k;
    k.t = t;
    k.sp = sp_;
    k.interp = interp;
    k.vpos = vx_;
    k.s = std::move(text);
    sp_ = false;
    if (!discard_) toks_.push_back(std::move(k));
    last_t_ = t;
    last_s_ = toks_.empty() || discard_ ? last_s_ : toks_.back().s;
    if (t != T::Newline) {
      sig_t_ = t;
      sig_s_ = last_s_;
    }
  }
  T last_t_ = T::Newline;
  std::string last_s_;
  T sig_t_ = T::Newline;  // last token that isn't a newline
  std::string sig_s_;

  bool last_is_op(const char* op) const { return last_t_ == T::Op && last_s_ == op; }
  // A label (`key:`) may start here: after {, (, , or | (skipping newlines), or at a statement start.
  bool label_ok() const {
    if (sig_t_ == T::Op) return sig_s_ == "{" || sig_s_ == "(" || sig_s_ == "," || sig_s_ == "|";
    return false;
  }
  // `foo -1`, `foo /re/`, `foo %w[]`: after an identifier and a space, with no space after.
  bool command_arg(size_t next) const {
    return last_t_ == T::Ident && sp_ && at(next) != ' ' && at(next) != '\n' && at(next) != '=';
  }

  // Skips a #{...} body. p_ is just past "#{".
  void skip_interp() {
    if (++interp_depth_ > kMaxLiteralDepth) p_ = s_.size();
    const bool save_d = discard_, save_vx = vx_;
    const T st = last_t_, sg = sig_t_;
    const std::string ss = last_s_, sgs = sig_s_;
    discard_ = true;
    vx_ = true;
    lex(true);
    discard_ = save_d;
    vx_ = save_vx;
    last_t_ = st;
    sig_t_ = sg;
    last_s_ = ss;
    sig_s_ = sgs;
    --interp_depth_;
  }

  // Scans a quoted body; p_ at the first content byte. Returns content; sets *interp.
  std::string quoted(char open, char close, bool dq, bool* interp) {
    const size_t start = p_;
    int depth = 0;
    *interp = false;
    while (p_ < s_.size()) {
      const char c = s_[p_];
      if (c == '\\') {
        p_ += 2;
        continue;
      }
      if (open != close && c == open) {
        ++depth;
      } else if (c == close) {
        if (depth == 0) {
          std::string out = s_.substr(start, p_ - start);
          ++p_;
          return out;
        }
        --depth;
      } else if (dq && c == '#') {
        const char n = at(p_ + 1);
        if (n == '{') {
          *interp = true;
          p_ += 2;
          skip_interp();
          continue;
        }
        if ((n == '@' && (ident_start(static_cast<unsigned char>(at(p_ + 2))) || at(p_ + 2) == '@')) ||
            (n == '$' && (ident_start(static_cast<unsigned char>(at(p_ + 2))) || std::strchr("~*$?!@/\\;,.=:<>\"&`'+0123456789", at(p_ + 2)))))
          *interp = true;
      }
      ++p_;
    }
    p_ = s_.size();  // an escape may have gone past the end
    return s_.substr(std::min(start, p_));
  }

  static char closer(char c) {
    switch (c) {
      case '(': return ')';
      case '[': return ']';
      case '{': return '}';
      case '<': return '>';
      default: return c;
    }
  }

  void read_heredocs() {
    for (const Heredoc& h : heredocs_) {
      const size_t body = p_;
      size_t body_end = s_.size();
      while (p_ < s_.size()) {
        size_t e = s_.find('\n', p_);
        if (e == std::string::npos) e = s_.size();
        size_t b = p_, z = e;
        if (z > b && s_[z - 1] == '\r') --z;
        if (h.indent)
          while (b < z && (s_[b] == ' ' || s_[b] == '\t')) ++b;
        const size_t line = p_;
        p_ = e < s_.size() ? e + 1 : e;
        if (s_.compare(b, z - b, h.id) == 0 && z - b == h.id.size()) {
          body_end = line;
          break;
        }
      }
      if (h.tok == SIZE_MAX || !h.literal) continue;
      Tok& t = toks_[h.tok];
      t.s = s_.substr(body, body_end - body);
      t.interp = false;
      if (h.dq)
        for (size_t k = 0; k + 1 < t.s.size(); ++k) {
          if (t.s[k] == '\\') {
            ++k;
          } else if (t.s[k] == '#' && (t.s[k + 1] == '{' || t.s[k + 1] == '@' || t.s[k + 1] == '$')) {
            t.interp = true;
          }
        }
    }
    heredocs_.clear();
  }

  bool at_line_start(const char* word) const {
    const size_t n = std::strlen(word);
    return s_.compare(p_, n, word) == 0 && (p_ + n >= s_.size() || !ident_char(static_cast<unsigned char>(at(p_ + n))));
  }

  // Lexes until the end, or (in_interp) until the } that closes the #{.
  void lex(bool in_interp) {
    int braces = 0;
    bool line_start = !in_interp && p_ == 0;
    while (p_ < s_.size()) {
      if (line_start) {
        line_start = false;
        if (at_line_start("=begin")) {
          size_t q = p_;
          while (true) {
            q = s_.find("\n=end", q);
            if (q == std::string::npos) {
              p_ = s_.size();
              return;
            }
            if (!ident_char(static_cast<unsigned char>(at(q + 5)))) break;
            ++q;
          }
          p_ = s_.find('\n', q + 1);
          if (p_ == std::string::npos) p_ = s_.size();
          continue;
        }
        if (at_line_start("__END__")) {
          p_ = s_.size();
          return;
        }
      }
      const unsigned char c = static_cast<unsigned char>(s_[p_]);
      if (c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v') {
        sp_ = true;
        ++p_;
        continue;
      }
      if (c == '\\' && (at(p_ + 1) == '\n' || (at(p_ + 1) == '\r' && at(p_ + 2) == '\n'))) {
        p_ += at(p_ + 1) == '\n' ? 2 : 3;
        sp_ = true;
        continue;
      }
      if (c == '\n') {
        ++p_;
        emit(T::Newline, "");
        if (!heredocs_.empty()) read_heredocs();
        vx_ = true;
        line_start = true;
        continue;
      }
      if (c == '#') {
        while (p_ < s_.size() && s_[p_] != '\n') ++p_;
        continue;
      }
      if (std::isdigit(c)) {
        number();
        continue;
      }
      if (c == '"' || c == '`' || c == '\'') {
        ++p_;
        bool interp = false;
        std::string body = quoted(static_cast<char>(c), static_cast<char>(c), c != '\'', &interp);
        if (c != '`' && at(p_) == ':' && at(p_ + 1) != ':' && label_ok()) {
          ++p_;
          emit(T::StrLabel, std::move(body), interp);
          vx_ = true;
        } else {
          emit(c == '`' ? T::XStr : T::Str, std::move(body), interp);
          vx_ = false;
        }
        continue;
      }
      if (c == ':') {
        if (at(p_ + 1) == ':') {
          p_ += 2;
          emit(T::Op, "::");
          vx_ = false;
          continue;
        }
        const char n = at(p_ + 1);
        if (n == '"' || n == '\'') {
          p_ += 2;
          bool interp = false;
          std::string body = quoted(n, n, n == '"', &interp);
          emit(T::DSym, std::move(body), interp);
          vx_ = false;
          continue;
        }
        const bool sym_pos = vx_ || (sp_ && n != ' ' && n != '\n');
        if (sym_pos && (ident_start(static_cast<unsigned char>(n)) || n == '@' || n == '$')) {
          size_t q = p_ + 1;
          if (at(q) == '$') {
            ++q;
            if (ident_char(static_cast<unsigned char>(at(q)))) {
              while (ident_char(static_cast<unsigned char>(at(q)))) ++q;
            } else {
              ++q;
            }
          } else {
            while (at(q) == '@') ++q;
            while (ident_char(static_cast<unsigned char>(at(q)))) ++q;
            if ((at(q) == '?' || at(q) == '!') && at(q + 1) != '=') ++q;
            else if (at(q) == '=' && at(q + 1) != '=' && at(q + 1) != '~' && at(q + 1) != '>') ++q;
          }
          emit(T::Sym, s_.substr(p_ + 1, q - p_ - 1));
          p_ = q;
          vx_ = false;
          continue;
        }
        if (sym_pos) {
          bool done = false;
          for (const char* op : kSymOps) {
            const size_t n2 = std::strlen(op);
            if (s_.compare(p_ + 1, n2, op) == 0) {
              emit(T::Sym, op);
              p_ += 1 + n2;
              vx_ = false;
              done = true;
              break;
            }
          }
          if (done) continue;
        }
        ++p_;
        emit(T::Op, ":");
        vx_ = true;
        continue;
      }
      if (c == '@') {
        size_t q = p_;
        while (at(q) == '@') ++q;
        while (ident_char(static_cast<unsigned char>(at(q)))) ++q;
        emit(T::IVar, s_.substr(p_, q - p_));
        p_ = q;
        vx_ = false;
        continue;
      }
      if (c == '$') {
        size_t q = p_ + 1;
        if (ident_char(static_cast<unsigned char>(at(q)))) {
          while (ident_char(static_cast<unsigned char>(at(q)))) ++q;
        } else if (at(q) == '-') {
          q += 2;
        } else {
          ++q;
        }
        emit(T::GVar, s_.substr(p_, q - p_));
        p_ = q;
        vx_ = false;
        continue;
      }
      if (c == '?' && (vx_ || command_arg(p_ + 1))) {
        const char n = at(p_ + 1);
        if (n != '\0' && n != ' ' && n != '\n' && n != '\t' && n != '\r') {
          if (n == '\\') {
            p_ += 3;
            emit(T::Char, "");
            vx_ = false;
            continue;
          }
          if (!(ident_char(static_cast<unsigned char>(n)) && ident_char(static_cast<unsigned char>(at(p_ + 2))))) {
            p_ += 2;
            emit(T::Char, "");
            vx_ = false;
            continue;
          }
        }
      }
      if (c == '%' && (vx_ || command_arg(p_ + 1))) {
        char type = at(p_ + 1);
        size_t q = p_ + 1;
        if (std::isalpha(static_cast<unsigned char>(type))) {
          ++q;
        } else {
          type = 'Q';
        }
        const char d = at(q);
        if (std::strchr("wWiIqQrsx", type) && d && !std::isalnum(static_cast<unsigned char>(d)) && d != ' ' &&
            d != '\n' && d != '=') {
          p_ = q + 1;
          bool interp = false;
          const bool dq = std::strchr("WIQrx", type) != nullptr;
          std::string body = quoted(d, closer(d), dq, &interp);
          if (type == 'r') {
            while (std::isalpha(static_cast<unsigned char>(at(p_)))) ++p_;
          }
          const T t = type == 'q' || type == 'Q' ? T::Str : type == 'r' ? T::Regex : type == 's' ? T::DSym
                    : type == 'x' ? T::XStr : T::Words;
          emit(t, std::move(body), interp);
          vx_ = false;
          continue;
        }
      }
      if (c == '/' && (vx_ || command_arg(p_ + 1))) {
        ++p_;
        bool interp = false;
        quoted('/', '/', true, &interp);
        while (std::isalpha(static_cast<unsigned char>(at(p_)))) ++p_;
        emit(T::Regex, "", interp);
        vx_ = false;
        continue;
      }
      if (c == '<' && at(p_ + 1) == '<' && (vx_ || command_arg(p_ + 2))) {
        size_t q = p_ + 2;
        bool indent = false;
        if (at(q) == '~' || at(q) == '-') {
          indent = true;
          ++q;
        }
        char quote = 0;
        if (at(q) == '\'' || at(q) == '"' || at(q) == '`') quote = at(q++);
        if (ident_start(static_cast<unsigned char>(at(q)))) {
          size_t e = q;
          if (quote) {
            while (e < s_.size() && s_[e] != quote && s_[e] != '\n') ++e;
          } else {
            while (ident_char(static_cast<unsigned char>(at(e)))) ++e;
          }
          const bool squiggly = at(p_ + 2) == '~';
          heredocs_.push_back({s_.substr(q, e - q), indent, !squiggly, quote != '\'',
                               discard_ ? SIZE_MAX : toks_.size()});
          p_ = quote ? e + 1 : e;
          emit(T::Str, "", true);  // the body (read at the end of the line) fills it in
          vx_ = false;
          continue;
        }
      }
      if (ident_start(c)) {
        size_t q = p_;
        while (ident_char(static_cast<unsigned char>(at(q)))) ++q;
        if ((at(q) == '?' || at(q) == '!') &&
            (at(q + 1) != '=' || at(q + 2) == '=' || at(q + 2) == '~' || at(q + 2) == '>'))
          ++q;
        std::string word = s_.substr(p_, q - p_);
        const bool after_dot = last_is_op(".") || last_is_op("&.") || (last_t_ == T::Kw && last_s_ == "def");
        if (at(q) == ':' && at(q + 1) != ':' && label_ok() && word.back() != '?') {
          p_ = q + 1;
          emit(T::Label, std::move(word));
          vx_ = true;
          continue;
        }
        p_ = q;
        if (!after_dot && is_keyword(word)) {
          const bool ends = keyword_ends_value(word);
          emit(T::Kw, std::move(word));
          vx_ = !ends;
        } else {
          const T t = std::isupper(c) ? T::Const : T::Ident;
          emit(t, std::move(word));
          vx_ = false;
        }
        continue;
      }
      // Operators.
      std::string op(1, static_cast<char>(c));
      for (const char* o : kOps) {
        const size_t n = std::strlen(o);
        if (s_.compare(p_, n, o) == 0) {
          op = o;
          break;
        }
      }
      p_ += op.size();
      if (in_interp) {
        if (op == "{") {
          ++braces;
        } else if (op == "}") {
          if (braces == 0) return;
          --braces;
        }
      }
      emit(T::Op, op);
      vx_ = !(op == ")" || op == "]" || op == "}");
    }
  }

  void number() {
    size_t q = p_;
    bool is_float = false;
    if (s_[q] == '0' && std::strchr("xXbBoOdD", at(q + 1)) && at(q + 1)) {
      q += 2;
      while (std::isxdigit(static_cast<unsigned char>(at(q))) || at(q) == '_') ++q;
    } else {
      while (std::isdigit(static_cast<unsigned char>(at(q))) || at(q) == '_') ++q;
      if (at(q) == '.' && std::isdigit(static_cast<unsigned char>(at(q + 1)))) {
        is_float = true;
        q += 2;
        while (std::isdigit(static_cast<unsigned char>(at(q))) || at(q) == '_') ++q;
      }
      if ((at(q) == 'e' || at(q) == 'E') &&
          (std::isdigit(static_cast<unsigned char>(at(q + 1))) ||
           ((at(q + 1) == '-' || at(q + 1) == '+') && std::isdigit(static_cast<unsigned char>(at(q + 2)))))) {
        is_float = true;
        q += 2;
        while (std::isdigit(static_cast<unsigned char>(at(q)))) ++q;
      }
    }
    bool suffix = false;
    while (at(q) == 'r' || at(q) == 'i') {
      ++q;
      suffix = true;
    }
    emit(is_float || suffix ? T::Float : T::Int, s_.substr(p_, q - p_));
    p_ = q;
    vx_ = false;
  }
};

}  // namespace

std::vector<Tok> lex(const std::string& src) { return Lexer(src).run(); }

}  // namespace pif::convert::ruby
