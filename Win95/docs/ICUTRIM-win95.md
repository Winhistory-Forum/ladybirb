# ICUTRIM-win95 — shrinking ICU's 31.6 MB data (icudt78l.dat) for the Win95 multicall exe (2026-12-27)

Agent `/root/icutrim`. Goal: cut the single biggest `.rodata` chunk (ICU 78.3 data,
`icudt78l_dat` in `libsicudt.a`) by trimming the data package with `icupkg`, rebuild the
static data lib, relink the multicall `Ladybird.exe`, validate in the Win95 VM.

## Result (numbers)

| | before | after | delta |
|---|---:|---:|---:|
| `icudt78l.dat` | 33,107,232 B (4,305 items) | **3,909,296 B** (817 items) | −29,197,936 B (−88.2%) |
| `deps-i686/lib/libsicudt.a` | 33,107,778 B | **3,909,842 B** | −29,197,936 B |
| `Ladybird.exe` (multicall) | 144,041,486 B, sha256 `c33bb6db…` | **114,843,662 B**, sha256 `6f0a938b5b6d16cb483d54d3748b6409a0781e7d72cabb22981f729282f9129b` | **−29,197,824 B (−20.3%)** |
| `SizeOfImage` | 162,381,824 B (162.4 MB) | 133,185,536 B (133.2 MB) | −29,196,288 B |
| `.rodata` section | 33,107,232 B (`0x1f92d20`) | 3,909,296 B (`0x3ba6b0`) | −29,197,936 B |

`.text`, `.rdata`, `.eh_frame`, `.bss`, `.reloc` are byte-identical in size; only `.rodata`
shrank (by exactly the dat size).

New exe: `/workspace/win95vm/icutrim/Ladybird.exe` (also copied to
`/workspace/win95vm/icutrim-vm/share/LADYBIRD.EXE` for the VM test).
sha256 of the trimmed dat: `e78b15a326d76e9723d2e245b481da4761f50bbac084b3e2af6c0f99de1464c4`;
new `libsicudt.a` sha256 `589850bb37e6c8e6da1b8d448f3bf10d49d5b0c2975d8384995544829716f7db`.

- `check_pe.py`: **CLEAN** (all 10 DLL import tables OK).
- no-CMOV audit: `objdump -d -j .text | grep -E '\bcmov'` = 17 hits, `mm^` hits = 5 — all at
  0x5744xxx–0x5758xxx, i.e. the same `.gcc_except_table` data atoms inside `.text` that
  `NOCMOV-FINAL-REPORT.md` explains (lld puts libstdc++ exception tables into .text; linear
  sweep disassembles them as junk). No CMOV/SSE in real code (same 17 hits as the untrimmed
  i586 exe).
- All dependency audits unchanged: no new code was compiled, only data changed.

## Keep / drop list (final)

Mode **C** of `/workspace/port/icu/make_trimlist.py` (keep 816 of 4305 items) + one rebuilt item
(`translit/root.res`, 2824 B) → **817 items**.

**Kept**
- **Root property/data files (all, 39 files, ~0.9 MB):** `uprops.icu`, `ucase.icu`, `ubidi.icu`,
  `unames.icu`, `uemoji.icu`, `ulayout.icu`, `pnames.icu`, `nfc.nrm`, `nfkc.nrm`, `nfkc_cf.nrm`,
  `nfkc_scf.nrm`, `uts46.nrm`, `confusables.cfu`, `cnvalias.icu`, all 12 `*.spp`.
- **Root non-locale .res (all, ~1.05 MB):** `supplementalData.res`, `pool.res`, `zoneinfo64.res`,
  `root.res`, `res_index.res`*, `langInfo.res`, `metaZones.res`, `metadata.res`, `plurals.res`,
  `units.res`, `windowsZones.res`, `timezoneTypes.res`, `dayPeriods.res`, `keyTypeData.res`,
  `numberingSystems.res`, `grammaticalFeatures.res`, `pluralRanges.res`,
  `currencyNumericCodes.res`, `genderList.res`, `icuver.res`, `icustd.res`
  (* `res_index.res` was added back after VM/host testing — see "Traps" below).
- **Root locale .res:** only `en*` and `de*` (136 files: `en.res`, `en_US.res`, `en_GB.res`,
  `en_US_POSIX.res`, all `en_XX`/`de_XX` variants; 76 KB total). All other 826 locale .res dropped.
- **`brkitr/`:** everything except the 5 dictionaries (`cjdict`, `khmerdict`, `burmesedict`,
  `laodict`, `thaidict` — 3.0 MB) and the 6 `*_cj*.brk` CJK line-break variants (0.47 MB);
  kept: `char.brk`, `word.brk`, `word_POSIX.brk`, `sent.brk`, `sent_el.brk`, `title.brk`,
  `line.brk`, `line_normal.brk`, `line_loose.brk`, all locale .res (`root`, `en*`, `de`, …).
- **`coll/`:** `root.res` (342 KB), `ucadata.icu` (597 KB), `en*`, `de*`, `res_index.res`.
- **`curr/`:** `root.res`, `pool.res`, `res_index.res`, `en*`, `de*`, `supplementalData.res`*
  (* added back — see Traps).
- **`lang/`, `region/`, `unit/`, `zone/`, `rbnf/`:** `root.res`, `pool.res`, `res_index.res`,
  `en*`, `de*` only.
- **`translit/`:** a freshly generated `root.res` (2,824 B) containing **only**
  `RuleBasedTransliteratorIDs` for `Halfwidth-Fullwidth` / `Fullwidth-Halfwidth` (the one
  transliterator Ladybird uses: `Utf16String::to_fullwidth()` for CSS `text-transform: full-width`)
  plus `%Translit%*` / `TransliteratorNamePattern` (from the original bundle, extracted with a
  small host-ICU dumper + `genrb`; `translit/en.res`, `translit/el.res` dropped).

**Dropped** (3,488 items)
- 190 `.cnv` converters (5.15 MB): Ladybird has its own `LibTextCodec` (no `ucnv_*` use).
- 826 root locale `.res` files (all but en*/de*).
- `brkitr` dictionaries + CJK line-break variants (3.47 MB).
- Collation tailorings for all locales except en/de (2.4 MB), all `curr/`, `lang/`, `region/`,
  `unit/`, `zone/`, `rbnf/` locale files except en/de + root/pool/res_index (≈11 MB).
- The 1005 other transliterators in `translit/root.res` (1.10 MB → 3 KB).

## How it was built

1. Backup: `/workspace/port/icu/icudt78l.dat.orig` (sha256 `d5cf2a40…`),
   `/workspace/port/icu/libsicudt.a.orig` (sha256 `aae22dd9…`).
2. Item list: `icupkg -l` → `/tmp/icu_items.txt` (4305 names).
3. Keep/remove lists: `/workspace/port/icu/make_trimlist.py <items> keepF.txt remF.txt --mode=C`
   (816 kept). Copies kept: `/workspace/port/icu/keep-list.txt` (mode C), `keep-final.txt`
   (final 817 incl. rebuilt translit/root.res), `remove-list.txt`.
4. Trim: `icupkg --ignore-deps -r remF.txt orig/icudt78l.dat step/icudt78l.dat`
   then `icupkg --ignore-deps -a add_translit.txt -s addsrc step/icudt78l.dat final/icudt78l.dat`
   (input/output must be named `icudt78l.dat` so the package TOC prefix stays `icudt78l/`).
   → `/workspace/port/icu/icudt78l.trimmed.dat` (byte-identical to what is installed).
5. `cp icudt78l.trimmed.dat /workspace/3rdparty/icu/source/data/in/icudt78l.dat`.
6. `make -C /workspace/build-i686/icu-target/data install-local` regenerates
   `data/out/tmp/icudt78l_dat.{S,o}` + `icu-target/lib/libsicudt.a` (3,909,842 B) and installs the
   real data lib to `deps-i686/bin/libsicudt.a` (the usual ICU win95 quirk), then
   `cp icu-target/lib/libsicudt.a /workspace/deps-i686/lib/libsicudt.a`.
   *Build-dir patch needed:* `/workspace/build-i686/icu-target/data/Makefile` line 241:
   `icupkg -d $(BUILDDIR) --list -x \* …` → added **`--ignore-deps`** (icupkg fails the extract
   step on the missing brkitr dicts otherwise). Build-dir artifact only, no source change.
7. Relink: `python3 /workspace/port/win95crt/build-multicall-win95.py --out /workspace/win95vm/icutrim`
   (6 s). No source/object changes; only `libsicudt.a` changed.

## Traps found while validating (important)

**Host validation with `udata_setCommonData()` is misleading unless the process links the
*stubdata* libicudata.** ICU's `doLoadFromCommonData()` (`common/udata.cpp`) tries the
user/common data (slot 0), and if an item is not found it advances to the next slot in
`gCommonICUDataArray`; for a program linked against the real `libicudata.so`, slot 1 is the
linked-in 33 MB data, so **missing items silently fall back to the full data**. With
`LD_LIBRARY_PATH=/workspace/build-i686/icu-host/stubdata:/workspace/build-i686/icu-host/lib`
the stubbed libicudata (9 KB, empty `icudt78_dat`) has no data, which exactly simulates the
Win95 static-data build. That oracle then matches the VM.

With stubdata the first trim came out **60/66** (was 66/66 before, 66/66 with original data).
Two items had to be added back:

| missing item | symptom |
|---|---|
| root **`res_index.res`** (9,648 B) | `Locale::getAvailableLocales()` → 0 → `is_locale_available()` false for *every* locale → every `Intl.*` locale resolved to the default `en` (Win95 VM showed `NumberFormat('de-DE')` → `1,234,567.89`, `DisplayNames(['de'])` → `German`). |
| **`curr/supplementalData.res`** (27,568 B) | `NumberFormat::createInstance(en_US, UNUM_CURRENCY)` / `MeasureFormat` → `U_MISSING_RESOURCE_ERROR` (currency meta-data: fraction digits). Not hit by Ladybird's own `Intl.NumberFormat` (it uses `icu::number::NumberFormatter`), but needed by ICU's legacy paths. |

After adding these two (dat 3,909,296 B) the host stubdata smoke test is **66/66 PASS**
(identical to original data). `make_trimlist.py` was updated so mode C now includes both.

## Validation

### Host ICU 78.3 smoke test (`/tmp/icutest/icu_smoke.cpp`, 66 checks)
Runs ICU 78.3 (the same version as the Win95 build) with `udata_setCommonData(trimmed)` and
stubdata libicudata (no fallback). Checks: Normalizer2 (NFC/NFD/NFKC/NFKD), Unicode props
(`u_getPropertyValueName`, `u_hasBinaryProperty`, `UnicodeSet`, script/GC), `CaseMap`
toUpper/fold, `Transliterator Halfwidth-Fullwidth` (ｶﾞ → ガ), `Collator` en/de + sort keys,
`BreakIterator` word/sentence/line/grapheme en/de, NumberFormat (decimal, currency, measure
unit, `ucurr_getName` EUR en/de), `PluralRules`, DateFormat en/de + DateTimePatternGenerator,
TimeZone (offset Europe/Berlin) + enumeration (638 zones) + TimeZoneNames en/de,
LocaleDisplayNames (de→Deutsch/Deutschland in en & de), ListFormatter, RelativeDateTimeFormatter
en/de, `uidna` (bücher.example → xn--bcher-kva.example), `Locale::getAvailableLocales` (906),
Unicode version 17.0.0.
- original data + stubdata: **66 passed, 0 failed**
- trimmed data + stubdata: **66 passed, 0 failed**

### Win95 VM (own copy: `/workspace/win95vm/icutrim-vm/`, `-m 64 -cpu pentium`, `win95net` image)
Share = new `LADYBIRD.EXE` (sha `6f0a938b…`) + `share/Lagom` (the dist resources) + old exe as
`OLD.EXE` (sha `c33bb6db…`, untrimmed, same source) + `icutest.html` (30 JS checks, selectable
with `?i=0-4`, `?i=14-19`, …), `run.bat` (`D:\LADYBIRD.EXE %* about:blank > COM1`).
Boot: ScanDisk Fix-It + Skip-Undo, network password Enter, set-password Esc, Start→Run→`d:\run.bat`.

**Works with the trimmed data (screenshots in `/workspace/port/screenshots-win95/`):**
- `about:blank` window opens, UI/toolbar fine (`icutrim-about-settings.png` after Ctrl+L
  → `about:settings` renders its CSS/HTML; note the pre-existing about:settings JS regression —
  empty zoom dropdown / missing logo — is unchanged).
- `https://example.com` loads over TLS (`icutrim-https-example-com.png`).
- `file:///d:/icutest.html?i=0-4` → 5/5 PASS (`icutrim-icu-i0-4.png`):
  `NumberFormat en-US 1,234,567.89`, `NumberFormat de-DE 1.234.567,89`,
  `Currency EUR en-US €1,234.50`, `Currency EUR de-DE 1.234,50 €`, `Unit meter de-DE 5 Meter`.
- `?i=10,14-19` → 7/7 PASS (`icutrim-icu-i10-14-19.png`): ListFormat `a, b, and c`;
  DisplayNames lang de → `Deutsch`, region de → `Deutschland`, currency en → `Euro`;
  Segmenter word → `Hello|,| |world|!`, grapheme → 2.
- `?i=11-13` → 3/3 PASS (PluralRules en/de `one/other`; Collator de sort `a,ä,b,z`).
- `?i=20-26,28-29` → 9/9 PASS (`icutrim-icu-i20-26-28-29.png`): normalize NFD/NFC/NFKC/NFKD,
  toUpperCase `STRASSE`, toLocaleUpperCase tr, getCanonicalLocales `de-DE`,
  NumberFormat resolved numberingSystem `latn`, grouping `1,234,567,890`.
- `?i=0&fw=1` (CSS `text-transform: full-width` → `Utf16String::to_fullwidth()` →
  `Transliterator::createInstance("Halfwidth-Fullwidth")` on the tiny rebuilt translit bundle):
  no crash / no VERIFY — the transliterator is created (kana glyphs render as tofu, the known
  missing-CJK-font limitation) (`icutrim-fullwidth.png`).

**Pre-existing crashes (NOT caused by the trim — verified with OLD.EXE, the untrimmed exe):**
- `Intl.DateTimeFormat` with `timeZone`/`dateStyle` (tests 5,6,7), `Date.toLocaleString` (8) and
  `Intl.RelativeTimeFormat` (9) crash WebContent with
  `VERIFICATION FAILED: m_ref_count at /workspace/src/ladybird-prerust/AK/RefCounted.h:48`
  (GPF dialog “ungültige Anweisung”, UD2). Same dialog on OLD.EXE for `?i=5` and `?i=9`
  (`icutrim-old-exe-reltimeformat-crash.png`), and OLD.EXE crashed identically on the full
  0-29 page. So this is a bug in this Ladybird snapshot independent of ICU data.
  (Caveat: `DisplayNames`/`NumberFormat` etc. were tested only on the trimmed exe, and they pass.)
- The old exe of course also had them; nothing about the trim changes these code paths.

## Files
- Report: `/workspace/port/ICUTRIM-win95.md`
- Trimmed dat: `/workspace/port/icu/icudt78l.trimmed.dat` (3,909,296 B); backup
  `/workspace/port/icu/icudt78l.dat.orig`
- Lists: `/workspace/port/icu/{keep-list.txt,keep-final.txt,remove-list.txt,add-extra.txt}`, script
  `/workspace/port/icu/make_trimlist.py`
- `libsicudt.a` before: `/workspace/port/icu/libsicudt.a.orig`; after:
  `/workspace/deps-i686/lib/libsicudt.a` (3,909,842 B; also `deps-i686/bin/libsicudt.a`)
- New exe: `/workspace/win95vm/icutrim/Ladybird.exe` (114,843,662 B, sha256 `6f0a938b…`)
- VM: `/workspace/win95vm/icutrim-vm/{qcow2/icutrim.qcow2,share/,screens/}`
- Screenshots: `/workspace/port/screenshots-win95/icutrim-*.png`
- Host smoke test: `/tmp/icutest/icu_smoke.cpp` (66 checks) — run:
  `LD_LIBRARY_PATH=/workspace/build-i686/icu-host/stubdata:/workspace/build-i686/icu-host/lib ./icu_smoke <dat>`

## Restore (if ever needed)
    cp /workspace/port/icu/icudt78l.dat.orig /workspace/3rdparty/icu/source/data/in/icudt78l.dat
    cp /workspace/port/icu/libsicudt.a.orig /workspace/deps-i686/lib/libsicudt.a
    make -C /workspace/build-i686/icu-target/data install-local   # or just use the .orig lib
    python3 /workspace/port/win95crt/build-multicall-win95.py

## Note on scope
Only ICU *data* changed. No Ladybird source file, no `/workspace/dist`, no
`/workspace/win95vm/share` and no git tracked file was modified. Build-dir change:
`--ignore-deps` added to the icupkg extract line in `/workspace/build-i686/icu-target/data/Makefile`.
