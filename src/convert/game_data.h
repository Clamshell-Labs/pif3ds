#pragma once
// Loading the game's compiled data and reading its version (twin of
// GameSource#version and RMXP.load in the Ruby exporter).
#include <string>
#include <vector>

#include "convert/game_files.h"
#include "convert/marshal.h"

namespace pif::convert {

struct GameVersion {
  std::string game;       // Settings GAME_VERSION_NUMBER (6.9+) or GAME_VERSION; "" if not found
  std::string data_file;  // Data/VERSION; "" if absent
};

GameVersion read_game_version(const GameFiles& files);

// The 16-byte key 6.x XORs its GameData .dat files with, from the player's own
// Data/Scripts/**/*Encryption*.rb (ENCRYPTION_KEY = [0x.., ...]); empty if none.
std::vector<uint8_t> read_xor_key(const GameFiles& files);

// Reads a Marshal file, XOR-decoding it first when it isn't plain Marshal (as
// the game's GameData.load does). False with m->error() set on failure.
bool load_marshal(const GameFiles& files, const std::string& rel, const std::vector<uint8_t>& key,
                  std::vector<uint8_t>* buf, Marshal* m);

}  // namespace pif::convert
