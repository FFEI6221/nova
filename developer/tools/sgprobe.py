#!/usr/bin/env python3
"""sgprobe.py -- read the G80 Smooth ISO stutter probe (a:\\SGPRBnn.BIN, expo.c SG_PROBE).

One file per recording: the last <= 1024 calls of the sensor gain apply (G80 0x29e480) before the stop.
Prints one line per frame and flags frames where the sensor stage split changes direction (A <-> B switch),
the code hits a floor, or the digital gain is not unity.

usage: python sgprobe.py D:/SGPRB00.BIN [--all]
"""
import struct, sys

HDR = struct.Struct("<8I")
ENT = struct.Struct("<IhhHHHHhHIHBBhh")      # 32 B, see sgp_e_t in src/expo.c


def load(path):
    b = open(path, "rb").read()
    magic, n, idx, esz, take, frames, _, _ = HDR.unpack_from(b, 0)
    if magic != 0x31504753 or esz != ENT.size:
        raise SystemExit("%s: not an SGP1 file (magic %08x esz %d)" % (path, magic, esz))
    ring = [ENT.unpack_from(b, HDR.size + i * ENT.size) for i in range(1024)]
    order = list(range(idx - n, idx)) if n < 1024 else list(range(idx, idx + 1024))
    return take, frames, [ring[i % 1024] for i in order]


def main():
    path = sys.argv[1]; show_all = "--all" in sys.argv
    take, frames, es = load(path)
    print("take %d: %d frames logged, %d kept" % (take, frames, len(es)))
    print("   #   ms   rec req  gin  gout lines code   A    B   dig  lin     m0   err  aut  flags")
    t0 = es[0][0] if es else 0; prev = None
    for k, e in enumerate(es):
        t, gin, gout, lines, code, sa, sb, dig, lin, m0, bv, rec, req, err, aut = e
        fl = []
        if prev:
            da, db = sa - prev[5], sb - prev[6]
            if da and db: fl.append("A+B move")
            if (da != 0) != (prev_da != 0) or (db != 0) != (prev_db != 0): fl.append("stage switch")
            if lines != prev[3]: fl.append("lines")
            if m0 != prev[9]: fl.append("mode")
            if t - prev[0] > 50: fl.append("gap %d ms" % (t - prev[0]))
            prev_da, prev_db = da, db
        else:
            prev_da = prev_db = 0
        if lin != 0x400: fl.append("digital")
        if show_all or fl:
            print("%4d %6d %d/%d  %02x %5d %5d %5d %4d %4d %4d %4d %5d %08x %5d %5d  %s" % (
                k, t - t0, rec & 1, rec >> 1, req, gin, gout, lines, code, sa, sb, dig, lin, m0, err, aut, ", ".join(fl)))
        prev = e


if __name__ == "__main__":
    main()
