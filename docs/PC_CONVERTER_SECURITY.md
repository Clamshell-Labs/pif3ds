# Security of the Windows converter

`PIF-3DS-Converter.exe` turns a copy of Infinite Fusion into packs on a Windows PC. This page says
what it defends against, how, how that is tested, and what it can't do. Decision: D-100.

## What could go wrong

The converter reads thousands of files that someone else made, with parsers written in C++. The
main threat is a **booby-trapped "game"**: a zip from an unofficial site whose maps, images or fonts
are built to exploit a bug in a parser and take over the PC. Other threats:

| Threat | Example |
|---|---|
| Files that point elsewhere | a zip entry called `..\..\Startup\x.exe`, or a folder that is really a link |
| A planted DLL | `version.dll` in Downloads, next to the `.exe` |
| Exhausting the PC | a zip that unpacks to terabytes |
| A changed `.exe` | a copy from another site with something added |
| The converter itself | sending data out, or leaving things behind |

## How it is built

The `.exe` runs as two processes.

```
 window (your rights)                     worker (almost no rights)
 ┌───────────────────────────┐            ┌──────────────────────────┐
 │ picks files, opens them,  │  handles   │ reads zips, maps, images,│
 │ writes the packs,         │ ─────────> │ sounds, fonts, scripts;  │
 │ never looks inside a file │ <───────── │ makes the packs          │
 └───────────────────────────┘  requests  └──────────────────────────┘
```

**The worker does all the parsing and can't do anything else.** Windows starts it:

- in an AppContainer with no capabilities, opted out of what all apps may read: no network, none of
  your files, no registry of yours;
- in a job with one process, 3 GB of memory at most, no clipboard or desktop, ended with the window;
- unable to start programs, make new code in memory, use the window system, or load a DLL that
  Microsoft didn't sign;
- with two pipes as its only handles, and none of your environment variables.

If Windows refuses any of this, nothing is read and the converter says so. There is no fallback
without the sandbox.

**The window's process treats the worker as hostile** (`tools/winconvert/policy.cpp`). Requests have
a fixed size and shape. The worker names a file from the list the window made, or one of the packs'
own names (`data.pak.tmp`, `map_042.pak.tmp`...), and gets a handle that can only read, or only read
and write that file. It never sends a path. So even a worker that has been taken over can read the
game you picked and write broken packs, and that's all.

**Links.** Links and junctions in the game folder are skipped. After opening a file the window asks
Windows where it really is, and refuses it if that is outside the folder. Packs are always new
files, so a link left in the output folder is replaced and not written through.

**DLLs.** Only three of Windows' own (`kernel32`, `advapi32`, `msvcrt`) load at start-up. The others
are loaded later, from System32 only. That rule is set before any other code of the program runs
(`tools/winconvert/startup.cpp`), because GCC's own start-up code would otherwise load one first.

**The parsers** (`src/convert`, the same code as on the 3DS) have limits on sizes, counts and
nesting (`src/convert/limits.h`), check sizes before allocating, and are compiled with bounds checks
that end the worker instead of reading past the end.

**No network code, no installer, no administrator rights, no settings, no log file.** It writes the
packs in the folder you picked and nothing else. Windows has to register the sandbox, which
makes a folder in AppData; both are removed once the worker has started.

## How it is tested

| Test | Where |
|---|---|
| A build that attacks its own sandbox from inside: your files, the network, programs, start-up entries, new code, the window's process, and forged requests. The same attempts outside the sandbox must work, or the test proves nothing | `tools/winconvert/probe.cpp`, on Windows Server 2022 and 2025 in CI |
| Whole conversions with damaged game files, under AddressSanitizer and UBSan | `make fuzz`, in CI with new seeds each run |
| A case for every bug found so far | `tests/test_convert_hostile.cpp` |
| What the worker may ask for | `tests/test_winconvert.cpp` |
| DLLs planted next to the `.exe`, a broken game, nothing left behind | `tools/winconvert/test/run.ps1`, on Windows in CI |
| The `.exe`'s protections and start-up DLLs | `tools/ci/check_exe.py` |
| Packs from Windows are the same bytes as from Linux | `run.ps1` |

CI uses a made-up test game. No file of the real one is in the repository or on GitHub's machines.

## Check your copy

Get it from this repository's Releases page only. Each release lists the SHA-256 in
`SHA256SUMS.txt`. In PowerShell:

```powershell
Get-FileHash .\PIF-3DS-Converter.exe
```

The build has no timestamp and gives the same bytes every time, so anyone can check that the file
comes from this source: on Ubuntu 24.04, `sudo apt install g++-mingw-w64-x86-64-posix
libz-mingw-w64-dev python3-pil`, `make icon-art` and `make win-converter APP_VERSION=1.2.3`. The icon is
drawn from downloaded artwork, so another Pillow version can change the icon's bytes, but nothing else.

## What it doesn't do

- **It isn't signed.** Code signing certificates cost money each year. Windows SmartScreen shows
  "Windows protected your PC" for a new unsigned program. Check the SHA-256, then choose *More info*,
  *Run anyway*.
- **It can't vouch for the game.** It protects the PC while converting. Running the PC game itself
  from an unofficial site is a separate risk: use the [official sources](GETTING_GAME_FILES.md).
- **Packs from a hostile game may be broken packs.** The 3DS app checks their format and checksums,
  but it doesn't have a sandbox like this one.
- **A bug in Windows itself** could still break the sandbox. Keep Windows updated.
- **Malware already on the PC** has your rights and doesn't need the converter.
- The compiler (GCC) has no Control Flow Guard. The other protections above don't depend on it.
