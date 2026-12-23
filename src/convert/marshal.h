#pragma once
// Ruby Marshal 4.8 reader for RPG Maker XP / Pokémon Essentials data files
// (the C++ twin of tools/exporter/lib/pif/rmxp.rb). Builds a tree of tagged
// nodes; object links share nodes, as Ruby shares objects.
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <string>
#include <vector>

namespace pif::convert {

enum class MType : uint8_t {
  Nil, True, False, Int, Float, String, Symbol, Array, Hash, Object, UserData, Struct, Other
};

// A read-only view of a node's children, which live in one flat array per
// Marshal (a vector per node cost the 3DS tens of MB in allocator overhead).
template <typename T>
struct Span {
  const T* p = nullptr;
  uint32_t n = 0;
  uint32_t off = 0;  // into the Marshal's flat array, until parse() fixes p
  size_t size() const { return n; }
  bool empty() const { return n == 0; }
  // Checked: an index computed from a broken file must stop here, not read on.
  const T& operator[](size_t i) const {
    if (i >= n) std::abort();
    return p[i];
  }
  const T* begin() const { return p; }
  const T* end() const { return p + n; }
};

struct MNode {
  MType type = MType::Nil;
  int64_t i = 0;     // Int (bignums that fit), True/False as 1/0
  double f = 0;      // Float
  std::string s;     // String / Symbol bytes; UserData raw _dump bytes
  std::string cls;   // Object / UserData / Struct / user class name
  Span<int> items;                    // Array elements
  Span<std::pair<int, int>> pairs;    // Hash entries, or ivars/struct members (key = Symbol node)
  int hash_default = -1;
};

class Marshal {
 public:
  bool parse(const uint8_t* data, size_t size);
  const std::string& error() const { return error_; }

  const MNode& root() const { return nodes_[static_cast<size_t>(root_)]; }
  const MNode& at(int idx) const { return nodes_[static_cast<size_t>(idx < 0 ? 0 : idx)]; }

  // Instance variable "@name" of an Object (or member of a Struct); nil node if absent.
  const MNode& ivar(const MNode& obj, const char* name) const;
  // Hash lookups; nil node if absent.
  const MNode& get_sym(const MNode& hash, const char* sym) const;
  const MNode& get_int(const MNode& hash, int64_t key) const;
  const MNode& get_str(const MNode& hash, const char* key) const;
  const MNode& item(const MNode& arr, size_t i) const;

  static const MNode& nil();

 private:
  int value();
  int add(MNode n);
  void set_items(int node, const std::vector<int>& v);
  void set_pairs(int node, const std::vector<std::pair<int, int>>& v);
  bool byte(uint8_t* out);
  bool fixnum(int64_t* out);
  bool bytes(std::string* out);
  int symbol();

  const uint8_t* p_ = nullptr;
  size_t n_ = 0, pos_ = 0;
  int depth_ = 0;
  bool bad_ = false;
  std::string error_;
  std::deque<MNode> nodes_;    // node 0 is a shared nil; a deque grows without copying
  std::vector<int> kids_;                     // every node's items, flat
  std::vector<std::pair<int, int>> kv_;       // every node's pairs, flat
 public:
  size_t node_count() const { return nodes_.size(); }
 private:
  std::vector<std::string> symbols_;
  std::vector<int> objects_;   // object table for '@' links
  int root_ = 0;
};

}  // namespace pif::convert
