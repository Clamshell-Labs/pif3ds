#pragma once
// update.json, attached to every GitHub release (docs/SELF_UPDATE.md §2):
//   { "version": "1.4.0", "min_data_format": 1,
//     "cia": { "name": "pif3ds.cia", "size": 712345, "sha256": "..." },
//     "notes": "Route 3, faster setup." }
// Portable so the host tests cover it; the 3DS side only fetches and installs.
#include <cstdint>
#include <string>

namespace pif::update {

struct Version {
  int major = 0, minor = 0, micro = 0;
  // major*10000 + minor*100 + micro: only ever increases between releases.
  int build() const { return major * 10000 + minor * 100 + micro; }
  std::string str() const;
};

// "1.4.0" or "v1.4.0"; false unless three numbers that fit the CIA title
// version (major and minor 0-63, micro 0-15).
bool parse_version(const std::string& s, Version* out);

struct Manifest {
  Version version;
  int min_data_format = 0;
  std::string cia_name;
  uint64_t cia_size = 0;
  std::string cia_sha256;  // 64 lowercase hex digits
  std::string notes;
};

// False (with *err) on bad JSON or a missing or malformed required field.
bool parse_manifest(const std::string& json, Manifest* out, std::string* err);

// Where releases live. "latest/download" redirects to the newest release's
// file without the GitHub API (no token, no hourly API limit).
inline constexpr const char* kManifestUrl =
    "https://github.com/clamshell-labs/pif3ds/releases/latest/download/update.json";
std::string download_url(const Manifest& m);

}  // namespace pif::update
