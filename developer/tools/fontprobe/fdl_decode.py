#!/usr/bin/env python3
"""Decode glyph outlines of the camera's DynaComware "FDL Font" fonts (Panasonic G80 / GX80), PC side, read-only.

The decoding is done by the firmware's own DigiType engine (GX80 1.2 postboot1), run under unicorn by fdl_emu.py; the
OpenVG path data it emits is captured. The fonts themselves can come from any image (G80 or GX80: same format).

    from fdl_decode import Font
    f = Font(r'...\\g80_decrypted\\postboot1.plaintext.bin', 0x17a600)
    g = f.glyph(0x41)       # {'advance': 680.0, 'contours': [[('M', x, y), ('L', x, y), ('Q', cx, cy, x, y), ...], ...]}
Units: 1000 per em, y up, baseline at y = 174 for Latin (em box 0..1000). Contours overlap (stroke pieces): fill non-zero.

CLI:  python -I fdl_decode.py IMAGE FONT_OFFSET CODEPOINT [FALLBACK_IMAGE FALLBACK_OFFSET]"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import fdl_emu

def font_blob(image, off):
    b = open(image, 'rb').read() if isinstance(image, str) else image
    assert b[off:off + 8] == b'FDL Font', 'no FDL font at %#x' % off
    end = b.find(b'FDL Font', off + 8)                # the engine only needs size >= the real one
    return b[off:end if end > 0 else min(len(b), off + 0x200000)]

class Font:
    def __init__(self, image, off, fallback=None):
        """fallback = (image, offset): second font the engine falls back to (the firmware pairs the main UI font with the
        language font this way)"""
        blobs = [font_blob(image, off)] + ([font_blob(*fallback)] if fallback else [])
        self.e = fdl_emu.open_engine(blobs)
    def text(self, s):
        """whole string laid out by the engine (kerning-free advance, complex-script shaping) -> (ret, contours)"""
        r, segs = self.e.path(s)
        return r, fdl_emu.contours(segs)
    def width(self, s, size=100):
        """advance of the string in pixels at the given em size, as the firmware measures it"""
        self.e.style(1, size); self.e.style(2, size); w = self.e.measure(s)[1][2]; self.e.style(1, 100); self.e.style(2, 100)
        return w
    def glyph(self, cp):
        ch = chr(cp); r, c1 = self.text(ch)
        if r != 0: return None                        # 1 = not in the font
        adv = None
        if c1:
            _, c2 = self.text(ch + ch)
            if len(c2) == 2 * len(c1):
                adv = c2[len(c1)][0][1] - c1[0][0][1]
        if adv is None: adv = self.width(ch, 100) * 10.0
        return {'advance': adv, 'contours': c1}

if __name__ == '__main__':
    a = sys.argv[1:]
    f = Font(a[0], int(a[1], 0), (a[3], int(a[4], 0)) if len(a) > 3 else None)
    g = f.glyph(int(a[2], 0))
    if g is None: sys.exit('code point not in the font')
    print('advance', g['advance'])
    for c in g['contours']: print(' '.join('%s %s' % (p[0], ','.join('%g' % v for v in p[1:])) for p in c) + ' Z')
