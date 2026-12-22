# FDL glyph decoding: findings (22 Dec 2026)

## Result
All nine FDL fonts decode, by running the firmware's own DynaComware **DigiType** engine (GX80 1.2 postboot1) under
unicorn and capturing the OpenVG path data it emits (`fdl_emu.py`, wrapped by `fdl_decode.py`). The byte-level glyph
encoding was **not** reversed statically; it is not needed for "native font rendering" either, since NOVA on the camera
would call the same engine.

Tested OK: main UI font (Latin, Cyrillic, kana), osdover 0x228fd0 (Japanese kanji), 0x12b4ec (Simplified Chinese),
0x2a6110 (Korean), 0x000000 (Arabic, shaped), 0x123b74 (Thai), 0xdce10 (Devanagari). 0x19ac0 loads; the one test
character (设) is not in it (engine returns 1 = glyph missing).

The main UI font is byte-identical on GX80 1.2 (pb1 @0x17eaf8) and G80 1.6 (pb1 @0x17a600), 0x59a7b bytes. The osdover
fonts sit at the same offsets on both models.

## Outline format as the engine emits it
- 1000 units per em, y up, Latin baseline y = 174, cap top y = 873. Not hinted: same coordinates at every size; the
  engine only sets a scale matrix (size / 1000).
- Segments: MOVE_TO, LINE_TO, QUAD_TO (quadratic), CLOSE; float coordinates (path datatype 3 = VG_PATH_DATATYPE_F).
- A glyph is several **overlapping** closed pieces (stroke parts; "A" = left leg + bar, right leg). Fill non-zero.
- Advance: Latin proportional (A = 673), kana/kanji 1000. Style 0x2f adds letter spacing.

## How the firmware uses the engine (GX80 1.2 address / G80 1.6 address, both postboot1 at 0x920000)
G80 addresses found by byte matching against GX80 code; not run on G80.

| What | GX80 1.2 | G80 1.6 |
|---|---|---|
| firmware init (builds font list, creates the two font handles) | 0x93d0d4 | 0x940ff0 |
| font_load(language): copies one osdover font to RAM, re-creates handles | 0x93d272 | 0x94118e |
| engine init | 0x939890 | 0x92e898 |
| create font (engine, {ptr,size}* main, mode, {ptr,size}* fallback, 0) | 0x935542 | 0x92a54a |
| set style (handle, id, value) | 0x933d80 | 0x928d88 |
| text -> OpenVG path (handle, u16 codes, n, &vgpath, 0) | 0x938c68 (wrapper 0x9392b6) | 0x92dc70 (0x92e2be) |
| measure (handle, codes, n, int out[4], 0, buf): out[2] = width px, out[3] = height px | 0x936008 | 0x92b010 |
| per-glyph outline builder, called from 0x94746e (offset into font, ...) | 0x95f9ce | 0x9650de |
| firmware text path builder (NOVA's ENTRY_PATH) | 0x95d144 | 0x93b3d4 |
| firmware measure (NOVA's ENTRY_MEASURE) | 0x93d5c4 | 0x9414e4 |
| vg create path / append path data | 0x95f46a / 0x95f53e | 0x93bcbc / 0x93bd90 (append: weak match, verify) |
| engine malloc / realloc / free | 0x956a60 / 0x956a9c / 0x956ad8 | 0x9580b8 / 0x9580f4 / 0x958130 |

Globals (same on both models): engine handle [0x3c05324], font handle mode 8 [0x3c05328], font handle mode 1 (the
OpenVG path one, used by the text path builder) [0x3c0532c], current language [0x3c05330]. Font list at 0x341b3c4:
entry 0 = main font in postboot1, entries 1..7 = {0x520cd00 (G80 0x520ed00), size}. Engine config .data block at
0x3c029f0..0x3c02a90 (max fonts 10 at 0x3c02a74, max size 128 px at 0x3c02a64); values in `fdl_emu.py` were read from
the live G80 RAM dump.

**Only one language font is in RAM at a time.** font_load copies it from the flash-mapped osdover (0x41000000 + offset)
into the fixed buffer, picked by a jump table on the font index (0..7). The seven sources: 0x228fd0 (0x7d13e bytes),
0x12b4ec (0xfdae4), 0x19ac0 (0xc334f), 0x2a6110 (0x39230), 0x000000 (0x19abe), 0x123b74 (0x7978), 0xdce10 (0x46d63).
Which index picks which was not read out of the jump table. This answers "where does osdover live at run time" in NATIVE-FONTS.md.

Styles the text path builder sets per draw: 1 = width px (attr[0]), 2 = height px (attr[1]), 0x2f = letter spacing
(attr[6], signed), 0x2a = 0x200e / 0x200f (direction, attr[7]), 0x14 = 0. Defaults for styles 0..5 from the table at
0xafd124 (GX80): 0, 24, 24, 0, 0, 0.

## Files
- `fdl_emu.py`: unicorn harness (needs GX80 1.2 postboot1 + program images, unicorn from the user site-packages).
- `fdl_decode.py`: `Font(image, offset, fallback=(image, offset)).glyph(cp)` -> advance + contours; `.text(str)`.
- `render.py`: own non-zero rasteriser (8x8 supersampling), writes `png/`.
- `tdis.py`, `t*.py`: scratch disassembler and experiments.

## Open
1. **Weight.** The bare outline of the main font is light. Whether the camera adds weight (stroke at draw time, or a
   style not found here) is unknown; the PNGs show fill only. Compare with a camera screenshot before judging the look.
2. The camera rasterises with its GPU's OpenVG; the PNGs use a PC rasteriser, so edge quality is indicative only.
3. Static byte format (opcodes such as 70 00 / b5 xx / 92 / 9a / 96 / 9e / 07 / 03 in the Thai glyph data) not decoded.
   Next step if wanted: read 0x95f9ce and its caller at 0x94746e, check against `fdl_decode.py` output.
4. G80 addresses are byte-match results only. First-draw cost on the camera not measured.
5. Styles 3, 4, 5 not understood (4 changes the measured width, 5 emits HLINE segments).
