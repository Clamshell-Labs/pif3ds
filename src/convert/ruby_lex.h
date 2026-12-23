#pragma once
// A Ruby lexer for the converter: enough of Ruby's tokenizer to find
// literals and to parse event scripts (comments, =begin, heredocs, %-literals,
// string interpolation, symbols, labels, keywords, operators).
#include <cstdint>
#include <string>
#include <vector>

namespace pif::convert::ruby {

enum class T : uint8_t { Ident, Const, IVar, GVar, Int, Float, Str, DSym, Sym, Label, StrLabel, Regex, Words, Char, XStr, Op, Kw, Newline, End };

struct Tok {
  T t = T::End;
  bool sp = false;      // whitespace before
  bool interp = false;  // Str/DSym/StrLabel: has #{...} / #@ / #$; non-literal heredocs are marked too
  bool vpos = false;    // lexed where a value was expected (keywords: if/while... not a modifier)
  std::string s;
};

// Tokens of src, ending with T::End.
std::vector<Tok> lex(const std::string& src);

}  // namespace pif::convert::ruby
