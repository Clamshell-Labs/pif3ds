// The first code of the program that runs, before the C++ runtime's own.
//
// GCC's stack protector (libssp) picks its random number at start-up through
// Windows' cryptography, which loads cryptbase.dll, and does that before
// WinMain can say where DLLs may come from. A cryptbase.dll planted next to
// the .exe would run. So libssp's start-up is replaced with this.
#include <cstdint>

#include "win.h"

extern "C" {
void* __stack_chk_guard = nullptr;
[[noreturn]] void __stack_chk_fail() {
  TerminateProcess(GetCurrentProcess(), 0xC0000409);  // STATUS_STACK_BUFFER_OVERRUN
  __builtin_trap();
}
[[noreturn]] void __chk_fail() { __stack_chk_fail(); }  // a buffer check failed (_FORTIFY_SOURCE)
}

namespace {
__attribute__((constructor(101), no_stack_protector)) void start() {
  // DLLs come from System32, never from this folder or the current one. Without that, nothing runs.
  if (!SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32) || !SetDllDirectoryW(L"")) TerminateProcess(GetCurrentProcess(), 5);
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX | SEM_NOGPFAULTERRORBOX);
  HeapSetInformation(nullptr, HeapEnableTerminationOnCorruption, nullptr, 0);
  uintptr_t guard = 0;
  BOOLEAN(WINAPI * random)(PVOID, ULONG);
  if (!pif::winconvert::load(pif::winconvert::system_dll(L"advapi32.dll"), "SystemFunction036", &random) || !random(&guard, sizeof guard)) {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    guard = (static_cast<uintptr_t>(t.QuadPart) * 0x9E3779B97F4A7C15ull) ^ reinterpret_cast<uintptr_t>(&t) ^ (uintptr_t{GetCurrentProcessId()} << 32);
  }
  __stack_chk_guard = reinterpret_cast<void*>(guard & ~uintptr_t{0xFF});  // a zero byte stops string copies
}
}  // namespace
