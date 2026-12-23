#include "win.h"

namespace pif::winconvert {

std::wstring wide(const std::string& s) {
  const int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), nullptr, 0);
  if (n <= 0) return {};
  std::wstring out(static_cast<size_t>(n), L'\0');
  MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), static_cast<int>(s.size()), &out[0], n);
  return out;
}

std::string narrow(const std::wstring& s) {
  const int len = static_cast<int>(s.size());
  const int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), len, nullptr, 0, nullptr, nullptr);
  if (n <= 0) return {};
  std::string out(static_cast<size_t>(n), '\0');
  WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.data(), len, &out[0], n, nullptr, nullptr);
  return out;
}

HMODULE system_dll(const wchar_t* name) { return LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32); }

bool read_all(HANDLE h, void* data, size_t n) {
  auto* p = static_cast<char*>(data);
  while (n > 0) {
    DWORD got = 0;
    if (!ReadFile(h, p, static_cast<DWORD>(n < 65536 ? n : 65536), &got, nullptr) || got == 0) return false;
    p += got;
    n -= got;
  }
  return true;
}

bool write_all(HANDLE h, const void* data, size_t n) {
  auto* p = static_cast<const char*>(data);
  while (n > 0) {
    DWORD put = 0;
    if (!WriteFile(h, p, static_cast<DWORD>(n < 65536 ? n : 65536), &put, nullptr) || put == 0) return false;
    p += put;
    n -= put;
  }
  return true;
}

bool in_app_container(HANDLE process) {
  Handle token;
  DWORD value = 0, size = 0;
  return OpenProcessToken(process, TOKEN_QUERY, token.out()) &&
         GetTokenInformation(token.get(), TokenIsAppContainer, &value, sizeof value, &size) && value != 0;
}

}  // namespace pif::winconvert
