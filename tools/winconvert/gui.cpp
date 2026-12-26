#include "gui.h"

#include "win.h"

#include <commctrl.h>
#include <shellapi.h>
#include <shobjidl.h>

#include <memory>
#include <string>
#include <vector>

#include "broker.h"
#include "resource.h"

namespace pif::winconvert {

namespace {

// The window system, loaded here and never in the worker (win.h).
#define PIF_USER32(X) \
  X(RegisterClassExW) X(CreateWindowExW) X(DefWindowProcW) X(ShowWindow) X(GetMessageW) X(TranslateMessage) X(DispatchMessageW) \
  X(IsDialogMessageW) X(PostMessageW) X(PostQuitMessage) X(SendMessageW) X(SetWindowTextW) X(EnableWindow) X(MessageBoxW) X(LoadIconW) \
  X(LoadCursorW) X(DestroyWindow) X(GetSystemMetrics) X(AdjustWindowRect) X(GetDC) X(ReleaseDC) X(SetFocus) X(GetSysColorBrush)
#define PIF_GDI32(X) X(CreateFontW) X(GetDeviceCaps) X(SetBkMode)
#define PIF_SHELL32(X) X(DragAcceptFiles) X(DragQueryFileW) X(DragFinish) X(ShellExecuteW) X(SHCreateItemFromParsingName)
#define PIF_OLE32(X) X(CoInitializeEx) X(CoCreateInstance) X(CoTaskMemFree)
std::string g_missing;  // the first function Windows doesn't have
template <typename F>
bool need(HMODULE dll, const char* name, F* out) {
  if (load(dll, name, out)) return true;
  if (g_missing.empty()) g_missing = name;
  return false;
}
struct Api {
#define X(name) decltype(&::name) name;
  PIF_USER32(X) PIF_GDI32(X) PIF_SHELL32(X) PIF_OLE32(X)
  decltype(&::InitCommonControlsEx) InitCommonControlsEx;
#undef X
  bool open() {
    const HMODULE user = system_dll(L"user32.dll"), gdi = system_dll(L"gdi32.dll"), shell = system_dll(L"shell32.dll"),
                  ole = system_dll(L"ole32.dll");
    // Through the manifest, so this is the side-by-side version 6 in the Windows folder.
    const HMODULE common = LoadLibraryExW(L"comctl32.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    bool ok = true;
#define X(name) ok = need(user, #name, &name) && ok;
    PIF_USER32(X)
#undef X
#define X(name) ok = need(gdi, #name, &name) && ok;
    PIF_GDI32(X)
#undef X
#define X(name) ok = need(shell, #name, &name) && ok;
    PIF_SHELL32(X)
#undef X
#define X(name) ok = need(ole, #name, &name) && ok;
    PIF_OLE32(X)
#undef X
    return need(common, "InitCommonControlsEx", &InitCommonControlsEx) && ok;
  }
} w;

enum Id { kGameFolder = 101, kGameZip, kOutPick, kConvert, kCancel, kOpen };
constexpr UINT kProgress = WM_APP + 1, kDone = WM_APP + 2;
constexpr ULONGLONG kSpace = 1300ull << 20;  // the packs, and one of them twice while it is replaced

struct Update {
  std::wstring step;
  uint32_t done, total;
};

struct Window {
  HWND main = nullptr, game = nullptr, out = nullptr, bar = nullptr, status = nullptr, hint = nullptr;
  HWND pick_folder = nullptr, pick_zip = nullptr, pick_out = nullptr, convert = nullptr, cancel = nullptr, open = nullptr;
  std::vector<std::wstring> sources;
  std::wstring out_dir;
  std::unique_ptr<Broker> broker;
  HANDLE thread = nullptr;
  std::string result;
  bool closing = false;
} g;

std::wstring leaf(const std::wstring& path) { return path.substr(path.find_last_of(L'\\') + 1); }
bool ends_in(const std::wstring& path, const wchar_t* name) { return CompareStringOrdinal(leaf(path).c_str(), -1, name, -1, TRUE) == CSTR_EQUAL; }
std::wstring under(const std::wstring& dir, const wchar_t* name) { return dir.back() == L'\\' ? dir + name : dir + L"\\" + name; }

void refresh() {
  std::wstring shown;
  for (const std::wstring& s : g.sources) shown += (shown.empty() ? L"" : L"  +  ") + (shown.empty() ? s : leaf(s));
  w.SetWindowTextW(g.game, shown.c_str());
  w.SetWindowTextW(g.out, g.out_dir.c_str());
  w.EnableWindow(g.convert, !g.broker && !g.sources.empty() && !g.out_dir.empty());
}

// The packs' own folder in what was picked: the right place on an SD card, else a "packs" folder.
void set_out(const std::wstring& picked) {
  const bool drive = picked.size() == 3 && picked[1] == L':';
  if (is_folder(under(picked, L"Nintendo 3DS")) || is_folder(under(picked, L"3ds")) || (drive && GetDriveTypeW(picked.c_str()) == DRIVE_REMOVABLE))
    g.out_dir = under(picked, L"3ds\\pif3ds\\packs");
  else
    g.out_dir = ends_in(picked, L"packs") ? picked : under(picked, L"packs");
}

// An SD card that has been in a 3DS, if there is one in the PC.
void find_card() {
  const DWORD drives = GetLogicalDrives();
  for (int i = 2; i < 26; ++i) {
    const std::wstring root = {static_cast<wchar_t>(L'A' + i), L':', L'\\'};
    if ((drives >> i & 1) && GetDriveTypeW(root.c_str()) == DRIVE_REMOVABLE && is_folder(under(root, L"Nintendo 3DS"))) return set_out(root);
  }
}

// The game folder, or the one folder in it that holds Data (unzipping often makes two).
std::wstring game_folder(const std::wstring& picked) {
  const wchar_t* const kMarker = L"Data\\MapInfos.rxdata";
  if (is_file(under(picked, kMarker))) return picked;
  WIN32_FIND_DATAW d;
  std::wstring found;
  const HANDLE find = FindFirstFileW(under(picked, L"*").c_str(), &d);
  if (find == INVALID_HANDLE_VALUE) return found;
  do {
    if (d.cFileName[0] != L'.' && is_file(under(under(picked, d.cFileName), kMarker))) found = under(picked, d.cFileName);
  } while (found.empty() && FindNextFileW(find, &d));
  FindClose(find);
  return found;
}

void say(const std::wstring& text) { w.SetWindowTextW(g.status, text.c_str()); }

void set_game(const std::vector<std::wstring>& picked) {
  if (picked.empty() || g.broker) return;
  if (picked.size() == 1 && is_folder(picked[0])) {
    const std::wstring dir = game_folder(picked[0]);
    if (dir.empty()) {
      w.MessageBoxW(g.main, L"That folder doesn't look like Infinite Fusion.\n\nPick the folder that has the game's Data, Graphics, Audio and Fonts folders in it.",
                    L"PIF-3DS converter", MB_OK | MB_ICONWARNING);
      return;
    }
    g.sources = {dir};
  } else {
    std::vector<std::wstring> zips;
    for (const std::wstring& p : picked)
      if (is_file(p) && p.size() > 4 && CompareStringOrdinal(p.c_str() + p.size() - 4, 4, L".zip", 4, TRUE) == CSTR_EQUAL && zips.size() < 9) zips.push_back(p);
    if (zips.empty()) {
      w.MessageBoxW(g.main, L"Pick the game's folder, or the .zip it came in.", L"PIF-3DS converter", MB_OK | MB_ICONWARNING);
      return;
    }
    g.sources = zips;
  }
  say(L"Ready.");
  refresh();
}

std::wstring item_path(IShellItem* item) {
  wchar_t* text = nullptr;
  std::wstring out;
  if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &text)) && text) out = text;
  w.CoTaskMemFree(text);
  return out;
}

std::vector<std::wstring> pick(const wchar_t* title, bool folder) {
  std::vector<std::wstring> out;
  IFileOpenDialog* d = nullptr;
  if (FAILED(w.CoCreateInstance(__uuidof(FileOpenDialog), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IFileOpenDialog), reinterpret_cast<void**>(&d)))) return out;
  const COMDLG_FILTERSPEC zips[] = {{L"Zip files", L"*.zip"}};
  d->SetTitle(title);
  // Nothing of this goes into Windows' lists of recent files.
  d->SetOptions(FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_DONTADDTORECENT | (folder ? FOS_PICKFOLDERS : FOS_FILEMUSTEXIST | FOS_ALLOWMULTISELECT));
  if (!folder) d->SetFileTypes(1, zips);
  IShellItemArray* items = nullptr;
  if (SUCCEEDED(d->Show(g.main)) && SUCCEEDED(d->GetResults(&items))) {
    DWORD n = 0;
    items->GetCount(&n);
    for (DWORD i = 0; i < n && i < 9; ++i) {
      IShellItem* item = nullptr;
      if (FAILED(items->GetItemAt(i, &item))) continue;
      const std::wstring p = item_path(item);
      if (!p.empty()) out.push_back(p);
      item->Release();
    }
    items->Release();
  }
  d->Release();
  return out;
}

void running(bool on) {
  for (HWND h : {g.pick_folder, g.pick_zip, g.pick_out}) w.EnableWindow(h, !on);
  w.EnableWindow(g.cancel, on);
  w.ShowWindow(g.open, SW_HIDE);
  refresh();
}

DWORD WINAPI convert_thread(void* arg) {
  std::unique_ptr<Job> job(static_cast<Job*>(arg));
  g.result = g.broker->run(*job);
  w.PostMessageW(g.main, kDone, 0, 0);
  return 0;
}

// Free space where the packs go, by the nearest folder that exists.
bool enough_space(std::wstring dir) {
  while (!is_folder(dir)) {
    const size_t slash = dir.find_last_of(L'\\');
    if (slash == std::wstring::npos || slash < 3) {
      dir.resize(3);
      break;
    }
    dir.resize(slash);
  }
  ULARGE_INTEGER space;
  return !GetDiskFreeSpaceExW(dir.c_str(), &space, nullptr, nullptr) || space.QuadPart >= kSpace;
}

void convert() {
  if (g.broker || g.sources.empty() || g.out_dir.empty()) return;
  if (!enough_space(g.out_dir) &&
      w.MessageBoxW(g.main, L"There may not be enough room for the packs there: they need up to 1.3 GB while they are made.\n\nGo on anyway?", L"PIF-3DS converter",
                    MB_YESNO | MB_ICONWARNING) != IDYES)
    return;
  auto job = std::make_unique<Job>();
  job->sources = g.sources;
  job->out_dir = g.out_dir;
  job->progress = [](const std::string& step, uint32_t done, uint32_t total) {
    static ULONGLONG last = 0;
    const ULONGLONG now = GetTickCount64();
    if (now - last < 50) return;
    last = now;
    auto* u = new Update{wide(step), done, total};
    if (!w.PostMessageW(g.main, kProgress, 0, reinterpret_cast<LPARAM>(u))) delete u;
  };
  g.broker = std::make_unique<Broker>();
  say(L"Reading the game...");
  w.SendMessageW(g.bar, PBM_SETPOS, 0, 0);
  running(true);
  g.thread = CreateThread(nullptr, 0, convert_thread, job.release(), 0, nullptr);
  if (!g.thread) {
    g.broker.reset();
    say(L"Windows couldn't start the conversion.");
    running(false);
  }
}

void finished() {
  if (g.thread) {
    WaitForSingleObject(g.thread, INFINITE);
    CloseHandle(g.thread);
    g.thread = nullptr;
  }
  g.broker.reset();
  running(false);
  if (g.closing) {
    w.DestroyWindow(g.main);
    return;
  }
  if (!g.result.empty()) {
    w.SendMessageW(g.bar, PBM_SETPOS, 0, 0);
    say(wide(g.result));
    return;
  }
  w.SendMessageW(g.bar, PBM_SETPOS, 1000, 0);
  w.ShowWindow(g.open, SW_SHOW);
  const std::wstring tail = L"\\3ds\\pif3ds\\packs";
  const bool card = g.out_dir.size() > tail.size() && g.out_dir.compare(g.out_dir.size() - tail.size(), tail.size(), tail) == 0;
  say(card ? L"Done. The packs are on the SD card. Put it back in the 3DS and open PIF-3DS."
           : L"Done. Copy everything in that folder to  3ds\\pif3ds\\packs  on the SD card.");
}

LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_COMMAND:
      switch (LOWORD(wp)) {
        case kGameFolder: set_game(pick(L"Pick your Infinite Fusion folder", true)); break;
        case kGameZip: set_game(pick(L"Pick the game's zip (and graphics.zip, if you split it)", false)); break;
        case kOutPick: {
          const auto p = pick(L"Pick your 3DS's SD card, or a folder for the packs", true);
          if (!p.empty()) set_out(p[0]), refresh();
          break;
        }
        case kConvert: convert(); break;
        case kCancel:
        case IDCANCEL:
          if (g.broker) {
            say(L"Stopping...");
            g.broker->cancel();
          }
          break;
        case kOpen:
          if (is_folder(g.out_dir)) w.ShellExecuteW(h, L"explore", g.out_dir.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
          break;
      }
      return 0;
    case WM_DROPFILES: {
      const HDROP drop = reinterpret_cast<HDROP>(wp);
      std::vector<std::wstring> paths;
      const UINT n = w.DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
      for (UINT i = 0; i < n && i < 9; ++i) {
        std::wstring p(w.DragQueryFileW(drop, i, nullptr, 0) + 1, L'\0');
        p.resize(w.DragQueryFileW(drop, i, &p[0], static_cast<UINT>(p.size())));
        paths.push_back(p);
      }
      w.DragFinish(drop);
      set_game(paths);
      return 0;
    }
    case kProgress: {
      std::unique_ptr<Update> u(reinterpret_cast<Update*>(lp));
      if (!g.broker || !u) return 0;
      const int at = u->total ? static_cast<int>(1000ull * u->done / u->total) : 0;
      w.SendMessageW(g.bar, PBM_SETPOS, static_cast<WPARAM>(at), 0);
      say(u->step + L"   " + std::to_wstring(at / 10) + L"%");
      return 0;
    }
    case kDone: finished(); return 0;
    case WM_CTLCOLORSTATIC: w.SetBkMode(reinterpret_cast<HDC>(wp), TRANSPARENT); return reinterpret_cast<LRESULT>(w.GetSysColorBrush(COLOR_WINDOW));
    case WM_CLOSE:
      if (g.broker) {
        g.closing = true;
        g.broker->cancel();
        return 0;
      }
      w.DestroyWindow(h);
      return 0;
    case WM_DESTROY: w.PostQuitMessage(0); return 0;
  }
  return w.DefWindowProcW(h, msg, wp, lp);
}

}  // namespace

int run_window() {
  if (!w.open()) {
    const std::wstring text = L"This version of Windows can't run the converter: it has no " + wide(g_missing) + L".\n\nIt needs Windows 10 or 11, 64-bit.";
    if (w.MessageBoxW) w.MessageBoxW(nullptr, text.c_str(), L"PIF-3DS converter: can't start", MB_OK | MB_ICONERROR);
    return 10;
  }
  const HINSTANCE me = GetModuleHandleW(nullptr);
  w.CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
  INITCOMMONCONTROLSEX cc{sizeof cc, ICC_PROGRESS_CLASS | ICC_STANDARD_CLASSES};
  w.InitCommonControlsEx(&cc);
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof wc;
  wc.lpfnWndProc = proc;
  wc.hInstance = me;
  // hIconSm stays null: Windows then takes the small size from the same icon.
  wc.hIcon = w.LoadIconW(me, MAKEINTRESOURCEW(IDI_APP));
  wc.hCursor = w.LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(IDC_ARROW));
  wc.hbrBackground = w.GetSysColorBrush(COLOR_WINDOW);
  wc.lpszClassName = L"PifConverter";
  if (!w.RegisterClassExW(&wc)) return 11;

  const HDC dc = w.GetDC(nullptr);
  const int dpi = w.GetDeviceCaps(dc, LOGPIXELSY);
  w.ReleaseDC(nullptr, dc);
  auto px = [&](int v) { return v * dpi / 96; };
  auto font = [&](int size, int weight) {
    return w.CreateFontW(-px(size), 0, 0, 0, weight, 0, 0, 0, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
  };
  const HFONT normal = font(14, FW_NORMAL), bold = font(14, FW_SEMIBOLD), title = font(20, FW_SEMIBOLD);
  constexpr DWORD kStyle = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  RECT r{0, 0, px(580), px(388)};
  w.AdjustWindowRect(&r, kStyle, FALSE);
  const int width = r.right - r.left, height = r.bottom - r.top;
  g.main = w.CreateWindowExW(0, wc.lpszClassName, L"PIF-3DS converter", kStyle, (w.GetSystemMetrics(SM_CXSCREEN) - width) / 2,
                             (w.GetSystemMetrics(SM_CYSCREEN) - height) / 2, width, height, nullptr, nullptr, me, nullptr);
  if (!g.main) return 12;
  auto add = [&](const wchar_t* cls, const wchar_t* text, DWORD style, int x, int y, int cw, int ch, int id, HFONT f) {
    const HWND h = w.CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, px(x), px(y), px(cw), px(ch), g.main,
                                     reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), me, nullptr);
    w.SendMessageW(h, WM_SETFONT, reinterpret_cast<WPARAM>(f), TRUE);
    return h;
  };
  constexpr DWORD kPath = SS_PATHELLIPSIS | SS_NOPREFIX | SS_CENTERIMAGE | SS_SUNKEN, kText = SS_NOPREFIX, kButton = WS_TABSTOP;
  add(L"STATIC", L"Convert Infinite Fusion for your 3DS", kText, 20, 16, 540, 28, 0, title);
  add(L"STATIC", L"1.  Your copy of the game", kText, 20, 62, 540, 20, 0, bold);
  g.game = add(L"STATIC", L"", kPath, 20, 86, 330, 28, 0, normal);
  g.pick_folder = add(L"BUTTON", L"&Folder...", kButton, 360, 85, 95, 30, kGameFolder, normal);
  g.pick_zip = add(L"BUTTON", L"&Zip...", kButton, 465, 85, 95, 30, kGameZip, normal);
  add(L"STATIC", L"2.  Where the packs go: your 3DS's SD card, or any folder", kText, 20, 132, 540, 20, 0, bold);
  g.out = add(L"STATIC", L"", kPath, 20, 156, 435, 28, 0, normal);
  g.pick_out = add(L"BUTTON", L"&Pick...", kButton, 465, 155, 95, 30, kOutPick, normal);
  g.bar = add(PROGRESS_CLASSW, L"", 0, 20, 210, 540, 18, 0, normal);
  w.SendMessageW(g.bar, PBM_SETRANGE32, 0, 1000);
  g.status = add(L"STATIC", L"Pick your game to start. You can also drop it on this window.", kText, 20, 236, 540, 42, 0, normal);
  g.convert = add(L"BUTTON", L"&Convert", kButton | BS_DEFPUSHBUTTON, 20, 288, 130, 34, kConvert, bold);
  g.cancel = add(L"BUTTON", L"Cancel", kButton | WS_DISABLED, 160, 288, 95, 34, kCancel, normal);
  g.open = add(L"BUTTON", L"&Open the folder", kButton, 420, 288, 140, 34, kOpen, normal);
  g.hint = add(L"STATIC", L"Works offline. It reads only the game you pick, and writes only the packs. Keep them to yourself: they hold the game's art and music.",
               kText, 20, 336, 540, 40, 0, normal);
  w.ShowWindow(g.open, SW_HIDE);
  w.DragAcceptFiles(g.main, TRUE);
  find_card();
  refresh();
  w.ShowWindow(g.main, SW_SHOWNORMAL);
  w.SetFocus(g.pick_folder);
  MSG m;
  while (w.GetMessageW(&m, nullptr, 0, 0) > 0) {
    if (w.IsDialogMessageW(g.main, &m)) continue;
    w.TranslateMessage(&m);
    w.DispatchMessageW(&m);
  }
  return 0;
}

}  // namespace pif::winconvert
