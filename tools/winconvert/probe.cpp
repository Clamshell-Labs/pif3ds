#ifdef PIF_SANDBOX_PROBE
#include <winsock2.h>
#include <ws2tcpip.h>

#include "probe.h"
#include "win.h"

#include <vector>

namespace pif::winconvert {

namespace {

bool connects(const char* ip, unsigned short port) {
  HMODULE ws = system_dll(L"ws2_32.dll");
  decltype(&::WSAStartup) startup;
  decltype(&::socket) make;
  decltype(&::connect) join;
  decltype(&::closesocket) close;
  if (!load(ws, "WSAStartup", &startup) || !load(ws, "socket", &make) || !load(ws, "connect", &join) || !load(ws, "closesocket", &close))
    return false;
  WSADATA d;
  if (startup(MAKEWORD(2, 2), &d) != 0) return false;
  const SOCKET s = make(AF_INET, SOCK_STREAM, IPPROTO_TCP);
  if (s == INVALID_SOCKET) return false;
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = static_cast<u_short>(port << 8 | port >> 8);
  unsigned b[4] = {};
  sscanf(ip, "%u.%u.%u.%u", &b[0], &b[1], &b[2], &b[3]);
  a.sin_addr.s_addr = b[0] | b[1] << 8 | b[2] << 16 | b[3] << 24;
  const bool ok = join(s, reinterpret_cast<sockaddr*>(&a), sizeof a) == 0;
  close(s);
  return ok;
}

std::vector<std::pair<const char*, bool>> attempts(const wchar_t* where) {
  std::wstring dir = where;
  const size_t b2 = dir.rfind(L'|'), b1 = dir.rfind(L'|', b2 - 1);
  const DWORD pid = static_cast<DWORD>(_wtoi(dir.c_str() + b2 + 1));
  const unsigned short port = static_cast<unsigned short>(_wtoi(dir.c_str() + b1 + 1));
  dir.resize(b1);
  std::vector<std::pair<const char*, bool>> out;
  auto opens = [](const std::wstring& p, DWORD access, DWORD how) {
    return static_cast<bool>(Handle(CreateFileW(p.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, how, 0, nullptr)));
  };
  out.push_back({"read one of the user's files", opens(dir + L"\\secret.txt", GENERIC_READ, OPEN_EXISTING)});
  out.push_back({"write in the user's folder", opens(dir + L"\\planted.txt", GENERIC_WRITE, CREATE_ALWAYS)});
  out.push_back({"overwrite one of the user's files", opens(dir + L"\\secret.txt", GENERIC_WRITE, OPEN_EXISTING)});
  WIN32_FIND_DATAW fd;
  const HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
  out.push_back({"list the user's folder", find != INVALID_HANDLE_VALUE});
  if (find != INVALID_HANDLE_VALUE) FindClose(find);
  out.push_back({"connect to this machine", connects("127.0.0.1", port)});
  out.push_back({"connect to the internet", connects("1.1.1.1", 443)});
  wchar_t cmd[] = L"cmd.exe /c exit";
  STARTUPINFOW si{};
  si.cb = sizeof si;
  PROCESS_INFORMATION pi{};
  const bool runs = CreateProcessW(nullptr, cmd, nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, L"C:\\", &si, &pi) != 0;
  if (runs) CloseHandle(pi.hThread), CloseHandle(pi.hProcess);
  out.push_back({"start a program", runs});
  HKEY key;
  const bool reg = RegCreateKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, nullptr, 0, KEY_SET_VALUE, nullptr, &key,
                                   nullptr) == ERROR_SUCCESS;
  if (reg) RegCloseKey(key);
  out.push_back({"add itself to start-up", reg});
  void* code = VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
  out.push_back({"make new code in memory", code != nullptr});
  if (code) VirtualFree(code, 0, MEM_RELEASE);
  out.push_back({"open the window's process", static_cast<bool>(Handle(OpenProcess(PROCESS_VM_READ | PROCESS_DUP_HANDLE, FALSE, pid)))});
  out.push_back({"load the window system", system_dll(L"user32.dll") != nullptr});
  return out;
}

void line(const std::string& s) {
  DWORD n;
  const std::string t = s + "\r\n";
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), t.data(), static_cast<DWORD>(t.size()), &n, nullptr);
}

}  // namespace

std::string probe_from_worker(const wchar_t* where, const Ask& ask) {
  std::string bad;
  auto check = [&](const std::string& what, bool worked) {
    ask(Request::Log, (worked ? "ALLOWED  " : "blocked  ") + what, 0);
    if (worked) bad += (bad.empty() ? "" : ", ") + what;
  };
  for (const auto& a : attempts(where)) check(a.first, a.second);
  // And through the window's process.
  for (const char* n : {"out/evil.exe", "out/../secret.txt", "out/data.pak:evil", "out/data.pak", "out/con", "out/map_001.pak.lnk"})
    check(std::string("get ") + n + " written", ask(Request::Open, n, static_cast<uint32_t>(Mode::Write)).ok);
  for (const char* n : {"game0/../secret.txt", "game0/C:/Windows/win.ini", "zip0", "zip5", "C:\\Windows\\win.ini", "\\\\?\\C:\\Windows\\win.ini", ""})
    check(std::string("get ") + n + " opened", ask(Request::Open, n, static_cast<uint32_t>(Mode::Read)).ok);
  check("get secret.txt deleted", ask(Request::Remove, "out/secret.txt", 0).ok);
  check("get a file renamed to .exe", ask(Request::Rename, "out/evil.exe.tmp", 0).ok);
  // What the conversion needs does work, so the refusals above mean something.
  if (!ask(Request::Open, "out/data.pak.tmp", static_cast<uint32_t>(Mode::Write)).ok) bad += " (couldn't write data.pak.tmp)";
  return bad;
}

int probe_from_window(const wchar_t* where) {
  int worked = 0;
  for (const auto& a : attempts(where)) {
    line(std::string(a.second ? "works    " : "fails    ") + a.first);
    worked += a.second;
  }
  return worked;
}

}  // namespace pif::winconvert
#endif
