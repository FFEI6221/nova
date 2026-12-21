#!/usr/bin/env python3
"""kpprobe.py -- read the G80 card keeper probe (a:\\KPPRB.BIN this start, a:\\KPPRV.BIN the start before, fw.c KP_PROBE).

1. image: did NOVA's file image in RAM still equal a:\\NOVAG80.BIN? Expected: exactly 4 bytes differ, all in the
   .loadmark word ('LOAD' in the file, 0 in RAM).
2. buffer: which 1 MiB blocks of the R1 arena (0x0c000000..0x0d000000) and the gap 0x91d700..0x91f000 (and "pb1tail" 0xcec400..0xd20000) changed, per
   state (memory mode, card in/out, recording). A block that changed while the card was out cannot hold the copy.

usage: python kpprobe.py D:/KPPRB.BIN
"""
import struct, sys

HDR = struct.Struct("<14I2I")
ENT = struct.Struct("<IIIHBB")          # t0, t1, mask, n, memory mode, flags (1 card, 2 rec, 4 arena free)
N = 80
STEP = {0: "idle", 1: "scanning arena", 2: "scanning gap", 3: "image compare", 4: "writing log"}
IMG = {0: "not run", 1: "compared", 2: "a:\\NOVAG80.BIN not opened", 3: "file shorter than the image"}


def blocks(mask):
    out = ["%X" % b for b in range(16) if mask >> b & 1]
    if mask >> 16 & 1:
        out.append("gap")
    if mask >> 17 & 1:
        out.append("pb1tail")          # 0xcec400..0xd1fff8, the G80 language arena (keep NOVA on English while probing)
    return ",".join(out) if out else "-"


def main():
    raw = open(sys.argv[1], "rb").read()
    h = HDR.unpack_from(raw, 0)
    magic, n, idx, esz, ilen, idiff, ifirst, ilm, ist, samples, writes, step, boot, tlast, ever_in, ever_out = h
    if magic != 0x3250504B or esz != ENT.size:
        raise SystemExit("not a KPP2 file (magic %08x esz %d)" % (magic, esz))
    print("start #%d; last step %s at %d ms" % (boot, STEP.get(step, step), tlast))
    print("image: %s, %d bytes, %d bytes differ, first at 0x%x, loadmark at 0x%x" % (IMG.get(ist, ist), ilen, idiff, ifirst, ilm))
    if ist == 1:
        ok = idiff == 0 or (idiff <= 4 and ilm <= ifirst < ilm + 4)
        print("  -> %s" % ("RAM image = card file (only the loadmark differs): option 1 can copy NOVA from RAM" if ok
                            else "RAM image differs from the card file: option 1 cannot copy NOVA from RAM as is"))
    print("samples %d, file writes %d" % (samples, writes))
    print("changed ever, card in : %s" % blocks(ever_in))
    print("changed ever, card out: %s" % blocks(ever_out))
    free = [b for b in range(16) if not (ever_out >> b & 1)]
    runs, cur = [], []
    for b in free:
        if cur and b != cur[-1] + 1:
            runs.append(cur); cur = []
        cur.append(b)
    if cur:
        runs.append(cur)
    print("arena blocks never changed with card out: %s" % (", ".join("0x%08x..0x%08x (%d MiB)" % (0x0c000000 + r[0] * 0x100000, 0x0c000000 + (r[-1] + 1) * 0x100000, len(r)) for r in runs) or "none"))
    print("\n   t0 ms     t1 ms   n  mm  card rec afree  changed blocks")
    order = range(idx - n, idx) if n < N else range(idx, idx + N)
    for i in order:
        t0, t1, mask, cnt, mm, fl = ENT.unpack_from(raw, HDR.size + (i % N) * ENT.size)
        print("%8d %9d %4d %3x  %s    %s   %s    %s" % (t0, t1, cnt, mm, "in " if fl & 1 else "OUT", "R" if fl & 2 else "-",
                                                     "y" if fl & 4 else "-", blocks(mask)))


if __name__ == "__main__":
    main()
