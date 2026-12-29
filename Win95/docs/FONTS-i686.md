# Text / fonts on Windows 95: FreeType instead of DirectWrite (report)

Date: 2026-12-26 (subagent `skia_font_manager_win95`)

Before this change, `Libraries/LibGfx/Font/TypefaceSkia.cpp` called
`SkFontMgr_New_DirectWrite()` under `AK_OS_WINDOWS`; our Win95 Skia only had a stub returning
`nullptr`, so `VERIFY(s_font_manager)` aborted as soon as anything created a font.

## Decision: FreeType

Option (a) (Skia's GDI font manager) was rejected: `src/ports/SkFontHost_win.cpp` is 2300 lines
that depend on `GetGlyphOutlineW`/`GetGlyphIndicesW`/`ExtTextOutW` with `GGO_GLYPH_INDEX` /
`ETO_GLYPH_INDEX` (Win98/NT-only), `AddFontMemResourceEx`, `EnumFontFamiliesExW`, and would
rasterise through GDI without antialiasing. Option (c) (hand-written `SkFontMgr`) would need
Skia internals (`SkScalerContext`, glyph paths) and duplicate a lot.

We rebuilt Skia 144 with **`skia_use_freetype = true`** (FreeType 2.13.3 and HarfBuzz 10.2.0
were already cross-built in `/workspace/deps-i686`) and use **`SkFontMgr_New_Custom_Empty()`**
from `include/ports/SkFontMgr_empty.h`. It creates typefaces from data/streams via
`SkTypeface_FreeType::MakeFromStream()` and renders glyphs through FreeType.

## Skia build changes (`/workspace/port/build-skia-i686.sh`, `skia.pc`)

GN args added in `build-skia-i686.sh`:

    skia_use_freetype = true
    skia_use_system_freetype2 = true
    skia_system_freetype2_include_path = "/workspace/deps-i686/include/freetype2"
    skia_system_freetype2_lib = "/workspace/deps-i686/lib/libfreetype.a"
    skia_enable_fontmgr_custom_directory = false
    skia_enable_fontmgr_custom_embedded = false
    skia_enable_fontmgr_custom_empty = true
    extra_cflags += [ "-DSK_FREETYPE_MINIMUM_RUNTIME_VERSION_IS_BUILD_VERSION=1" ]

The define is needed because with `skia_use_system_freetype2` Skia otherwise sets
`SK_FREETYPE_DLOPEN` and includes `<dlfcn.h>` (absent on Win95/MinGW).

Rebuild (`bash /workspace/port/build-skia-i686.sh`) compiles 4 new TUs
(`SkFontHost_FreeType.cpp`, `SkFontHost_FreeType_common.cpp`, `SkFontMgr_custom.cpp`,
`SkFontMgr_custom_empty.cpp`; `SkFontMgr_win_stub.cpp` stays). Results:

- `/workspace/deps-i686/lib/libskia.a` 23:33 UTC, 19.5 MB, defines
  `SkFontMgr_New_Custom_Empty()` and `SkTypeface_FreeType::MakeFromStream()`, has undefined
  `FT_*` symbols.
- `/workspace/deps-i686/lib/pkgconfig/skia.pc`: `Libs: -L${libdir} -lskia -lskcms -lfreetype`
  (`libfreetype.a` is also already on Ladybird's link line via `HARFBUZZ_FREETYPE`).
- `python3 /workspace/port/check-sse.py libskia.a libskcms.a` -> **0** SIMD instructions in
  746 objects (unchanged; FreeType/HarfBuzz were audited 0 earlier).
- `nm libskia.a` shows the FreeType font manager; the old `SkFontMgr_New_DirectWrite` stub
  is still present but nothing calls it.

### FreeType 2.13.3 patch (`/workspace/port/freetype-win95.patch`)

`3rdparty/freetype/builds/windows/ftsystem.c` defines a global `GetFileSizeEx()` when
`_WIN32_WINNT <= 0x0400` ("really old Windows" support). Skia's FreeType use pulls
`ftsystem.c.obj` out of `libfreetype.a`, so that definition collided with MinGW's kernel32
import library (`multiple definition of GetFileSizeEx@8`) and would also collide with
`win95direct.c`. Patch: the fallback is now a file-local `static BOOL ft_win9x_GetFileSizeEx`
called from `FT_Stream_Open` (Skia never calls that: it feeds FreeType memory streams).
Rebuilt + reinstalled with `ninja -C /workspace/build-i686/freetype && cmake --install .`.

## LibGfx changes (commit ba52f79a26 on win95-port)

| File | Change |
|---|---|
| `Libraries/LibGfx/Font/TypefaceSkia.cpp` | Windows uses `SkFontMgr_New_Custom_Empty()` (include `<ports/SkFontMgr_empty.h>`). New `find_fallback_typeface_for_code_point()`: scans the loaded typefaces (via `FontDatabase::for_each_typeface`) for one whose `SkTypeface::unicharToGlyph(cp) != 0`, choosing the lowest style distance (`weight`, `width`*20, slope mismatch 500). Used when `matchFamilyStyleCharacter()` returns null (the custom manager has no system font list). |
| `Libraries/LibGfx/Font/FontDatabase.h/.cpp` | New `SystemFontProvider::for_each_typeface()` / `FontDatabase::for_each_typeface()` forwarding. `font_directories()` on Windows now uses `GetWindowsDirectoryA()` for `<windir>\Fonts` (fallback: `WINDIR` env var) - Windows 95 sets neither `USERPROFILE`/`APPDATA`/`LOCALAPPDATA` nor necessarily `WINDIR` - and only adds the per-user `<LOCALAPPDATA>\Microsoft\Windows\Fonts` dir if `LOCALAPPDATA` is set. |
| `Libraries/LibGfx/Font/PathFontProvider.h/.cpp` | Implements `for_each_typeface()` over `m_typeface_by_family`. |

## How fonts are enumerated and rasterised on Win95

1. `WebContent`/`WebWorker` create `WebView::FontPlugin`; it calls
   `Gfx::FontDatabase::font_directories()` -> `C:\WINDOWS\Fonts` and
   `PathFontProvider::load_all_fonts_from_uri("file://C:\WINDOWS\Fonts")`.
   `Core::Resource` stats the dir, `DirIterator` (tronko dirent -> `FindFirstFileExW`
   shim in `win95compat.c`) lists it, `MappedFile` maps each `.ttf`/`.ttc`/`.otf` (the
   `.FON` bitmap files are skipped by extension).
2. For each file `Typeface::try_load_from_resource` -> `TypefaceSkia::load_from_buffer` ->
   `SkFontMgr_New_Custom_Empty()->makeFromData()` -> `SkTypeface_FreeType` (family name,
   weight/width/slant from FreeType/OS/2).
3. `FontPlugin::update_generic_fonts()` resolves the CSS generics with ordinary
   `FontDatabase::get("Arial"|"Courier New"|"Times New Roman"|"Comic Sans MS"|"Impact", ...)`,
   all present in stock Win95 OSR2's `C:\WINDOWS\FONTS` (`arial*`, `cour*`, `times*`,
   `comic*`, `impact`, `verdana*`, `ariblk`, `symbol`, `wingding`, `marlett`).
4. Shaping: HarfBuzz (unchanged, `Typeface::harfbuzz_typeface()` reads the font bytes).
   Rendering: `Gfx::GlyphRun` -> `SkTextBlobBuilder` -> `SkCanvas::drawTextBlob` ->
   `SkScalerContext_FreeType` (FreeType rasteriser, grayscale AA). Paths:
   `SkTextUtils::GetPath` -> `SkFont::getPath` -> FreeType outlines.
5. System fallback (`FontDatabase::get_font_for_code_point`): Skia returns null for
   `matchFamilyStyleCharacter` (custom manager has no list), so `TypefaceSkia` scans all
   loaded typefaces with `for_each_typeface` and returns the best-style one with a glyph.
   On the stock Win95 font set, U+2665 (BLACK HEART SUIT, absent from Arial) resolves to
   Arial Black (also has it; Courier New/Impact tie/score close).

Caveat: symbol/dingbat fonts (Wingdings, Marlett) only map the Private Use Area
(U+F020..U+F0FF); they work as font families but cannot be reached by Latin code points
(Skia's `unicharToGlyph('A') == 0`). FontCascadeList has no Windows symbol-font entries
(it looks for "Noto Color Emoji"/"Noto Sans Symbols", absent on Win95).

## Tests and Win95 VM results

Test sources/build scripts in `/workspace/port/tests/`:

- `skia-text-win95.cpp` -> `skia-text-win95-win95.exe` (raw Skia + FreeType):
  10 Win95 fonts, `SkFontMgr_New_Custom_Empty()->makeFromData`, metrics,
  `SkTextUtils::GetPath` outlines, `SkTextBlob` + `SkCanvas::drawTextBlob` rasterisation.
  **Win95 VM: RESULT: ALL PASS, 10 fonts, 8066 dark pixels** (Arial 897, Arial Bold 1423,
  Times New Roman 663, Courier New 425, Wingdings 216, Symbol 160, Comic Sans MS 954,
  Verdana 967, Impact 2073, Marlett 288).
  Screenshot: `tests/screenshots/skia-text-win95-pass.png`.
- `ladybird-font-smoke-win95.cpp` -> `ladybird-font-smoke-win95-win95.exe` (LibGfx stack):
  `TypefaceSkia::load_from_buffer(arial.ttf)`, `Font` metrics (ascent 29.0 / descent 6.8 px
  at 24 px), HarfBuzz shaping (18 glyphs, width 273.9), `GlyphRun::ensure_text_blob` +
  draw (1756 dark pixels), `FontDatabase::font_directories()` -> `C:\WINDOWS\Fonts`,
  PathFontProvider loading **23 typefaces**, `FontDatabase::get("Arial"/"Courier New"/
  "Times New Roman"/"Comic Sans MS"/Arial Bold)`, and U+2665 fallback.
  **Win95 VM: RESULT: ALL PASS.**
  Screenshot: `tests/screenshots/ladybird-font-smoke-win95-pass.png`.
- `build-tests.sh` builds both (the LibGfx one via `liblagom-gfx-test.a`, a copy of
  `build-win95/lib/liblagom-gfx.a` with the fresh `TypefaceSkia.cpp.obj` inserted), and
  `relink-libgfx-smoke-win95.sh` links it as an MSVCRT40/Win95 PE using the
  `port/win95crt` recipe (import audit `check_pe.py`: CLEAN for both exes).
- VM driving: own copy `/workspace/win95vm/win95font.qcow2` + `share-font/` D: share,
  monitor socket `/tmp/qm-font.sock`, `port/vmctl.py`; boot -> dismiss "NE2000 not working"
  dialog (`sendkey ret`) -> Start/Run -> `d:\runskia.bat` / `d:\runsmoke.bat`. Shut the guest
  down through Start > Shut Down (otherwise ScanDisk runs on next boot).

## Notes for integrating into Ladybird

- `/workspace/build-win95` must be rebuilt (LibGfx TUs changed) and executables relinked
  with `python3 /workspace/port/win95crt/relink-win95.py --install` (it picks up
  `libskia.a`/`libfreetype.a` from the existing link line; no CMake change required, though
  a reconfigure would also pick up `-lfreetype` in `skia.pc`).
- The FreeType patch must be present whenever `libfreetype.a` is rebuilt; otherwise linking
  any exe that pulls Skia's FreeType code fails with multiple `GetFileSizeEx@8`.
- `ladybird-font-smoke-win95.exe` links LibGfx without `liblagom-main.a` and uses
  `MessageBoxA` for the PASS/FAIL summary (the console log is also visible from the MS-DOS
  window when launched via a .bat).

