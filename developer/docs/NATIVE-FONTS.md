# Camera's own fonts (DynaComware FDL): probe, 22 Dec 2026

Question: can NOVA draw its text with the camera's built-in fonts instead of shipping glyphs (Barlow built in, Cyrillic /
Greek packs in NOVALANG.BIN)? That would save permanent RAM and make Japanese, Chinese, Korean, Thai, Arabic and Hindi
possible. Read-only probe on the decrypted G80 1.6 firmware; tool: `tools/fontprobe/fdl_probe.py`.

## What the firmware holds

Nine fonts in DynaComware's "FDL Font" format (the engine NOVA's S9 theme already hooks in `src/theme2.c`).

| Where | Codes | Contents |
|---|---|---|
| postboot1 @0x17a600 | 2245 | Main UI font: Latin + Latin Extended, Vietnamese, Greek, Cyrillic, all hiragana (89) and katakana (90), fullwidth forms, symbols. Resident in RAM (found in `g80_postboot_ram.bin`). |
| osdover @0x228fd0 (0x7d13e B) | 6713 | **Japanese** (loaded for camera language 0): all JIS level-1 and level-2 kanji, no kana (kana come from the main UI font). Every camera term tested is present (設定 撮影 露出 感度 絞り 焦点距離 …). |
| osdover @0x12b4ec (1 MB) | 21107 | Simplified Chinese: 20910 ideographs = the whole CJK Unified block. |
| osdover @0x19ac0 | 13170 | Traditional Chinese. |
| osdover @0x2a6110 | 11267 | Korean: all 11172 Hangul syllables. |
| osdover @0x000000 / @0xdce10 / @0x123b74 | 699 / 726 / 183 | Arabic, Devanagari, Thai. |

So character coverage is not a blocker: every script the camera's menus use is there in full.

## Format, as far as decoded

- Header (offsets from the magic): `+0x26` u32 is NOT the range count (it over- and undercounts; corrected 22 Dec:
  read until the ranges stop ascending), `+0x2e` u32 D: character map at `+D+0x16` = {u16 first, u16 last, u16 first glyph index} per range.
- Thai font: 24-bit glyph offsets, 0x100–0x180 bytes per glyph (plain outlines).
- CJK fonts: ~50 bytes per glyph on average: compressed (likely stroke/component based). **Not decoded.**

## How the camera loads them (static trace, 22 Dec; high confidence unless noted)

- `font_load(idx)`: G80 postboot1 0x94118e (GX80 0x93d272) copies the font for the current UI language with the flash
  copy routine `copy(src, dst, len)` G80 program 0x1d1296 (GX80 0x2c0696), source window 0x41020000 + osdover offset
  (GX80 0x41000000), into ONE fixed 1 MB buffer: G80 0x520ed00..0x530ecff (GX80 0x520cd00). The buffer's last byte
  caches the resident font index. String tables load just before it from 0x51dcd00 with the same routine.
- Chosen by UI language at boot / GUI init / language change, never per glyph; one font resident at a time; Latin,
  Cyrillic and Greek languages load nothing. Language -> font table: G80 postboot1 0x9afee2.
- So with a Latin camera language the buffer is idle: NOVA could copy the Japanese font into it (src 0x41248fd0,
  len 0x7d13e) for zero extra RAM. The copy routine blocks on a lock, callable from task context (medium confidence).
  Unproven: that the engine reads it in place, how the engine learns the buffer address.
- **Live-confirmed 22 Dec** (owner's G80 1.6, camera language Japanese, service USB, read-only): "FDL Font" at
  0x520ed00; first 4096 bytes identical to osdover[0x228fd0:] (Chinese/Korean fonts: <250 matching bytes); cache byte
  0x530ecff = 1. Changing the camera language needed no reboot (font_load runs on the change).
  Then switched to English (no reboot): the Japanese font stays in the buffer untouched (all 4864 bytes read from
  0x520ed00 still equal osdover[0x228fd0:]); only the cache byte changed, 1 -> 0 (= no language font). The camera does
  not clear the buffer.
  Cold boot in English: no font loaded; cache byte 0; the buffer holds untouched power-on DRAM content (75-85 % one
  bits, no zero bytes, no pointer-like words, no structure) at its start and in 7 samples spread over the whole 1 MB
  (0x522ec00 .. 0x52eec00 step 0x20000). Nothing else uses it in a Latin language: NOVA must copy the font in itself.
- Earlier live dumps (0x1d00000-0x2100000, 0x2100000-0x3400000, 0x3a00000-0x3e00000) never covered 0x520ed00: that is
  why they showed no fonts. Live check, camera set to Japanese: `g80_ram_dump.py --probe 0x520ed00 8` (control:
  0x51dcd00): expect "FDL Font", 0x530ecff == font index, bytes equal to osdover[0x228fd0:].

## Glyphs through the camera's own engine (22 Dec, emulated)

The firmware's DynaComware DigiType engine (GX80 1.2 postboot1) was run under unicorn and its outlines captured: all
nine fonts produce glyphs (Latin, Cyrillic, kana, Japanese kanji @0x228fd0, Chinese, Korean, Arabic, Thai, Devanagari).
The byte-level glyph encoding itself is still not reversed. Outlines: 1000 units/em, y up, lines + quadratic curves,
unhinted, overlapping pieces (fill non-zero). Main UI font is byte-identical on GX80 1.2 and G80 1.6. Rendered at
20/24/32 px on the PC, Japanese is clean and readable at 20 px; the Latin outline is lighter than Barlow (whether the
camera adds weight when drawing is unknown: compare with a camera screenshot).

| Function | GX80 1.2 | G80 1.6 (byte-matched, not run) |
|---|---|---|
| text -> OpenVG path | 0x938c68 | 0x92dc70 |
| measure | 0x936008 | 0x92b010 |
| set style | 0x933d80 | 0x928d88 |
| create font | 0x935542 | 0x92a54a |
| per-glyph outline builder | 0x95f9ce (caller 0x94746e) | 0x9650de |
| path builder (theme2 ENTRY_PATH) | 0x95d144 | 0x93b3d4 |
| path-mode font handle | [0x3c0532c] | [0x3c0532c] |

The harness and a Python decoder that drives it (`fdl_emu.py`, `fdl_decode.py`, `render.py`) were kept outside the
repo (session scratchpad, 22 Dec); bring them in when option 2 work starts.

## G80 engine addresses verified (22 Dec, emulator)

`tools/fontprobe/fdl_emu_g80.py` runs the G80 1.6 engine: init 0x92e898, create 0x92a54a, style 0x928d88, text->path
0x92dc70, measure 0x92b010, malloc/realloc/free 0x9580b8/0x9580f4/0x958130, style defaults table 0xaf7668, OpenVG
wrappers vgCreatePath 0x93bcbc / vgAppendPathData 0x93bd90 (+0x93bdc2, 0x93bd68), OpenVG library 0x967324..0x969324
(GX80 0x9fa000.. shifted by -0x92cdc). Outlines and widths for "AgÖжあア1/50 ISO" are identical to the GX80 run.
**Correction:** on the G80 the firmware's engine/handle block is at 0x3c052e4 (engine, +4 handle mode 8, +8 handle
mode 1), not 0x3c05324 (that was assumed from GX80).
Mode 8 handle: text->path refuses (-12) but measure works with whole-pixel widths; the firmware draws mode-8 text with
0x92b676(handle, codes, n, buf, x, y, w, h) (callers 0x941496.., per-glyph callback at engine+0x2a40). Calling it in
the emulator returned -7: not solved, parked. Proof goes with mode 1 outlines + NOVA's own rasteriser.

## Look on the real camera (22 Dec)

USB screen capture of the camera's own Setup menu (`tools/fontprobe/osdcap.py`, read-only, G80 OSD buffer 0x0564cd00 =
same as GX80, 720x480 area, stride 4096, bytes A,B,G,R): the camera draws the FDL main font at exactly the weight of the
PC render (no emboldening at draw time). So `render.py` / `out/fontprobe/menu_compare.png` are a faithful preview: the
camera font is lighter and wider than Barlow; the 50 px condensed numbers change most. Long captures can stall the
service interface (power cycle clears it); osdcap.py resumes from its .raw file.

## Open before option 2 ("native font rendering") is real

1. **Glyph decoding**: works by running the camera's engine (above). On the camera NOVA would call the engine directly
   (G80 addresses above, not yet run) or rasterize the captured outlines itself; a static decoder is optional.
2. **Run-time location**: traced and live-confirmed, including language switch and cold boot (see above).
3. **Sharpness at HUD sizes** and **first-draw cost** (Smooth ISO stutter lesson): measure once glyphs decode.
4. **Look**: replacing Barlow is a design decision (owner's call); real-camera weight now known (above).

## Option 1 measured (22 Dec): Japanese as a NOVALANG.BIN glyph pack

Draft ja.txt (831/925 strings, 376 kanji, 56 hiragana, 73 katakana), Noto Sans JP (OFL) at Barlow's sizes, block sizes
as mklang.py builds them, G80 limit 146,424 B:
all 6 fonts 652 KiB; F_ROW only 151.6 KiB; F_ROW + F_SM 221 KiB; F_SM only 114 KB; F_MD only 135 KB;
kanji used <=2 times dropped (234 left): all fonts 471 KB, F_ROW only 117.5 KiB (fits), F_ROW + F_SM 165 KiB.
Text + tables alone are 43 KB. CJK glyph cost per font: F_XS 110 B, F_SM 139, F_MD 180, F_ROW 218, F_LG 245, F_S9L 330.
Only a single font size (with trimmed kanji) fits, and i18n.c has no fallback for fonts without a pack (only F_XL->F_LG,
F_MDB->F_MD): the other text would draw nothing. ru is 94,588 B in the current build (the "74 KB" figure is stale).
Conclusion: option 1 is not a workable route for Japanese on the G80; option 2 is.

Earlier plan (22 Dec, superseded by the measurement above): Japanese via the existing system, katakana plus a small kanji set in a NOVALANG.BIN block
("option 1"). The main UI font proves the camera itself writes Japanese menus with full kana.

## On-camera proof (22 Dec 2026, G80 1.6, natfont.c, test build only)

AF/AE on NOVA Home (NATFONT_TEST=1) builds four rows through the firmware's own mode-1 handle `[0x3c052ec]` under its
font lock `[0x3bed0]` (sem take 0x312b8 / give 0x2fb3a), with the vgAppendPathData wrapper 0x93bd90 pointed at NOVA's
hook for the length of the job (path argument 0: the engine's own scratch path, nothing created or destroyed).
NOVA rasterises the edges itself (8 sub-rows, exact horizontal coverage, non-zero).

| run | result |
|---|---|
| a0205af | all rows built (rc 0, 400 glyph appends, 0 forwarded, 2243 edges), but upside down: **the live engine gives y DOWN** (the unicorn run gave y up) |
| d3d1a09 | correct: Latin, Cyrillic, Greek, kana clean; Barlow F_ROW shows `?` for the Cyrillic/Greek row in this build |

Timings (camera, 26 px): outline capture 29 ms for 32 strings (< 1 ms per string); raster per frame for the
4 rows 23/30 ms (typical/max) scanning all edges per sub-row, 12/19 ms with per-row active edges. Too slow to
rasterise every frame for a full menu: production needs a glyph cache (rasterise once per code and size, blit after),
held in the memory Barlow frees.

## Japanese on the camera (22 Dec 2026, camera-verified, 68ab8ed + 69bfb9f)

- Live read (camera set to Japanese): the engine block [0x3c052e4] = 0x3434b00 holds a font record per font data
  ({ptr, len, id, engine}): main font 0xa9a600 / 0x59a7b and the Japanese font 0x520ed00 / 0x7d13e. The firmware's mode-1
  handle [0x3c052ec] links the main font only, so text->path fails for kanji (rc 1, also in the emulator).
- natfont.c creates one handle of its own, once, under the font lock: create 0x92a54a(engine, {main, len}, 1,
  {0x520ed00, 0x7d13e} as fallback, 0). It is used only for letters the main font lacks. Engine heap, never freed.
- The Japanese font's character map has 4111 ranges (the main font's loop cap of 4000 missed the last ones): both maps are
  counted once and searched by halves.
- Language: Auto (camera) with camera language 0 gives ja only while byte 0x530ecff == 1 and "FDL Font" sits at
  0x520ed00; no manual entry in the Language row. If the engine refuses the handle, NOVA stays English.
- lang/ja.txt: machine-assisted draft (831/925 strings), G80 only (mklang --g80), block 43 KB, no glyph packs. Needs review
  by a native speaker.
- Boot chip: its kanji were not cached at the first draw and the chip redraws only on a text change; gfx.c now flags a
  blank draw and ovl.c redraws the chip when new letters arrive.

## Chinese, Korean, Vietnamese (22 Dec 2026, camera-verified, ca48b45 / f199946 / 8c15862)

- font_load creates the firmware's handles as create(engine, list 0x3476b64, mode, list + 8 * font idx, 0): they carry the
  resident language font as fallback (the live handle looks exactly like an emulated one made with the fallback). natfont now
  asks the camera's own handle; only if that gives no outline does a job create a handle of its own and destroy it
  (0x92a696) before it releases the font lock. The own handle of 68ab8ed (kept for the whole boot) is gone.
- Cache byte 0x530ecff: 1 Japanese, 2 Simplified Chinese, 3 Traditional Chinese, 4 Korean (5 Arabic, 6 Thai, 7 Hindi: not drawn).
- Camera language byte -> NOVA: 0 ja, 6 zhs, 7 zht, 13 ko (the byte is 13 on the camera; the string tables have Korean at 14
  and Thai at 13, so both are accepted and the loaded font decides), 25 vi (main font, no language font).
- Translations zhs / zht / ko / vi: machine-assisted drafts with the camera's own terms (osdover string tables, 28 pointer
  tables 0x818c apart from 0x2df340), every letter checked against the fonts. Need native review.
