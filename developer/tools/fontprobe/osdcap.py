#!/usr/bin/env python3
"""Resumable read-only capture of the G80 OSD buffer (720x480 at ADDR, stride 4096, bytes A,B,G,R).

usage (from the repo root): python -P osdcap.py ADDR OUTBASE
Raw rows go to OUTBASE.raw (resumes from its length); PNG to OUTBASE.png when all rows are in.
A short pause between blocks keeps the camera's service interface from stalling."""
import os, sys, time
sys.path.insert(0, os.path.abspath('installer/project'))
import g80_ram_dump as rd
from PIL import Image

W, H, STRIDE, ROWB = 720, 480, 4096, 720 * 4
addr, base = int(sys.argv[1], 16), sys.argv[2]
raw = base + '.raw'
have = os.path.getsize(raw) if os.path.exists(raw) else 0
r0 = have // ROWB
cam = rd.Camera()
cache = {}


def block(a):
    if a not in cache:
        for k in range(3):
            try:
                cache[a] = cam.read_block(rd.service(a)); break
            except Exception as e:
                print('retry', hex(a), type(e).__name__, flush=True); time.sleep(1.0)
        else:
            raise SystemExit('camera stopped answering at row %d: power-cycle it and run again (resumes)' % r)
        time.sleep(0.05)
    return cache[a]


with open(raw, 'ab') as f:
    for r in range(r0, H):
        s = addr + r * STRIDE; a0 = s & ~0x3ff; buf = bytearray(); a = a0
        while a < s + ROWB:
            buf += block(a); a += 0x400
        f.write(bytes(buf[s - a0:s - a0 + ROWB])); f.flush()
        for k in [k for k in cache if k < a0 - 0x400]:
            del cache[k]
        if r % 40 == 0: print('row', r, flush=True)

data = open(raw, 'rb').read()
im = Image.new('RGB', (W, H)); px = im.load()
for r in range(H):
    for c in range(W):
        A, B, G, R = data[r * ROWB + 4 * c:r * ROWB + 4 * c + 4]; k = A / 255
        px[c, r] = (int(R * k + 60 * (1 - k)), int(G * k + 60 * (1 - k)), int(B * k + 60 * (1 - k)))
im.save(base + '.png'); print('saved', base + '.png')
