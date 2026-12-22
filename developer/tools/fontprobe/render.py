#!/usr/bin/env python3
"""Render sample strings from the camera's FDL fonts (outlines from fdl_decode.py) and NOVA's Barlow, white on black."""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import numpy as np
from PIL import Image, ImageDraw, ImageFont
from fdl_decode import Font
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(HERE, '..', '..', 'out', 'fontprobe'); os.makedirs(OUT, exist_ok=True)
NOVA = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..') + '/'
G80 = NOVA + 'firmware/preserved/g80_decrypted/'
SSY, SSX = 8, 8

def flatten(contours, scale, ox, oy):
    """-> edges (x0, y0, x1, y1) in pixels, y down"""
    E = []
    for c in contours:
        pts = [(c[0][1], c[0][2])]
        for s in c[1:]:
            x0, y0 = pts[-1]
            if s[0] == 'L': pts.append((s[1], s[2]))
            elif s[0] == 'Q':
                for t in np.linspace(0, 1, 9)[1:]:
                    pts.append(((1 - t) ** 2 * x0 + 2 * t * (1 - t) * s[1] + t * t * s[3], (1 - t) ** 2 * y0 + 2 * t * (1 - t) * s[2] + t * t * s[4]))
            else:
                for t in np.linspace(0, 1, 13)[1:]:
                    u = 1 - t
                    pts.append((u ** 3 * x0 + 3 * u * u * t * s[1] + 3 * u * t * t * s[3] + t ** 3 * s[5], u ** 3 * y0 + 3 * u * u * t * s[2] + 3 * u * t * t * s[4] + t ** 3 * s[6]))
        if pts[0] != pts[-1]: pts.append(pts[0])
        for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
            E.append((ox + x0 * scale, oy - y0 * scale, ox + x1 * scale, oy - y1 * scale))
    return np.array(E, dtype=np.float64).reshape(-1, 4)

def raster(E, w, h):
    """non-zero winding fill, SSX x SSY supersampling -> uint8 coverage"""
    acc = np.zeros((h, w * SSX), dtype=np.float32)
    x0, y0, x1, y1 = E.T
    d = np.where(y1 > y0, 1, -1); ya, yb = np.minimum(y0, y1), np.maximum(y0, y1)
    with np.errstate(divide='ignore', invalid='ignore'): sl = (x1 - x0) / (y1 - y0)
    for row in range(h * SSY):
        y = (row + 0.5) / SSY
        m = (ya <= y) & (y < yb)
        if not m.any(): continue
        xs = (x0[m] + (y - y0[m]) * sl[m]) * SSX; ds = d[m]; o = np.argsort(xs); xs, ds = xs[o], ds[o]
        wn = np.cumsum(ds); line = acc[row // SSY]
        for i in range(len(xs) - 1):
            if wn[i] != 0:
                a, b = int(round(xs[i])), int(round(xs[i + 1]))
                a, b = max(a, 0), min(b, w * SSX)
                if b > a: line[a:b] += 1
    cov = acc.reshape(h, w, SSX).sum(axis=2) / (SSX * SSY)
    return (np.clip(cov, 0, 1) * 255 + 0.5).astype(np.uint8)

def fdl_line(font, text, size, pad=4):
    r, c = font.text(text)
    scale = size / 1000.0; w = font.width(text, size) + 2 * pad; h = int(size * 1.25) + 2 * pad
    E = flatten(c, scale, pad, pad + size * 1.0625)          # em box 0..1000 plus a little head room
    return Image.fromarray(raster(E, w, h), 'L')

def ttf_line(path, text, size, pad=4):
    f = ImageFont.truetype(path, size); w = int(f.getlength(text)) + 2 * pad + 2; h = int(size * 1.25) + 2 * pad
    im = Image.new('L', (w, h), 0); asc, _ = f.getmetrics()
    ImageDraw.Draw(im).text((pad, pad + int(size * 0.889) - asc + int(size * 0.0625)), text, font=f, fill=255)   # baseline at the FDL baseline (174/1000 above the em bottom)
    return im

def main():
    main_f = Font(G80 + 'postboot1.plaintext.bin', 0x17a600)
    jp = Font(G80 + 'postboot1.plaintext.bin', 0x17a600, (G80 + 'osdover.plaintext.bin', 0x228fd0))   # Japanese kanji font (0x12b4ec = Simplified Chinese)
    LAT, CYR, JPN = 'Shutter 1/50 ISO 800', 'Выдержка', 'シャッター速度 設定 露出補正 焦点距離'
    rows = []
    for size in (20, 24, 32):
        items = [('fdl_latin', fdl_line(main_f, LAT, size), 'camera font (FDL main UI font)'),
                 ('barlow_medium_latin', ttf_line(NOVA + 'developer/gen/fonts/Barlow-Medium.ttf', LAT, size), 'Barlow Medium (NOVA)'),
                 ('barlow_semibold_latin', ttf_line(NOVA + 'developer/gen/fonts/Barlow-SemiBold.ttf', LAT, size), 'Barlow SemiBold (NOVA)'),
                 ('fdl_cyrillic', fdl_line(main_f, CYR, size), 'camera font, Cyrillic'),
                 ('fdl_japanese', fdl_line(jp, JPN, size), 'camera font, kana (main) + kanji (osdover @0x228fd0, Japanese)')]
        for name, im, label in items:
            im.save(os.path.join(OUT, '%s_%dpx.png' % (name, size))); rows.append(('%d px: %s' % (size, label), im))
    lab = ImageFont.load_default()
    for zoom, fn in ((1, 'sheet_1x.png'), (3, 'sheet_3x.png')):
        W = max(im.width * zoom for _, im in rows) + 16; H = sum(im.height * zoom + 16 for _, im in rows) + 8
        sheet = Image.new('L', (W, H), 0); d = ImageDraw.Draw(sheet); y = 4
        for label, im in rows:
            d.text((8, y), label, font=lab, fill=110); y += 12
            sheet.paste(im.resize((im.width * zoom, im.height * zoom), Image.NEAREST) if zoom > 1 else im, (8, y)); y += im.height * zoom + 4
        sheet.save(os.path.join(OUT, fn))
    print('written to', OUT)

if __name__ == '__main__':
    main()
