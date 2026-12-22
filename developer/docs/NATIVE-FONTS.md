# Camera's own fonts (DynaComware FDL): probe, 22 Dec 2026

Question: can NOVA draw its text with the camera's built-in fonts instead of shipping glyphs (Barlow built in, Cyrillic /
Greek packs in NOVALANG.BIN)? That would save permanent RAM and make Japanese, Chinese, Korean, Thai, Arabic and Hindi
possible. Read-only probe on the decrypted G80 1.6 firmware; tool: `tools/fontprobe/fdl_probe.py`.

## What the firmware holds

Nine fonts in DynaComware's "FDL Font" format (the engine NOVA's S9 theme already hooks in `src/theme2.c`).

| Where | Codes | Contents |
|---|---|---|
| postboot1 @0x17a600 | 2245 | Main UI font: Latin + Latin Extended, Vietnamese, Greek, Cyrillic, all hiragana (89) and katakana (90), fullwidth forms, symbols. Resident in RAM (found in `g80_postboot_ram.bin`). |
| osdover @0x12b4ec (1 MB) | 21107 | CJK ideographs, 20910 = the whole CJK Unified block. Covers all 3059 JIS level-1 kanji and every camera term tested (設定 撮影 露出 感度 絞り 焦点距離 …). |
| osdover @0x19ac0 | 2817 | 2813 ideographs, 819/3059 JIS level 1 (a regional variant subset, presumably Chinese shapes). |
| osdover @0x228fd0 | 1508 | 1389 ideographs + punctuation (another variant subset). |
| osdover @0x2a6110 | 11267 | Korean: all 11172 Hangul syllables. |
| osdover @0x000000 / @0xdce10 / @0x123b74 | 699 / 726 / 183 | Arabic, Devanagari, Thai. |

So character coverage is not a blocker: every script the camera's menus use is there in full.

## Format, as far as decoded

- Header (offsets from the magic): `+0x26` u32 range count (can overshoot; the table ends where ranges stop
  ascending), `+0x2e` u32 D: character map at `+D+0x16` = {u16 first, u16 last, u16 first glyph index} per range.
- Thai font: 24-bit glyph offsets, 0x100–0x180 bytes per glyph (plain outlines).
- CJK fonts: ~50 bytes per glyph on average: compressed (likely stroke/component based). **Not decoded.**

## Open before option 2 ("native font rendering") is real

1. **Glyph decoding**: reverse the FDL glyph format from the firmware's own path builder (`orig_path`, GX80 1.2
   0x95d144; G80 address not mapped yet), or run that function in an emulator and capture the outlines it hands to
   `vgAppendPathData` (`FW_VG_APPEND`). Either is several days of work.
2. **Where osdover lives at run time**: none of the osdover fonts appear in the live RAM dumps we have
   (0x1d00000–0x2100000, 0x2100000–0x3400000, 0x3a00000–0x3e00000). It may load only the current language's font, or sit
   outside those ranges. Needs a live search on the camera.
3. **Sharpness at HUD sizes** and **first-draw cost** (Smooth ISO stutter lesson): measure once glyphs decode.
4. **Look**: replacing Barlow is a design decision (owner's call), possibly only for non-Latin languages.

Short term (agreed 22 Dec): Japanese via the existing system, katakana plus a small kanji set in a NOVALANG.BIN block
("option 1"). The main UI font proves the camera itself writes Japanese menus with full kana.
