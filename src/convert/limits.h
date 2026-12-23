#pragma once
// Limits on what the converter accepts from a "game" it was handed. The files
// are untrusted: anyone can put a zip on a website and call it Infinite Fusion.
// Each limit is several times what the real game (6.9.5) needs; past it a file
// counts as broken (docs/PC_CONVERTER_SECURITY.md).
#include <cstddef>
#include <cstdint>

namespace pif::convert {

constexpr uint64_t kMaxGameFile = 256u << 20;      // one game file, unpacked
constexpr uint64_t kMaxZipIndex = 256u << 20;      // a zip's central directory
constexpr size_t kMaxGameEntries = 2000000;        // files in the game
constexpr int kMaxFolderDepth = 32;
constexpr int64_t kMaxMapId = 9999;                // MapNNN.rxdata
constexpr int kMaxMapSide = 1000;                  // tiles
constexpr int kMaxLiteralDepth = 100;              // nested arrays, hashes, #{} in the game's scripts
constexpr size_t kMaxEventScript = 4096;           // characters of one event script; std::regex recurses per character
constexpr size_t kMaxEventTokens = 1500;
constexpr int kMaxExprDepth = 200;
constexpr size_t kMaxInspect = 64 * 1024;          // text made from a nested array or hash
constexpr int64_t kMaxSpecies = 20000;             // NB_POKEMON
constexpr uint64_t kMaxPackSize = 3u << 30;        // pack offsets are 32 bits

}  // namespace pif::convert
