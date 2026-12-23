#pragma once
// Event-script Ruby to bytecode (twin of tools/exporter/lib/pif/script_compiler.rb).
// The Ruby side parses with Ripper; here a recursive-descent parser builds the
// same tree shapes for the subset the compiler understands, and fails on
// anything else (the Ruby compiler would raise Untranslatable there too).
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "convert/bytecode.h"
#include "convert/ruby_literal.h"

namespace pif::convert {

// Script constant lookup (VAR_FOSSIL...); nullptr when not a literal.
using ConstantFn = std::function<const RValue*(const std::string&)>;

class ScriptCompiler {
 public:
  ScriptCompiler(Assembler& a, ConstantFn constant) : a_(a), constant_(std::move(constant)) {}

  // Statements; leaves nothing on the stack. False = untranslatable (reason()).
  bool statements(const std::string& src);
  // One value on the stack (the last statement's value).
  bool expression(const std::string& src);
  const std::string& reason() const { return reason_; }

  // The REWRITES table, exposed for tests.
  static std::string rewrite(const std::string& src);

  struct Node;

 private:
  bool parse(const std::string& src, std::vector<int>* stmts);
  bool fail(const std::string& why);

  bool stmts(const std::vector<int>& list);
  bool stmt(int n);
  bool setter_call(int n, bool* handled);
  bool assign(int target, int value);
  bool opassign(int n);
  bool if_stmt(int n);
  bool if_mod(int n);
  bool expr(int n);
  bool var_ref(int n);
  bool constant(const std::string& name);
  bool binary(int n);
  bool unary(int n);
  bool ifop(int n);
  bool aref(int n);
  bool call(int n);
  bool call_native(const std::string& name, const std::vector<int>& args, const std::vector<int>& recv_args);
  bool call_parts(int n, std::string* name, std::vector<int>* args, std::vector<int>* recv_args);
  bool path(int n, std::string* out);
  bool path_args_into(int n, std::vector<int>* out);
  bool arg_list(int n, std::vector<int>* out);
  bool local(const std::string& name, bool create, int* out);
  std::string gvar(int n) const;
  bool int_literal(int n, int64_t* out);
  bool string_literal(int n, std::string* out);
  bool symbol(const std::string& name);
  bool symbol_array(int n);
  bool symbol_name(int n, std::string* out);
  bool tone_new(int n);

  const Node& N(int i) const;

  Assembler& a_;
  ConstantFn constant_;
  std::map<std::string, int> locals_;
  std::vector<Node>* nodes_ = nullptr;
  std::string reason_;
};

}  // namespace pif::convert
