#pragma once
// Reads literal data (integers, strings, symbols, booleans, nil, arrays,
// hashes) from the game's Ruby scripts without running them: the C++ twin of
// tools/exporter/lib/pif/ruby_literal.rb + GameSource#script_constant /
// #script_calls. The Ruby side uses Ripper; here a Ruby lexer finds the same
// assignments and calls, and literal_golden.rb proves both read the same.
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "convert/game_files.h"

namespace pif::convert {

struct RValue {
  enum class Kind : uint8_t { Nil, True, False, Int, Str, Sym, Array, Hash };
  Kind kind = Kind::Nil;
  int64_t i = 0;
  std::string s;  // Str: raw source text between the quotes (as Ripper gives it); Sym: name
  std::vector<RValue> items;                   // Array
  std::vector<std::pair<RValue, RValue>> pairs;  // Hash, in insertion order

  bool operator==(const RValue& o) const;
  bool is_int() const { return kind == Kind::Int; }
  // Hash lookup by symbol key; nullptr if absent or not a Hash.
  const RValue* get(const char* sym) const;
};

// Canonical one-line text of a value (the format literal_golden.rb prints).
std::string dump(const RValue& v);

// Ruby source scanning, exposed for tests. Each returns false where Ruby
// raises RubyLiteral::NotLiteral.
namespace ruby {
// Value of the first `NAME = <literal>` in src. found=false if there is none.
bool constant(const std::string& src, const std::string& name, bool* found, RValue* out);
// Literal first arguments of every `<a>::<b>.<method>(...)` call.
bool call_args(const std::string& src, const std::vector<std::string>& receiver, const std::string& method,
               bool lenient, std::vector<RValue>* out);
}  // namespace ruby

// What the converter reads from the player's Data/Scripts.
class ScriptLiterals {
 public:
  bool load(const GameFiles& files);
  // Like GameSource#script_constant; nullptr where Ruby raises.
  const RValue* constant(const std::string& name) const;
  // Rows of GameData::<name>.register(...) like GameSource#script_calls
  // (lenient=false) or MonExport#literal_table (lenient=true). False where
  // Ruby raises NotLiteral.
  bool table(const std::string& name, bool lenient, std::vector<RValue>* out) const;

  const std::map<std::string, RValue>& constants() const { return constants_; }
  std::vector<std::string> table_names() const;

 private:
  struct Table {
    bool ok[2] = {true, true};  // [lenient]
    std::vector<RValue> rows[2];
  };
  std::map<std::string, RValue> constants_;
  std::map<std::string, Table> tables_;
};

}  // namespace pif::convert
