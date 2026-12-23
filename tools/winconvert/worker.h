#pragma once
// The process that parses the game: no disk, no network, no windows, no child
// processes. All it has is two pipes to the window's process.
namespace pif::winconvert {

// `sources` has one letter per file or folder the player chose: z(ip) or f(older).
int run_worker(const wchar_t* read_pipe, const wchar_t* write_pipe, const wchar_t* sources);

}  // namespace pif::winconvert
