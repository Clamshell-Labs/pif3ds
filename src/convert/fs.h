#pragma once
// Every file the converter opens, makes, renames or deletes goes through here.
// On the 3DS and Linux that is stdio. The Windows converter does its parsing in
// a process that may not touch the disk at all, and puts requests to the
// process that may in place of these (tools/winconvert).
#include <cstdio>
#include <string>
#include <vector>

namespace pif::convert::fs {

struct Ops {
  std::FILE* (*open)(const char* path, const char* mode);
  bool (*remove)(const char* path);
  bool (*rename)(const char* from, const char* to);  // replaces `to`
  // Every game file under root, relative with '/'; nullptr = walk the folder.
  bool (*list)(const char* root, std::vector<std::string>* files);
};
void set(const Ops& ops);
const Ops& ops();

inline std::FILE* open(const std::string& path, const char* mode) { return ops().open(path.c_str(), mode); }
inline bool remove(const std::string& path) { return ops().remove(path.c_str()); }
inline bool rename(const std::string& from, const std::string& to) { return ops().rename(from.c_str(), to.c_str()); }

}  // namespace pif::convert::fs
