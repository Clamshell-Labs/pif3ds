#pragma once
// Reads a Ruby Marshal file in place. convert/marshal.h builds a node for every
// value, which for Data/PkmnAnimations.rxdata (12 MB, about nine million of
// them) would take more memory than the 3DS has. This keeps the file's bytes,
// where each object starts, and nothing else.
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace pif::convert {

class MarshalScan {
 public:
  // Walks the whole file once; false if any of it makes no sense. The bytes
  // must outlive this.
  bool open(const uint8_t* data, size_t size);

  // A value: where it starts in the file. 0 = nil.
  using Ref = size_t;
  Ref root() const { return root_; }
  bool is_nil(Ref v) const { return v == 0 || p_[v] == '0'; }

  // The elements of an Array (or of a class made from it); empty for anything else.
  std::vector<Ref> items(Ref v) const;
  // "@name" of an object; 0 if it has none.
  Ref ivar(Ref v, std::string_view name) const;
  // Integer or Float as a number; `none` for anything else.
  double number(Ref v, double none = 0) const;
  int integer(Ref v, int none = 0) const;
  std::string text(Ref v) const;               // String or Symbol; "" for anything else
  std::string_view dump(Ref v) const;          // the bytes of a _dump (Color, Tone)

 private:
  struct Cursor {
    size_t at;
    bool bad = false;
  };
  uint8_t byte(Cursor& c) const;
  int64_t fixnum(Cursor& c) const;
  std::string_view bytes(Cursor& c) const;
  std::string_view symbol(Cursor& c, std::vector<std::string_view>* add) const;
  // Past one value. On the first walk, record collects objects and symbols.
  void skip(Cursor& c, int depth, bool record);
  size_t next(size_t at) const;
  // Follows links and wrappers down to the value itself.
  size_t resolve(Ref v) const;

  const uint8_t* p_ = nullptr;
  size_t n_ = 0;
  Ref root_ = 0;
  std::vector<uint32_t> objects_;
  std::vector<std::string_view> symbols_;
};

}  // namespace pif::convert
