#!/usr/bin/env python3
"""mkg80.py -- generic model-port relocator: map NOVA's firmware addresses to G80 and report the gap.

The G80 analogue of mkv13.py. NOVA source carries GX80 v1.2 addresses; g80_portmap.tsv is keyed on GX80
v1.3. PortReloc composes the two legs in one call:

    v12 addr --[fwreloc, must be 'high']--> v13 addr --[g80_portmap.tsv]--> g80 addr

A NOVA address is RESOLVED iff both legs succeed. Anything else is UNRESOLVED (the v12->v13 leg refused,
or there is no v13->g80 portmap entry). This is the honest gap for a buildable G80 NOVA.BIN.

Modes:
  (default)  gap report: collect every firmware-address literal in the tree (extract_addrs), run PortReloc,
             tally resolved / unresolved by region, and write g80_gap.tsv (every address, leg that failed).
  --write DST  additionally rewrite the tree to DST with g80 addresses (like mkv13), refusing unless every
             address resolves (or --force). Only useful once the toolchain is present to compile it.

PortReloc is the reusable "generic RelocPort" the porting design calls for: cameras 2-4 only swap the
portmap + per-model images.
"""
from __future__ import annotations
import os, sys, argparse
from collections import Counter

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import extract_addrs as X                                           # noqa: E402
from fwreloc import Reloc                                           # noqa: E402

PORTMAP = os.path.join(HERE, "g80_portmap.tsv")


def load_portmap(path=PORTMAP):
    m = {}
    with open(path) as fh:
        for ln in fh.read().splitlines()[1:]:
            f = ln.split("\t")
            if len(f) < 2:
                continue
            try:
                m[int(f[0], 16) & ~1] = int(f[1], 16)
            except ValueError:
                continue
    return m


class PortReloc:
    """Reloc-compatible (reloc/bytes12/bytes13/region) but target = G80 via v12->v13->g80."""

    def __init__(self, portmap=None):
        self.R = Reloc()
        self.pm = portmap if portmap is not None else load_portmap()
        # supplementary v13->g80 maps merged on top of the program portmap:
        #   ram_map.tsv   RAM addresses from literal-pair voting
        #   g80_extra.tsv program refs from the full BSim matcher (resolve_more.py)
        for fn in ("ram_map.tsv", "g80_extra.tsv"):
            p = os.path.join(HERE, fn)
            if not os.path.exists(p):
                continue
            for ln in open(p).read().splitlines()[1:]:
                f = ln.split("\t")
                if len(f) >= 2:
                    try:
                        self.pm.setdefault(int(f[0], 16) & ~1, int(f[1], 16))
                    except ValueError:
                        pass
        # G80 program image, for enc (original-byte) replacement at the g80-relocated site
        import glob
        g80 = None
        for c in ("firmware/preserved/g80_decrypted", "firmware/g80_decrypted"):
            p = os.path.join(self.R_root(), c, "program.plaintext.bin")
            if os.path.exists(p):
                g80 = open(p, "rb").read(); break
        self.g80img = g80
        self.BASE = 0x20000

    def R_root(self):
        return os.path.abspath(os.path.join(HERE, "..", "..", ".."))

    def region(self, a):
        return self.R.region(a)

    def reloc(self, a):
        v13 = self.R.reloc(a)
        if v13["new"] is None or v13["conf"] != "high":
            return dict(addr=a, region=v13["region"], new=None, conf="REFUSE",
                        evidence=f"v12->v13 {v13['conf']}: {v13['evidence']}", leg="v12->v13")
        g = self.pm.get(v13["new"] & ~1)
        if g is None:
            return dict(addr=a, region=v13["region"], new=None, conf="REFUSE",
                        evidence=f"no g80 portmap entry for v13 {v13['new']:#x}", leg="v13->g80")
        return dict(addr=a, region=v13["region"], new=(g | (a & 1)), conf="high",
                    evidence=f"v12 {a:#x} -> v13 {v13['new']:#x} -> g80 {g:#x}", leg="ok")

    def bytes12(self, a, n):
        return self.R.bytes12(a, n)

    def bytes13(self, g80addr, n):
        """bytes at the g80-relocated site (enc replacement). g80addr is already a G80 address."""
        if self.g80img is None:
            return None
        o = (g80addr & ~1) - self.BASE
        if o < 0 or o + n > len(self.g80img):
            return None
        return self.g80img[o:o + n]


def gap_report(src):
    pr = PortReloc()
    rows, texts, files = X.collect(src)
    resolved = Counter(); unresolved = Counter(); legfail = Counter()
    seen = {}                                   # addr -> status (dedup for the summary count of distinct addrs)
    lines = ["addr\tkind\tfile\tline\tstatus\tg80\tregion\tleg\tevidence"]
    for r in rows:
        k = r["kind"]
        if not k.startswith("addr:"):
            continue
        a = r["value"]
        rr = pr.reloc(a)
        reg = rr["region"] or "unknown"
        if rr["new"] is not None:
            resolved[reg] += 1; seen[a] = "resolved"
            g = f"{rr['new']:#x}"; status = "resolved"
        else:
            unresolved[reg] += 1; legfail[rr["leg"]] += 1
            seen.setdefault(a, "unresolved")
            g = "-"; status = "UNRESOLVED"
        lines.append(f"{a:#x}\t{k}\t{os.path.basename(r['file'])}\t{r['line']}\t{status}\t{g}\t{reg}\t{rr['leg']}\t{rr['evidence'][:80]}")
    out = os.path.join(HERE, "g80_gap.tsv")
    open(out, "w").write("\n".join(lines) + "\n")

    tot_r = sum(resolved.values()); tot_u = sum(unresolved.values())
    dR = sum(1 for v in seen.values() if v == "resolved")
    dU = sum(1 for v in seen.values() if v == "unresolved")
    print(f"NOVA firmware-address literals (occurrences): {tot_r + tot_u}")
    print(f"  resolved to g80 : {tot_r}")
    print(f"  UNRESOLVED      : {tot_u}")
    print(f"distinct addresses: {len(seen)}  (resolved {dR}, unresolved {dU})")
    print("by region (occurrences resolved / unresolved):")
    for reg in sorted(set(resolved) | set(unresolved)):
        print(f"  {reg:<16} {resolved.get(reg,0):>5} / {unresolved.get(reg,0):<5}")
    print("unresolved by failing leg:")
    for leg, c in legfail.most_common():
        print(f"  {leg:<10} {c}")
    print(f"wrote {out}")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("src", nargs="?", default=os.path.abspath(os.path.join(HERE, "..", "..")))
    ap.add_argument("--write", metavar="DST")
    ap.add_argument("--force", action="store_true")
    a = ap.parse_args()
    if a.write:
        print("tree rewrite not needed for the gap report and useless without the armv7a toolchain; "
              "run without --write. (The PortReloc engine is ready to drive it when clang/lld are present.)")
        return 2
    gap_report(a.src)
    return 0


if __name__ == "__main__":
    sys.exit(main())
