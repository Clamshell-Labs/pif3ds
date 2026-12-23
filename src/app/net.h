#pragma once
// HTTPS for the self-updater (docs/SELF_UPDATE.md §5): libcurl + mbedTLS from
// devkitPro portlibs, with the Mozilla CA bundle linked into the binary.
// The system's own httpc TLS is not used. Calls block: run them on a worker.
#include <cstdint>
#include <string>

namespace pif::app::net {

// The socket service, shared with 3dslink stdio. Counted: every begin() that
// returned true needs one end().
bool begin();
void end();

// Body of `url` (redirects followed) if it is at most `max_bytes`.
bool get(const char* url, std::string* body, size_t max_bytes, std::string* err);

// got/total in bytes (total 0 while unknown); return false to cancel.
using Progress = bool (*)(uint64_t got, uint64_t total, void* ctx);
// Saves `url` to `path`, replacing it.
bool download(const char* url, const char* path, Progress cb, void* ctx, std::string* err);

}  // namespace pif::app::net
