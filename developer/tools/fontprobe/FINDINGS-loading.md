# Where the camera loads its osdover (DynaComware FDL) fonts: static analysis, 22 Dec 2026

Static only (decrypted GX80 1.2 + G80 1.6 images, no camera). Scripts in this folder: scan.py, xref.py, xr2.py, blx.py
(BL/B.W caller finder), cov2.py (real char coverage). Disassembly via developer/tools/port13/fwdis.py.
Notation: pb1 = postboot1 (base 0x920000), prog = program (base 0x20000).

## 1. The loader (one function, one fixed RAM buffer)

Font loader = `font_load(idx)`:
- GX80 1.2: pb1 **0x93d272** (get-current-idx = 0x93d26c)
- G80 1.6: pb1 **0x94118e** (get-current-idx = 0x941188)

State struct (engine handle [0], two font instances [4],[8], current idx [0xc]) at GX80 0x3c05324 / G80 0x3c052e4.
Only caller of font_load: the "language enum -> font idx" function (GX80 pb1 0x961f3e, G80 pb1 0x9afee2), which is reached
by `b.w` from the language-apply code (GX80 0xa3c28e, G80 0xa0a288) with the mapped language enum.

Core (GX80, 0x93d2ca..0x93d30e; G80 0x9411e6..0x94122a, identical logic):

    ldr  r1,=0x0520cd00           ; G80 0x0520ed00  = destination (fixed RAM)
    cmp  r5,#8 ; bhs skip
    tbb  [pc,r5]                  ; table 1d 04 07 0a 0d 10 13 17 (idx0 = nothing to load)
      idx1: r2=0x7d13e r0=0x6228fd0      idx2: r2=0xfdae4 r0=0x612b4ec
      idx3: r2=0xc334f r0=0x6019ac0      idx4: r2=0x39230 r0=0x62a6110
      idx5: r2=0x19abe r0=0x6000000      idx6: r2=0x7978  r0=0x6123b74
      idx7: r2=0x46d63 r0=0x60dce10
    add  r0,r0,#0x3b000000        ; G80: add r0,r3 with r3 = 0x3b020000
    bl   0x2c0696 (G80 0x1d1296)  ; copy(src, dst, len)
    strb r7,[r8]                  ; r8 = 0x530ccff (G80 0x530ecff): "which font is resident" cache byte

Sizes equal the distances between the fonts in osdover (e.g. 0x228fd0 + 0x7d13e = 0x2a610e). Each blob begins with the
"FDL Font" magic at its first byte, so the buffer starts with `46 44 4c 20 46 6f 6e 74` when a font is resident.

- Source window: flash address = 0x41000000 + osdover offset (GX80), **0x41020000 + osdover offset (G80)**. 
- Copy routine (GX80 prog 0x2c0696, G80 prog 0x1d1296): arguments (r0 = flash window address, r1 = RAM dest, r2 = byte
  count). Checks 0x40000000 <= src, src+len <= 0x472a0000 (G80 0x47280000), takes a lock (0x30fec / G80 0x312b8, id 0x80 / 0x7f,
  released with 0x2f86e / 0x2fb3a), reads 512-byte sectors (0x2c005e / G80 0x1d0c5e) through a 512 B bounce buffer
  (0x20071b8 / G80 0x204d2ac), first call runs a one-time init (flag byte 0x1d7c04c / G80 0x1d9c93c). Task context only
  (it blocks on a lock). Same routine loads the string tables: pb1 0xa3c25a/0xa3c268 (G80 0xa0a254/0xa0a260).
- Destination is **fixed**, not heap: a contiguous RAM layout string block 0x51dcd00 (G80: 0x51dcd00, 0x28000 B) -> second
  block 0x5204d00 (0x8000 B; G80 0xa000 B) -> **font buffer 0x520cd00 (G80 0x520ed00), exactly 1 MB** (0x520ed00+0xFFFFF =
  0x530ecff, the cache byte sits in the last byte; biggest font 0xfdae4 B fits). Boot code zeroes the cache byte
  (prog 0x17c066: `ldr r0,=0x530ccff ; strb r4,[r0]`, G80 literal at prog 0x178b1c).

## 2. Selection: by UI language, once per language change, never per glyph

Language set path: set_language (GX80 pb1 0xa3c32c, G80 0xa0a32c) stores the language byte (GX80 0x3c64e70, G80 0x3c64ecc),
calls the string loader (0xa3c17c / G80 0xa0a16c) then the font mapping (0xa3c28e / G80 0xa0a288). The same mapping is also
run from the GUI re-init at 0xa06edc. So: at boot / GUI init and on every language change; if the new font idx equals
the cached byte, nothing is copied. One font resident at a time.

Language table (camera string-table index, 28 entries, the tbb at pb1 0xa3c296) -> enum -> font idx (0x961f3e):

| camera lang idx | enum | font idx | osdover offset | content (verified, see 4) |
|---|---|---|---|---|
| 0 Japanese (string sample: 設定／解除) | 0 | 1 | **0x228fd0**, 0x7d13e B | **Japanese**: 6713 codes, ALL 3059 JIS-1 + 3441 JIS-2 kanji, no kana (kana come from the postboot1 UI font) |
| 6 zh (Simplified: 标记／取消标记) | 9 | 2 | 0x12b4ec, 0xfdae4 B | CJK Unified 21107 codes |
| 7 zh (Traditional: 標記／取消標記) | 0xa | 3 | 0x19ac0, 0xc334f B | Traditional, 13170 codes |
| 13 Korean (설정/취소) | 0x10 | 4 | 0x2a6110, 0x39230 B | Hangul |
| 17, 18 (Arabic family) | 3 / 0x14 | 5 | 0x0, 0x19abe B | Arabic |
| 14 Thai (เลิก) | 2 | 6 | 0x123b74, 0x7978 B | Thai |
| 26 Hindi | 0x1a | 7 | 0xdce10, 0x46d63 B | Devanagari |
| every other (Latin, Cyrillic, Greek, ...) | -- | 0 | nothing loaded | covered by the resident UI font |

Enum values per camera lang idx (from the tbb table): 0->0 1->1 2->4 3->5 4->7 5->8 6->9 7->0xa 8->0xb 9->0xc 10->0xd 11->0xe 12->0xf
13->0x10 14->2 15->0x11 16->0x12 17->3 18->0x14 19->0x15 20->0x16 21->0x17 22->0x13 23->0x18 24->0x19 25->0x1a(?) 26->0x1b ...
(only the enums 0,2,3,9,0xa,0x10,0x14,0x1a reach a font; the exact enum of idx 25/26 was not hand-verified: the Hindi
string block is idx 26 by script count, and enum 0x1a is the Devanagari case. Re-check before relying on Hindi.)
The G80 mapping function is byte-identical in logic (G80 has one more default value, 0x1d).
Note i18n.c's comment "13 th 14 ko" is swapped versus the firmware (13 = Korean, 14 = Thai); harmless there (CAM[13..14]=1).

## 3. Could NOVA use it regardless of language?

Yes in principle; read side is simple, decode side is NOT solved (FDL glyph format still undecoded).
- Call the copy routine itself: `int copy(u32 flash_window_addr, void *dst, u32 len)` at **G80 prog 0x1d1296** (Thumb,
  task context). Japanese: src = 0x41020000 + 0x228fd0 = **0x41248fd0**, len 0x7d13e (512,318 B). Full CJK (Simplified): src = 0x4114b4ec, len 0xfdae4.
- Buffer need: Japanese 0.5 MB, any single font up to 1 MB. **The camera's own font buffer G80 0x520ed00..0x530ecff is idle
  whenever the camera language is a Latin/Cyrillic/Greek one (idx 0 loads nothing)**, so NOVA could load Japanese into it
  for zero extra RAM; the cache byte 0x530ecff then still reads 0, so the firmware reloads its own font on a later language
  change (assumption: the engine only reads the buffer when idx != 0 -- not proven). If the camera language is one of the
  font languages the buffer is in use: read from it (same font) or use NOVA's own buffer.
- Alternative: call font_load(1) (G80 0x94118e) to make the firmware load Japanese; this swaps the engine instances and
  mapping state ([0x3c052e4+0xc]) and would have to be undone: more intrusive than a direct copy.
- Not determined: how the DynaComware engine is told the buffer address (no other literal of 0x520ed00 exists in prog/pb1/
  pb2/pb5; probably the engine config at GX80 0x341b3c4 / G80 0x3476b64 or the fixed layout), whether it reads in place or
  decompresses elsewhere, and the glyph format.

## 4. Corrections to NATIVE-FONTS.md / fdl_probe.py

fdl_probe stops reading the character map after `B` ranges (header +0x26), but B undercounts for the regional fonts.
Reading until the ranges stop ascending (cov2.py):
- 0x228fd0: 4111 ranges, **6713 codes**, JIS-1 3059/3059, JIS-2-like 3441/3441 (NOT "1508 codes / 855 of JIS-1").
  This is the font the camera loads for Japanese; the 21107-code font is NOT what Japanese uses (that is Simplified Chinese).
- 0x19ac0: 3711 ranges, 13170 codes (Traditional Chinese, 2598/3059 JIS-1).
- 0x12b4ec: 75 ranges, 21107 codes.
Hiragana/katakana are absent from all CJK fonts: kana comes from the resident UI font (matches "main UI font has all kana").
Open item 2 of NATIVE-FONTS.md is answered: the fonts load into 0x520ed00 (G80), which lies OUTSIDE every RAM dump taken so
far (0x1d00000-0x2100000, 0x2100000-0x3400000, 0x3a00000-0x3e00000).

## 5. Read-only live check on a camera set to Japanese (G80)

Tool: `python -I installer/project/g80_ram_dump.py` (service USB 04da:2370, 0x5c block read, address = 0x80000000|phys).
1. Camera language = Japanese (change the language, then leave the menu so set_language ran). Normal mode (or service idle,
   but normal is safer for RAM content).
2. Probe first, small: `--probe 0x520ed00 8` (also `--probe 0x51dcd00 8` as a known-mapped control: UTF-16 string table).
   Unmapped reads can stall the firmware (battery pull recovers).
3. Expect at 0x520ed00: `46 44 4c 20 46 6f 6e 74 00...` ("FDL Font"), the same bytes as osdover[0x228fd0:], and 0x530ecff == 0x01.
4. If it matches: `--dump 0x520ed00 0x5290000 out.bin` (0x520ed00 is not 1024-aligned: use `--dump 0x520ec00 0x5290000`)
   and compare against osdover.plaintext.bin[0x228fd0:0x228fd0+0x7d13e]. Optional: dump 0x530ec00..0x530f000 for the cache byte,
   and 0x3c052e4..0x3c052f4 for the state struct (+0xc = current font idx, expect 1).
5. Repeat on Simplified Chinese (expect idx 2 = 0x12b4ec content) if wanted; English should show 0 at 0x530ecff.

## Confidence
Loader function, copy routine, table, sizes, buffer layout, language->font mapping: high (decoded code, literal pools and
string-table scripts agree, sizes match osdover layout). "Idle buffer is free for NOVA": medium. Engine reading in place from
the buffer: medium-low. Hindi enum detail and exact tbb entries 15-27: medium.
