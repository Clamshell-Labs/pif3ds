// A DLL for tools/winconvert/test/run.ps1 to leave next to the converter under
// the names of Windows' own: if it is ever loaded, it leaves a file saying so.
#include <windows.h>

BOOL WINAPI DllMain(HINSTANCE me, DWORD why, LPVOID reserved) {
  wchar_t path[1024];
  (void)reserved;
  if (why != DLL_PROCESS_ATTACH) return TRUE;
  const DWORD n = GetModuleFileNameW(me, path, 1000);
  if (n == 0 || n >= 1000) return TRUE;
  lstrcatW(path, L".LOADED");
  CloseHandle(CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL));
  return TRUE;
}
