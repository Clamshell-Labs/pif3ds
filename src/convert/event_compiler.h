#pragma once
// RPG Maker XP event command lists and move routes to event bytecode (twin
// of tools/exporter/lib/pif/event_compiler.rb).
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "convert/bytecode.h"
#include "convert/marshal.h"
#include "convert/script_compiler.h"

namespace pif::convert {

struct Coverage {
  int commands = 0, scripts_ok = 0, scripts_failed = 0;
  std::map<std::string, int> unsupported;
};

// frontier.inc: the Battle Tower opponents' overworld sheets, by class.
const std::vector<const char*>& frontier_sheets();

class EventCompiler {
 public:
  // sheet_index: character sheet name -> map atlas sheet; nullptr for common events.
  EventCompiler(const Marshal& m, Coverage& cov, const std::map<std::string, int>* sheet_index, ConstantFn constant,
                AudioRefs* audio)
      : m_(m), cov_(cov), sheet_index_(sheet_index), constant_(std::move(constant)), audio_(audio) {}

  // A page (list + optional autonomous route) or a common event. route_addr
  // = -1 when there is no route. False (error) if the blob can't be built.
  bool compile(const MNode& list, const MNode* route, std::vector<uint8_t>* blob, int* route_addr, std::string* error);
  // A script switch ("s:expr"): the value, then END. False = untranslatable.
  bool compile_expression(const std::string& src, std::vector<uint8_t>* blob);

  // Character sheet names the move routes of these lists change to.
  static void route_graphics(const Marshal& m, const MNode& route, std::vector<std::string>* out);

 private:
  struct Ctrl {
    char kind;  // 'c' choice, 'i' if, 'l' loop
    int64_t indent;
    int a, b;  // labels, -1 = none
    bool has_else;
  };
  const MNode& iv(const MNode& o, const char* n) const { return m_.ivar(o, n); }
  const MNode& param(const MNode& params, size_t i) const { return m_.item(params, i); }
  void compile_list(const MNode& list);
  size_t text(const MNode& list, size_t i);
  size_t script(const MNode& list, size_t i);
  void condition(const MNode& p);
  void control_variables(const MNode& p);
  void native_call(const char* name, const std::vector<int64_t>& args, int argc = -1);
  void audio_call(const char* native, const char* cat, const MNode& file, bool with_volume);
  void emit_route_body(const MNode& route);
  int find_ctrl(std::vector<Ctrl>& ctrl, char kind, int64_t indent, bool any_indent = false) const;

  const Marshal& m_;
  Coverage& cov_;
  const std::map<std::string, int>* sheet_index_;
  ConstantFn constant_;
  AudioRefs* audio_;
  Assembler* a_ = nullptr;
  std::vector<std::pair<int, const MNode*>> routes_;
  std::vector<std::pair<std::string, int>> labels_;  // insertion order
  std::map<std::string, bool> placed_labels_;
  int label_for(const std::string& name);
};

}  // namespace pif::convert
