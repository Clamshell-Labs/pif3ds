#pragma once
// What the converter's worker may ask of the window's process, and how it asks
// (docs/PC_CONVERTER_SECURITY.md). No Windows code here, so the unit tests cover it.
//
// The worker parses untrusted game files, so everything it sends is untrusted
// too: requests have a fixed shape and size, and names are matched against what
// may exist instead of being cleaned up.
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace pif::winconvert {

enum class Request : uint32_t {
  Open = 1,      // arg0 = Mode, text = name; the reply carries a handle
  Remove = 2,    // text = name
  Rename = 3,    // text = the .tmp name; it takes the name without .tmp
  List = 4,      // text = "game0": the reply is followed by `size` bytes, names ending in NUL
  Progress = 5,  // arg0 of arg1 done, text = the step
  Log = 6,       // text = a line
  Finish = 7,    // arg0 = 1 for success, text = the error otherwise
};
enum class Mode : uint32_t { Read = 0, Write = 1, Update = 2 };

constexpr uint32_t kMaxText = 2048;
struct RequestHeader {
  uint32_t kind, arg0, arg1, length;  // then `length` bytes of text
};
struct Reply {
  uint32_t ok, size;
  uint64_t handle;
};
static_assert(sizeof(RequestHeader) == 16 && sizeof(Reply) == 16, "the two processes share these");

// Names the worker uses: "zip0", "game0/Data/Map001.rxdata", "out/data.pak".
struct Target {
  enum class Kind { None, Zip, Game, Out } kind = Kind::None;
  size_t source = 0;  // which of the files or folders the player chose
  std::string name;   // Game: a path from its listing; Out: a bare file name
};

// `listed[i]` = the files of source i if it is a folder (as listed to the
// worker), empty if it is a zip. Kind::None = refuse.
Target resolve(const std::string& text, const std::vector<std::unordered_set<std::string>>& listed,
               const std::vector<bool>& is_zip);

// The converter's own files, and nothing else: map_042.pak, data.pak, convert.stamp...
bool is_output(const std::string& name);
// Files being written: a .tmp of one of those, mons.scratch or sprites.stamp.
bool is_writable(const std::string& name);

// Text from the worker as one line that is safe to show: no control characters, not long.
std::string printable(const std::string& text, size_t max = 300);

}  // namespace pif::winconvert
