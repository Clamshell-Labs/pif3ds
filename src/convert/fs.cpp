#include "convert/fs.h"

namespace pif::convert::fs {

namespace {
Ops g_ops = {
    [](const char* path, const char* mode) { return std::fopen(path, mode); },
    [](const char* path) { return std::remove(path) == 0; },
    [](const char* from, const char* to) {
      std::remove(to);  // FAT rename doesn't replace
      return std::rename(from, to) == 0;
    },
    nullptr,
};
}  // namespace

void set(const Ops& ops) { g_ops = ops; }
const Ops& ops() { return g_ops; }

}  // namespace pif::convert::fs
