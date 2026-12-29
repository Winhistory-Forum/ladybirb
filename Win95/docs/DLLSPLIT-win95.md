# DLLSPLIT-win95 — small launcher LADYBIRD.EXE + shared LADYBIRD.DLL

Motivation: `DLLPROBE-win95.md` — Windows 95 charges **exe** image pages to every process
(~50 MB commit per LADYBIRD.EXE process) but a **DLL**'s image pages only once system-wide
(64 MB-.text DLL: 6.5 MB on first load, +0.85 MB per extra process).

Commit **ac9dbec5bf** (`win95: split the multicall exe into a launcher + shared LADYBIRD.DLL`):

- `UI/Win32/Win95Multicall.cpp`: keeps the `ladybird_main(Main::Arguments)` role dispatcher and
  adds an exported `extern "C" __declspec(dllexport) int win95_ladybird_main(int argc, char** argv)`
  that does what LibMain's `main()` did (tzset, windows_init, `Vector<StringView>` args, call the
  dispatcher, windows_shutdown, return code). Compiled with `-DWIN95_LADYBIRD_DLL`.
- `UI/Win32/Win95Loader.c`: 16 KB plain-C launcher. GetModuleFileNameA → replace the file name
  with `LADYBIRD.DLL` in the implicit same directory → LoadLibraryA → GetProcAddress(
  `win95_ladybird_main`) → call. Errors go to stderr with wsprintfA/WriteFile (no stdio, so the
  MinGW printf machinery is not linked).
- `port/win95crt/build-dll-win95.py`: links `LADYBIRD.DLL` from the same object set/shim objects/
  libraries as `build-multicall-win95.py` (`-shared`), and `LADYBIRD.EXE` with the small-probe
  recipe; strips and runs check_pe.py on both (CLEAN), audits the launcher for CMOV/XMM (0).
- Helpers are unchanged: HelperProcess re-execs the current executable with `--win95-role=<name>`;
  each process loads the same DLL and the dispatcher inside it runs the requested role.

## Sizes (with the ICU-trimmed libsicudt.a)

| file | size | sha256 |
|---|---:|---|
| LADYBIRD.EXE | 16,398 B | (build) |
| LADYBIRD.DLL | 114,844,686 B | (build) |

Imports: EXE kernel32+msvcrt40+user32 (CLEAN); DLL same 9 Win95 DLLs (CLEAN); launcher 0 CMOV.

## Result on the user's real 64 MB ThinkPad (build 6 beta zip)

- The launcher loads the DLL, the browser starts (console logs, Settings.json under C:\LADY,
  helper processes run).
- `page file free=275MB/380MB` → **commit used ~105 MB** at the failure point, vs ~216 MB for
  the single-exe build 4 → the ~50 MB/process charge is gone, the DLL is charged once.
- The `pthread_create('Renderer') rc=11 GetLastError=0 … avail phys=0MB … avail virtual=1888MB`
  failure is **unchanged** → memory is not the trigger of that crash.

## Later: renamed Ladybirb (commit 3dad7a149e)

The package now ships LADYBIRB.EXE + LADYBIRB.DLL (launcher looks for LADYBIRB.DLL; build script
outputs renamed); window captions/dialogs/about/settings heading now say Ladybirb.
Current package: `/workspace/dist/ladybirb-win95-alpha.zip`
(42,654,819 B, sha256 14ff865bb99a72ffceb52a85cac2ef1d3b38249c9bc3dcb822e246d8f8a640b3;
LADYBIRB.EXE a4718365…, LADYBIRB.DLL e96f95ec…) — includes the winpthreads failure
diagnostics added after this split (prints which pthread_create step fails + GetLastError).
