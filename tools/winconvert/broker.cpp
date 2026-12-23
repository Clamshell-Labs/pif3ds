#include "broker.h"

#include <userenv.h>

#include <algorithm>
#include <memory>

#include "convert/limits.h"
#include "policy.h"

namespace pif::winconvert {

namespace {

// ---- paths ----------------------------------------------------------------

// Past MAX_PATH, and taken literally: no "..", no device names.
std::wstring raw(const std::wstring& full) {
  if (full.compare(0, 4, L"\\\\?\\") == 0) return full;
  if (full.compare(0, 2, L"\\\\") == 0) return L"\\\\?\\UNC" + full.substr(1);
  return L"\\\\?\\" + full;
}

std::wstring join(const std::wstring& dir, const std::wstring& name) {
  return !dir.empty() && dir.back() == L'\\' ? dir + name : dir + L"\\" + name;
}

// Where an open file really is, with links and junctions followed.
std::wstring final_path(HANDLE h) {
  std::wstring p(1024, L'\0');
  DWORD n = GetFinalPathNameByHandleW(h, &p[0], static_cast<DWORD>(p.size()), FILE_NAME_NORMALIZED);
  if (n >= p.size()) {
    p.resize(n + 1);
    n = GetFinalPathNameByHandleW(h, &p[0], static_cast<DWORD>(p.size()), FILE_NAME_NORMALIZED);
  }
  p.resize(n < p.size() ? n : 0);
  return p;
}

std::wstring final_folder(const std::wstring& dir) {
  Handle h(CreateFileW(raw(dir).c_str(), FILE_READ_ATTRIBUTES, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                       OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr));
  return h ? final_path(h.get()) : std::wstring();
}

bool same_or_inside(const std::wstring& path, const std::wstring& folder) {
  if (folder.empty() || path.size() <= folder.size()) return false;
  if (CompareStringOrdinal(path.data(), static_cast<int>(folder.size()), folder.data(), static_cast<int>(folder.size()), TRUE) != CSTR_EQUAL)
    return false;
  return folder.back() == L'\\' || path[folder.size()] == L'\\';
}

bool make_folders(const std::wstring& dir) {
  if (is_folder(dir)) return true;
  const size_t slash = dir.find_last_of(L'\\');
  if (slash == std::wstring::npos || slash < 3 || !make_folders(dir.substr(0, slash))) return false;
  return CreateDirectoryW(raw(dir).c_str(), nullptr) || is_folder(dir);
}

constexpr size_t kMaxListing = 256u << 20;  // all the names together

// The game's own folders under root, without following links out of it.
void list_folder(const std::wstring& root, const std::wstring& rel, int depth, std::unordered_set<std::string>* names, size_t* bytes) {
  WIN32_FIND_DATAW d;
  HANDLE find = FindFirstFileExW(join(raw(root), rel.empty() ? L"*" : rel + L"\\*").c_str(), FindExInfoBasic, &d, FindExSearchNameMatch,
                                 nullptr, FIND_FIRST_EX_LARGE_FETCH);
  if (find == INVALID_HANDLE_VALUE) return;
  std::vector<std::wstring> folders;
  do {
    const std::wstring name = d.cFileName;
    if (name == L"." || name == L"..") continue;
    const bool folder = (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
    if ((d.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && IsReparseTagNameSurrogate(d.dwReserved0)) continue;  // link or junction
    if (rel.empty()) {
      bool wanted = false;
      for (const wchar_t* top : {L"Data", L"Graphics", L"Audio", L"Fonts"})
        if (CompareStringOrdinal(name.c_str(), -1, top, -1, TRUE) == CSTR_EQUAL) wanted = true;
      if (!folder || !wanted) continue;
    }
    const std::wstring path = rel.empty() ? name : rel + L"\\" + name;
    if (folder) {
      folders.push_back(path);
      continue;
    }
    std::string n = narrow(path);
    std::replace(n.begin(), n.end(), '\\', '/');
    if (n.empty() || n.size() > kMaxText - 16 || names->size() >= convert::kMaxGameEntries || *bytes > kMaxListing) continue;
    *bytes += n.size() + 1;
    names->insert(std::move(n));
  } while (FindNextFileW(find, &d));
  FindClose(find);
  if (depth < convert::kMaxFolderDepth)
    for (const std::wstring& f : folders) list_folder(root, f, depth + 1, names, bytes);
}

// ---- the sandbox ------------------------------------------------------------

struct Sandbox {
  PSID sid = nullptr;
  bool profile = false;
  ~Sandbox() {
    if (profile) {
      HRESULT(WINAPI * remove)(PCWSTR);
      if (load(system_dll(L"userenv.dll"), "DeleteAppContainerProfile", &remove)) remove(name());
    }
    if (sid) FreeSid(sid);
  }
  static const wchar_t* name() {
    static wchar_t text[48];
    if (!text[0]) wsprintf_name(text);
    return text;
  }
  bool make() {
    HRESULT(WINAPI * create)(PCWSTR, PCWSTR, PCWSTR, PSID_AND_ATTRIBUTES, DWORD, PSID*);
    profile = load(system_dll(L"userenv.dll"), "CreateAppContainerProfile", &create) &&
              SUCCEEDED(create(name(), L"PIF-3DS converter", L"Reads the game files", nullptr, 0, &sid));
    return profile;
  }

 private:
  // One name per run, so two converters share nothing.
  static void wsprintf_name(wchar_t* out) {
    const std::wstring n = L"PIF3DS.Converter." + std::to_wstring(GetCurrentProcessId()) + L"." + std::to_wstring(GetTickCount64() % 1000000);
    std::copy(n.begin(), n.end(), out);
  }
};

constexpr DWORD64 kMitigations =
    PROCESS_CREATION_MITIGATION_POLICY_DEP_ENABLE | PROCESS_CREATION_MITIGATION_POLICY_FORCE_RELOCATE_IMAGES_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_HEAP_TERMINATE_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_BOTTOM_UP_ASLR_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_HIGH_ENTROPY_ASLR_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_STRICT_HANDLE_CHECKS_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_WIN32K_SYSTEM_CALL_DISABLE_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_EXTENSION_POINT_DISABLE_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_PROHIBIT_DYNAMIC_CODE_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_BLOCK_NON_MICROSOFT_BINARIES_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_FONT_DISABLE_ALWAYS_ON | PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_REMOTE_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_NO_LOW_LABEL_ALWAYS_ON |
    PROCESS_CREATION_MITIGATION_POLICY_IMAGE_LOAD_PREFER_SYSTEM32_ALWAYS_ON;
constexpr SIZE_T kWorkerMemory = SIZE_T{3} << 30;  // a conversion peaks well under 1 GB

// One process, limited memory, nothing left behind when the window closes.
Handle make_job() {
  Handle job(CreateJobObjectW(nullptr, nullptr));
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
  limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_ACTIVE_PROCESS | JOB_OBJECT_LIMIT_PROCESS_MEMORY |
                                            JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_DIE_ON_UNHANDLED_EXCEPTION;
  limits.BasicLimitInformation.ActiveProcessLimit = 1;
  limits.ProcessMemoryLimit = kWorkerMemory;
  JOBOBJECT_BASIC_UI_RESTRICTIONS ui{JOB_OBJECT_UILIMIT_DESKTOP | JOB_OBJECT_UILIMIT_DISPLAYSETTINGS | JOB_OBJECT_UILIMIT_EXITWINDOWS |
                                     JOB_OBJECT_UILIMIT_GLOBALATOMS | JOB_OBJECT_UILIMIT_HANDLES | JOB_OBJECT_UILIMIT_READCLIPBOARD |
                                     JOB_OBJECT_UILIMIT_SYSTEMPARAMETERS | JOB_OBJECT_UILIMIT_WRITECLIPBOARD};
  if (!job || !SetInformationJobObject(job.get(), JobObjectExtendedLimitInformation, &limits, sizeof limits) ||
      !SetInformationJobObject(job.get(), JobObjectBasicUIRestrictions, &ui, sizeof ui))
    return Handle();
  return job;
}

std::wstring own_path() {
  std::wstring p(32768, L'\0');
  p.resize(GetModuleFileNameW(nullptr, &p[0], static_cast<DWORD>(p.size())));
  return p;
}

}  // namespace

bool is_folder(const std::wstring& path) {
  const DWORD a = GetFileAttributesW(raw(path).c_str());
  return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY);
}

bool is_file(const std::wstring& path) {
  const DWORD a = GetFileAttributesW(raw(path).c_str());
  return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

bool Broker::start(const Job& job, std::string* error) {
  // The worker's ends of the two pipes are the only handles it gets.
  SECURITY_ATTRIBUTES inherit{sizeof inherit, nullptr, TRUE};
  Handle child_in, child_out;
  if (!CreatePipe(child_in.out(), out_.out(), &inherit, 0) || !CreatePipe(in_.out(), child_out.out(), &inherit, 0) ||
      !SetHandleInformation(out_.get(), HANDLE_FLAG_INHERIT, 0) || !SetHandleInformation(in_.get(), HANDLE_FLAG_INHERIT, 0)) {
    *error = "Windows couldn't make a pipe.";
    return false;
  }
  auto number = [](HANDLE h) { return std::to_wstring(reinterpret_cast<uintptr_t>(h)); };
  std::wstring kinds;
  for (const std::wstring& s : job.sources) kinds += is_folder(s) ? L'f' : L'z';
#ifdef PIF_SANDBOX_PROBE
  if (!probe.empty()) kinds = L"p" + probe;
#endif
  const std::wstring exe = own_path();
  const std::wstring line = L"\"" + exe + L"\" --worker " + number(child_in.get()) + L" " + number(child_out.get()) + L" \"" + kinds + L"\"";
  wchar_t windows[MAX_PATH] = L"", system[MAX_PATH] = L"";
  if (exe.empty() || !GetWindowsDirectoryW(windows, MAX_PATH) || !GetSystemDirectoryW(system, MAX_PATH)) {
    *error = "Windows didn't say where it is.";
    return false;
  }
  // Nothing of the player's environment. CreateProcess won't make an
  // AppContainer without a LOCALAPPDATA to point at the container (error 203),
  // so there is one that says nothing about the player.
  std::wstring env = L"LOCALAPPDATA=" + std::wstring(system);
  env += L'\0';
  env += L"SystemRoot=" + std::wstring(windows);
  env += L'\0';
  env += L'\0';

  Handle limits = make_job();
  Sandbox box;
  PROCESS_INFORMATION pi{};
  bool started = false;
  DWORD why = 0;
#ifdef PIF_NO_SANDBOX
  {  // Wine has no AppContainer: builds for testing under it only (the Makefile's win-converter-wine)
    STARTUPINFOW si{};
    si.cb = sizeof si;
    std::wstring cmd = line;
    started = CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, TRUE, CREATE_SUSPENDED | CREATE_NO_WINDOW, nullptr, system, &si, &pi);
    why = GetLastError();
  }
#else
  // Windows starts nothing in a container it hasn't registered. That makes a
  // folder in AppData, which goes again as soon as the worker has started.
  if (limits && box.make()) {
    SECURITY_CAPABILITIES caps{box.sid, nullptr, 0, 0};  // no capabilities: no network, no libraries, no devices
    HANDLE handles[] = {child_in.get(), child_out.get()};
    HANDLE jobs[] = {limits.get()};
    DWORD64 mitigations = kMitigations;
    DWORD no_children = PROCESS_CREATION_CHILD_PROCESS_RESTRICTED;
    DWORD no_all_packages = PROCESS_CREATION_ALL_APPLICATION_PACKAGES_OPT_OUT;
    const struct {
      DWORD_PTR id;
      void* value;
      SIZE_T size;
    } attributes[] = {{PROC_THREAD_ATTRIBUTE_SECURITY_CAPABILITIES, &caps, sizeof caps},
                      {PROC_THREAD_ATTRIBUTE_HANDLE_LIST, handles, sizeof handles},
                      {PROC_THREAD_ATTRIBUTE_JOB_LIST, jobs, sizeof jobs},
                      {PROC_THREAD_ATTRIBUTE_MITIGATION_POLICY, &mitigations, sizeof mitigations},
                      {PROC_THREAD_ATTRIBUTE_CHILD_PROCESS_POLICY, &no_children, sizeof no_children},
                      {PROC_THREAD_ATTRIBUTE_ALL_APPLICATION_PACKAGES_POLICY, &no_all_packages, sizeof no_all_packages}};
    const DWORD count = static_cast<DWORD>(std::size(attributes));
    // Every protection or none: if Windows refuses one, there is no worker.
    // Only the test build ever leaves one out, to say which was refused.
    auto spawn = [&](DWORD without) {
      SIZE_T size = 0;
      InitializeProcThreadAttributeList(nullptr, count, 0, &size);
      std::unique_ptr<char[]> memory(new char[size]);
      auto* list = reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(memory.get());
      bool ready = InitializeProcThreadAttributeList(list, count, 0, &size) != 0;
      if (!ready) {
        why = GetLastError();
        return false;
      }
      for (DWORD i = 0; i < count && ready; ++i)
        if (i != without) ready = UpdateProcThreadAttribute(list, 0, attributes[i].id, attributes[i].value, attributes[i].size, nullptr, nullptr) != 0;
      STARTUPINFOEXW si{};
      si.StartupInfo.cb = sizeof si;
      si.lpAttributeList = list;
      std::wstring cmd = line;
      const bool ok = ready && CreateProcessW(exe.c_str(), &cmd[0], nullptr, nullptr, TRUE,
                                              CREATE_SUSPENDED | CREATE_NO_WINDOW | CREATE_UNICODE_ENVIRONMENT | EXTENDED_STARTUPINFO_PRESENT,
                                              &env[0], system, &si.StartupInfo, &pi);
      why = ok ? 0 : GetLastError();
      DeleteProcThreadAttributeList(list);
      return ok;
    };
    started = spawn(count);
#ifdef PIF_SANDBOX_PROBE
    if (!started) {
      const DWORD first = why;
      auto tried = [&](const std::string& what, bool ok) {
        if (job.log) job.log("  " + what + ": " + (ok ? "starts" : "error " + std::to_string(why)));
        if (!ok) return;
        TerminateProcess(pi.hProcess, 1);
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        pi = {};
      };
      if (job.log) job.log("not started, error " + std::to_string(first));
      for (DWORD i = 0; i < count; ++i) tried("without attribute " + std::to_string(i), spawn(i));
      for (int bit = 0; bit < 64; ++bit) {
        if (!(kMitigations >> bit & 1)) continue;
        mitigations = kMitigations & ~(DWORD64{1} << bit);
        tried("without mitigation bit " + std::to_string(bit), spawn(count));
      }
      why = first;
    }
#endif
  }
#endif
  if (!started) {
    *error = "Windows couldn't start the protected process that reads the game (error " + std::to_string(why) +
             "). This needs Windows 10 or 11, 64-bit.";
    return false;
  }
  Handle thread(pi.hThread);
  {
    EnterCriticalSection(&lock_);
    process_ = Handle(pi.hProcess);
    job_ = std::move(limits);
    LeaveCriticalSection(&lock_);
  }
#ifndef PIF_NO_SANDBOX
  BOOL in_job = FALSE;
  if (!in_app_container(process_.get()) || !IsProcessInJob(process_.get(), job_.get(), &in_job) || !in_job) {
    TerminateProcess(process_.get(), 1);
    *error = "The protected process didn't start protected, so nothing was read.";
    return false;
  }
#endif
  ResumeThread(thread.get());
  return true;
}

bool Broker::serve(const Job& job, std::string* error) {
  std::vector<std::unordered_set<std::string>> listed(job.sources.size());
  std::vector<bool> is_zip;
  std::vector<std::wstring> roots;
  for (const std::wstring& s : job.sources) {
    is_zip.push_back(!is_folder(s));
    roots.push_back(is_zip.back() ? std::wstring() : final_folder(s));
  }
  const std::wstring out_root = final_folder(job.out_dir);
  std::string current;  // the game file read last, for the message after a crash

  auto reply = [&](bool ok, HANDLE h = nullptr, uint32_t size = 0) {
    const Reply r{ok ? 1u : 0u, size, static_cast<uint64_t>(reinterpret_cast<uintptr_t>(h))};
    return write_all(out_.get(), &r, sizeof r);
  };
  auto out_path = [&](const std::string& name) { return raw(join(job.out_dir, wide(name))); };

  auto open = [&](const std::string& text, uint32_t mode) {
    const Target t = resolve(text, listed, is_zip);
    Handle h;
    DWORD access = FILE_READ_DATA | FILE_READ_ATTRIBUTES | SYNCHRONIZE;
    if (t.kind == Target::Kind::Zip && mode == static_cast<uint32_t>(Mode::Read)) {
      h = Handle(CreateFileW(raw(job.sources[t.source]).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
    } else if (t.kind == Target::Kind::Game && mode == static_cast<uint32_t>(Mode::Read)) {
      std::wstring rel = wide(t.name);
      std::replace(rel.begin(), rel.end(), L'/', L'\\');
      h = Handle(CreateFileW(raw(join(job.sources[t.source], rel)).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                             FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
      // A folder may have become a link since it was listed.
      if (h && !same_or_inside(final_path(h.get()), roots[t.source])) h.reset();
      current = t.name;
    } else if (t.kind == Target::Kind::Out && mode == static_cast<uint32_t>(Mode::Read)) {
      h = Handle(CreateFileW(out_path(t.name).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr));
      if (h && !same_or_inside(final_path(h.get()), out_root)) h.reset();
    } else if (t.kind == Target::Kind::Out && mode <= static_cast<uint32_t>(Mode::Update) && is_writable(t.name)) {
      // Always a new file, so a link left under this name is not written through.
      DeleteFileW(out_path(t.name).c_str());
      h = Handle(CreateFileW(out_path(t.name).c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW, 0, nullptr));
      if (h && !same_or_inside(final_path(h.get()), out_root)) h.reset();
      access |= FILE_WRITE_DATA | FILE_APPEND_DATA;
    }
    if (h && GetFileType(h.get()) != FILE_TYPE_DISK) h.reset();
    // The worker's copy can read (and write) the contents, not rename, delete or share the file.
    HANDLE theirs = nullptr;
    if (h && !DuplicateHandle(GetCurrentProcess(), h.get(), process_.get(), &theirs, access, FALSE, 0)) theirs = nullptr;
    return reply(theirs != nullptr, theirs);
  };

  RequestHeader r{};
  std::string text;
  while (read_all(in_.get(), &r, sizeof r)) {
    if (r.length > kMaxText) break;
    text.assign(r.length, '\0');
    if (r.length && !read_all(in_.get(), &text[0], r.length)) break;
    bool ok = false;
    switch (static_cast<Request>(r.kind)) {
      case Request::Open: ok = open(text, r.arg0); break;
      case Request::Remove: {
        const Target t = resolve(text, listed, is_zip);
        ok = reply(t.kind == Target::Kind::Out && DeleteFileW(out_path(t.name).c_str()));
        break;
      }
      case Request::Rename: {
        const Target t = resolve(text, listed, is_zip);
        const bool tmp = t.kind == Target::Kind::Out && t.name.size() > 4 && t.name.compare(t.name.size() - 4, 4, ".tmp") == 0;
        ok = reply(tmp && MoveFileExW(out_path(t.name).c_str(), out_path(t.name.substr(0, t.name.size() - 4)).c_str(), MOVEFILE_REPLACE_EXISTING));
        break;
      }
      case Request::List: {
        size_t i = 0;
        while (i < is_zip.size() && (is_zip[i] || text != "game" + std::to_string(i))) ++i;
        if (i == is_zip.size() || !listed[i].empty()) {
          ok = reply(false);
          break;
        }
        size_t bytes = 0;
        list_folder(job.sources[i], L"", 0, &listed[i], &bytes);
        std::string all;
        all.reserve(bytes);
        for (const std::string& n : listed[i]) (all += n) += '\0';
        ok = reply(true, nullptr, static_cast<uint32_t>(all.size())) && write_all(out_.get(), all.data(), all.size());
        break;
      }
      case Request::Progress:
        if (job.progress) job.progress(printable(text, 80), std::min(r.arg0, r.arg1), r.arg1);
        ok = reply(true);
        break;
      case Request::Log:
        if (job.log) job.log(printable(text));
        ok = reply(true);
        break;
      case Request::Finish:
        reply(true);
        if (r.arg0 == 1) return true;
        *error = printable(text);
        if (error->empty()) *error = "The conversion failed.";
        return false;
    }
    if (!ok) break;  // not a request the worker makes, or it is gone
  }
  *error = "A game file is damaged or not what it should be, so the conversion was stopped safely.";
  if (!current.empty()) *error += " The last file read was " + printable(current, 120) + ".";
  return false;
}

std::string Broker::run(const Job& job) {
  std::string error;
  if (!make_folders(job.out_dir)) return "The folder for the packs can't be made: " + narrow(job.out_dir);
  if (cancelled_) return "Cancelled.";
  const bool ok = start(job, &error) && serve(job, &error);
  EnterCriticalSection(&lock_);
  if (job_) TerminateJobObject(job_.get(), 1);
  if (process_) {
    TerminateProcess(process_.get(), 1);  // it has nothing left to do either way
    WaitForSingleObject(process_.get(), 10000);
  }
  process_.reset();
  job_.reset();
  LeaveCriticalSection(&lock_);
  in_.reset();
  out_.reset();
  if (ok) return "";
  // Half-written files are no use to anyone.
  WIN32_FIND_DATAW d;
  const HANDLE find = FindFirstFileW(raw(join(job.out_dir, L"*")).c_str(), &d);
  if (find != INVALID_HANDLE_VALUE) {
    do {
      const std::string name = narrow(d.cFileName);
      if (is_writable(name) && name != "sprites.stamp") DeleteFileW(raw(join(job.out_dir, d.cFileName)).c_str());
    } while (FindNextFileW(find, &d));
    FindClose(find);
  }
  return cancelled_ ? "Cancelled." : error;
}

void Broker::cancel() {
  cancelled_ = true;
  EnterCriticalSection(&lock_);
  if (job_) TerminateJobObject(job_.get(), 1);
  if (process_) TerminateProcess(process_.get(), 1);
  LeaveCriticalSection(&lock_);
}

}  // namespace pif::winconvert
