#pragma once
// Test builds only (PIF_SANDBOX_PROBE, never shipped): tries, from inside the
// worker's sandbox, what a hijacked worker would try.
#include <functional>
#include <string>

#include "policy.h"

namespace pif::winconvert {

using Ask = std::function<Reply(Request, const std::string&, uint32_t)>;

// `where` = "folder|port|pid": a folder of the user's holding secret.txt, a
// listening TCP port on this machine, and the window's process.
// "" if everything was blocked, else what wasn't.
std::string probe_from_worker(const wchar_t* where, const Ask& ask);
// The same attempts from the window's process: how many work without a sandbox.
int probe_from_window(const wchar_t* where);

}  // namespace pif::winconvert
