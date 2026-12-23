# Tests the Windows converter on real Windows (.github/workflows/windows-converter.yml):
#   run.ps1 DIR
# DIR holds PIF-3DS-Converter.exe, PIF-3DS-Converter-probe.exe, the made-up
# test game (game\ and game.zip) and expected\, the packs Linux makes of it.
param([Parameter(Mandatory)][string]$Dir)
$ErrorActionPreference = 'Stop'
$Dir = (Resolve-Path $Dir).Path
$exe = "$Dir\PIF-3DS-Converter.exe"
$work = Join-Path ([IO.Path]::GetTempPath()) "pif-test-$PID"
New-Item -ItemType Directory $work | Out-Null
$script:failed = 0

function Check([string]$what, [bool]$ok) {
  Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $what)
  if (-not $ok) { $script:failed++ }
}

# A window program doesn't hold up the shell, so wait for it and collect what it says.
function Run([string]$program, [string[]]$arguments) {
  $quoted = $arguments | ForEach-Object { '"' + $_ + '"' }
  $p = Start-Process $program -ArgumentList $quoted -PassThru -NoNewWindow -RedirectStandardOutput "$work\out.txt"
  $null = $p.Handle  # or ExitCode is lost
  if (-not $p.WaitForExit(120000)) { $p.Kill(); Write-Host 'timed out'; return -1 }
  Get-Content "$work\out.txt" | ForEach-Object { Write-Host "    $_" }
  return $p.ExitCode
}

function Same([string]$a, [string]$b) {
  $list = { param($d) Get-ChildItem $d -File | Sort-Object Name | ForEach-Object { $_.Name + ' ' + (Get-FileHash $_.FullName).Hash } }
  $x = & $list $a; $y = & $list $b
  if (-not $x -or -not $y) { return $false }
  $diff = Compare-Object $x $y
  $diff | ForEach-Object { Write-Host "    $($_.SideIndicator) $($_.InputObject)" }
  return -not $diff
}

Write-Host "`n== The sandbox, attacked from inside =="
$private = "$work\private"
New-Item -ItemType Directory $private | Out-Null
Set-Content "$private\secret.txt" 'secret'
$listener = [Net.Sockets.TcpListener]::new([Net.IPAddress]::Loopback, 0)
$listener.Start()
$code = Run "$Dir\PIF-3DS-Converter-probe.exe" @('--probe', "$private|$($listener.LocalEndpoint.Port)")
$listener.Stop()
Check 'nothing it tried worked, and the same things work outside the sandbox' ($code -eq 0)
Check "the user's file is still there" (Test-Path "$private\secret.txt")

Write-Host "`n== A whole conversion =="
Check 'from a folder' ((Run $exe @('--convert', "$Dir\game", '--out', "$work\from-folder")) -eq 0)
Check 'the same packs as on Linux' (Same "$work\from-folder" "$Dir\expected")
Check 'from a zip' ((Run $exe @('--convert', "$Dir\game.zip", '--out', "$work\from-zip")) -eq 0)
Check 'packs from the zip' (Test-Path "$work\from-zip\convert.stamp")
Check 'again, over the first' ((Run $exe @('--convert', "$Dir\game", '--out', "$work\from-folder")) -eq 0)
Check 'still the same packs' (Same "$work\from-folder" "$Dir\expected")

Write-Host "`n== A broken game =="
Copy-Item -Recurse "$Dir\game" "$work\broken"
[IO.File]::WriteAllBytes("$work\broken\Data\Map001.rxdata", [byte[]](4, 8, 0x5b, 4, 0xff, 0xff, 0xff, 0x7f))
Check 'is refused' ((Run $exe @('--convert', "$work\broken", '--out', "$work\from-broken")) -eq 1)
Check 'and leaves no half-made files' (-not (Get-ChildItem "$work\from-broken" -Filter *.tmp) -and -not (Test-Path "$work\from-broken\convert.stamp"))

Write-Host "`n== Planted DLLs =="
$planted = "$work\planted"
New-Item -ItemType Directory $planted | Out-Null
Copy-Item $exe $planted
# Every DLL of Windows' own that programs like this one tend to load, each a real one that leaves a note if it runs.
$names = @('aclui', 'apphelp', 'bcrypt', 'bcryptprimitives', 'comctl32', 'coremessaging', 'cryptbase', 'cryptsp', 'dwmapi', 'ntmarta', 'ole32',
  'oleacc', 'powrprof', 'profapi', 'propsys', 'rsaenh', 'textinputframework', 'textshaping', 'umpdc', 'userenv', 'uxtheme', 'version',
  'windows.storage', 'windowscodecs', 'wintrust', 'wintypes', 'wldp', 'ws2_32')
foreach ($n in $names) { Copy-Item "$Dir\planted.dll" "$planted\$n.dll" }
# They do work: this one is loaded on purpose.
Copy-Item "$Dir\planted.dll" "$work\control.dll"
$null = [Runtime.InteropServices.NativeLibrary]::Load("$work\control.dll")
Check 'the planted DLLs work when something loads them' (Test-Path "$work\control.dll.LOADED")
Check 'converts with them next to the .exe' ((Run "$planted\PIF-3DS-Converter.exe" @('--convert', "$Dir\game", '--out', "$work\from-planted")) -eq 0)

Write-Host "`n== The window =="
Add-Type @'
using System; using System.Collections.Generic; using System.Runtime.InteropServices; using System.Text;
public static class Windows {
  delegate bool Each(IntPtr h, IntPtr p);
  [DllImport("user32.dll")] static extern bool EnumWindows(Each f, IntPtr p);
  [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
  public static string[] Of(int pid) {
    var all = new List<string>();
    EnumWindows((h, p) => {
      uint owner; GetWindowThreadProcessId(h, out owner);
      if (owner == pid) { var t = new StringBuilder(200); GetWindowTextW(h, t, 200); all.Add((IsWindowVisible(h) ? "shown: " : "hidden: ") + t); }
      return true;
    }, IntPtr.Zero);
    return all.ToArray();
  }
}
'@
$p = Start-Process "$planted\PIF-3DS-Converter.exe" -PassThru
$null = $p.Handle
$shown = @()
for ($i = 0; $i -lt 100 -and $shown -notcontains 'shown: PIF-3DS converter' -and -not $p.HasExited; $i++) { Start-Sleep -Milliseconds 200; $shown = @([Windows]::Of($p.Id)) }
$p.Refresh()
if ($p.HasExited) { Write-Host "    it ended by itself, code $($p.ExitCode)" }
else {
  Write-Host "    windows: $($shown -join '; ')"
  $p.Threads | ForEach-Object { Write-Host "    thread $($_.Id): $($_.ThreadState) $($_.WaitReason)" }
  Write-Host "    loaded: $(($p.Modules | ForEach-Object { $_.ModuleName }) -join ' ')"
}
Check 'opens' ($shown -contains 'shown: PIF-3DS converter')
if (-not $p.HasExited) { $null = $p.CloseMainWindow(); if (-not $p.WaitForExit(10000)) { $p.Kill() } }
Check 'closes' ($p.HasExited)
$loaded = @(Get-ChildItem $planted -Filter *.LOADED | ForEach-Object { $_.Name })
Check "none of the planted DLLs ran $loaded" ($loaded.Count -eq 0)

Write-Host "`n== Afterwards =="
Check 'no process left running' (-not (Get-Process | Where-Object { $_.Name -like 'PIF-3DS-Converter*' }))
Check 'no sandbox profile left behind' (-not (Get-ChildItem "$env:LOCALAPPDATA\Packages" -Filter 'PIF3DS*' -ErrorAction SilentlyContinue))

$defender = Get-ChildItem "$env:ProgramData\Microsoft\Windows Defender\Platform\*\MpCmdRun.exe", "$env:ProgramFiles\Windows Defender\MpCmdRun.exe" -ErrorAction SilentlyContinue | Select-Object -Last 1
if ($defender) {
  Write-Host "`n== Windows Defender (for information) =="
  & $defender.FullName -Scan -ScanType 3 -File $exe -DisableRemediation | ForEach-Object { Write-Host "    $_" }
}

Write-Host ''
if ($script:failed) { Write-Host "$script:failed checks failed"; exit 1 }
Write-Host 'All checks passed'
exit 0
