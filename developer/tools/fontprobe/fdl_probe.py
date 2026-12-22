#!/usr/bin/env python3
"""Inventory of the camera's own DynaComware "FDL Font" blobs (read-only, PC side).

usage: python fdl_probe.py [DECRYPTED_DIR]   (default firmware/preserved/g80_decrypted)

Header (offsets from the "FDL Font" magic), as far as decoded on 22 Dec 2026:
  +0x22 u32 A, +0x26 u32 B (NOT the range count: it over- and undercounts; the table ends where ranges stop ascending),
  +0x2a u32 C, +0x2e u32 D: character map at +D+0x16 = B x {u16 first, u16 last, u16 first glyph index}.
Small fonts (Thai/Arabic/Devanagari) use a header variant (A == C == E) whose map still sits at +D+0x16.
Glyph data is NOT decoded: Thai glyphs ~0x100-0x180 bytes (24-bit offset table), CJK ~50 bytes (compressed)."""
import json, os, struct, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), '..', '..', '..'))
SCRIPTS = [('Latin', 0x0, 0x24f), ('Greek', 0x370, 0x3ff), ('Cyrillic', 0x400, 0x52f), ('Arabic', 0x600, 0x6ff),
           ('Devanagari', 0x900, 0x97f), ('Thai', 0xe00, 0xe7f), ('Vietnamese/Latin ext', 0x1e00, 0x1eff),
           ('Punctuation/symbols', 0x2000, 0x2bff), ('CJK punctuation', 0x3000, 0x303f), ('Hiragana', 0x3040, 0x309f),
           ('Katakana', 0x30a0, 0x30ff), ('CJK ideographs', 0x4e00, 0x9fff), ('Hangul', 0xac00, 0xd7af),
           ('Private use', 0xe000, 0xf8ff), ('Fullwidth', 0xff00, 0xffef)]


def fonts(blob):
    i = 0
    while (o := blob.find(b'FDL Font', i)) >= 0:
        i = o + 8
        A, B, C, D, E = struct.unpack_from('<5I', blob, o + 0x22)
        if B > 5000 or o + D + 0x16 > len(blob):
            continue
        ranges = []
        for k in range(0x10000):                 # B is not the length: read until the ranges stop ascending
            if o + D + 0x16 + 6 * k + 6 > len(blob):
                break
            lo, hi, g = struct.unpack_from('<3H', blob, o + D + 0x16 + 6 * k)
            if lo > hi or (ranges and ranges[-1][1] >= lo):
                break
            ranges.append((lo, hi, g))
        yield o, ranges


def coverage(ranges):
    c = {}
    for lo, hi, _ in ranges:
        for cp in range(lo, hi + 1):
            n = next((s for s, a, b in SCRIPTS if a <= cp <= b), 'other')
            c[n] = c.get(n, 0) + 1
    return c


def jis_level1():
    out = []
    for a in range(0x88, 0x99):
        for b in list(range(0x40, 0x7f)) + list(range(0x80, 0xfd)):
            try:
                ch = bytes([a, b]).decode('cp932')
            except UnicodeDecodeError:
                continue
            if len(ch) == 1 and 0x4e00 <= ord(ch) <= 0x9fff:
                out.append(ch)
    return out


def main():
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, 'firmware', 'preserved', 'g80_decrypted')
    lvl1 = jis_level1()
    for name in ('postboot1', 'osdover'):
        blob = open(os.path.join(d, name + '.plaintext.bin'), 'rb').read()
        for o, r in fonts(blob):
            cov = coverage(r)
            has = lambda ch: any(lo <= ord(ch) <= hi for lo, hi, _ in r)
            k = sum(has(ch) for ch in lvl1) if cov.get('CJK ideographs') else 0
            print('%-9s @0x%07x  %4d ranges %6d codes  JIS-1 kanji %4d/%d  %s'
                  % (name, o, len(r), sum(h - l + 1 for l, h, _ in r), k, len(lvl1), json.dumps(cov)))


if __name__ == '__main__':
    main()
