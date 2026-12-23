#pragma once
// Windows helpers shared by both processes. Only kernel32, advapi32 and msvcrt
// are linked: Windows always takes those from System32, so a DLL planted next
// to the .exe is never loaded, and the worker can run with the window system
// switched off. Everything else is loaded by the window with system_dll().
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>

namespace pif::winconvert {

class Handle {
 public:
  Handle() = default;
  explicit Handle(HANDLE h) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
  Handle(Handle&& o) noexcept : h_(o.h_) { o.h_ = nullptr; }
  Handle& operator=(Handle&& o) noexcept {
    if (this != &o) {
      reset();
      h_ = o.h_;
      o.h_ = nullptr;
    }
    return *this;
  }
  ~Handle() { reset(); }
  void reset() {
    if (h_) CloseHandle(h_);
    h_ = nullptr;
  }
  HANDLE get() const { return h_; }
  HANDLE* out() {
    reset();
    return &h_;
  }
  explicit operator bool() const { return h_ != nullptr; }

 private:
  HANDLE h_ = nullptr;
};

std::wstring wide(const std::string& utf8);    // "" if it isn't UTF-8
std::string narrow(const std::wstring& text);  // "" if it has no UTF-8 form
HMODULE system_dll(const wchar_t* name);       // from System32 only

template <typename F>
bool load(HMODULE dll, const char* name, F* out) {
  *out = reinterpret_cast<F>(reinterpret_cast<void*>(dll ? GetProcAddress(dll, name) : nullptr));
  return *out != nullptr;
}

// All n bytes, or false (the other process is gone).
bool read_all(HANDLE h, void* data, size_t n);
bool write_all(HANDLE h, const void* data, size_t n);

bool in_app_container(HANDLE process);

}  // namespace pif::winconvert
