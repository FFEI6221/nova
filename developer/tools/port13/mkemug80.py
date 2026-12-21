#!/usr/bin/env python3
"""mkemug80.py TREE WORK [--dumps DIR] -- prepare emulator inputs for the G80 (firmware 1.6) and point TREE/emu.py at them.

The G80 analogue of mkemu13.py. TREE is a G80 source tree written by `mkg80.py --write` (its emu.py and test/ already
carry G80 addresses); WORK is a scratch directory for the generated inputs. The GX80 emu.py in developer/ is never touched:
every edit here lands in TREE only.

What it does:
  1. program image: the loader v6 program (what a NOVA G80 runs), decrypted from the signed loader6 UPD with the built-in
     MC361 key -> WORK/img/program.plaintext.bin (cached). Falls back to the stock G80 program with a warning.
  2. postboot1/postboot2/osdover: the stock G80 1.6 images (firmware/preserved/g80_decrypted).
  3. live RAM: the G80 captures in --dumps (default firmware/preserved/g80emu_dumps/), loaded at their true G80 bases.
     These are camera-specific memory and are NOT in the repository; without them it stops and prints the read-only
     capture commands (installer/project/g80_ram_dump.py, service USB, nothing written to the camera).
  4. the GX80 layout constants mkg80 does not map: payload load address 0x800000 -> 0x822000, program end 0x7dd2dc ->
     0x82160c, postboot1 length 0x3d0324 -> 0x3cc398 (same rule on both models: content end of the image).
  5. card files the tests read: NOVALUTS/THEME2UI/THEMEDCW/NOVALANG from firmware/upstream_release into TREE/out/; the
     V-Log tables (measured on a GX80, not available for G80) as a synthetic identity table -> the V-Log LUT checks
     are not meaningful on G80.
  6. hook-site report: every emu.py address mkg80 mapped into G80 code is compared with its GX80 v1.2 twin. The same
     map rewrites NOVA and the emulator hooks, so a wrong mapping would pass silently; this report is the guard.

Writes WORK/{img/, dumps/, tmp/, emug80_adjust.txt, emug80_hooks.tsv}; rewrites paths in TREE/emu.py.
usage: python tools/port13/mkemug80.py out/g80emu/tree out/g80emu/work
"""
import os, sys, struct, argparse, shutil

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.abspath(os.path.join(HERE, '..', '..', '..'))
FW = os.path.join(REPO, 'firmware')
PRES = os.path.join(FW, 'preserved')
G80D = os.path.join(PRES, 'g80_decrypted')

# G80 memory the emulator reads (true G80 bases; GX80 equivalents: live_data_1d00000 / live_heap_2100000 / live_3a00000).
# Ranges cover every RAM address emu.py and test/boot use after mkg80 (data 0x1d20000..0x20bc6ac, heap ..0x32c3f18,
# 0x3a00000.. MEMMODE 0x3c5b178, GUI palette 0x3dec718). The OSD buffers (0x564ed00..) are written by the emulator itself.
DUMPS = [(0x1d00000, 0x2100000, 'g80_live_1d00000.bin'),
         (0x2100000, 0x3400000, 'g80_live_2100000.bin'),
         (0x3a00000, 0x3e00000, 'g80_live_3a00000.bin')]
PROG_END_GX80, PROG_END_G80 = 0x7dd2dc, 0x82160c
PB1_LEN_GX80, PB1_LEN_G80 = 0x3d0324, 0x3cc398
PAYLOAD_GX80, PAYLOAD_G80 = 0x800000, 0x822000


def capture_help(ddir):
    lines = ['G80 live RAM captures missing in %s.' % ddir,
             'Read-only capture over the service USB interface (dial P, drive Single, as for the earlier live reads).',
             'Nothing is written to the camera; an unmapped block can stall reads -> power-cycle, no harm.',
             'Caveat: memory read in service mode may differ from a camera in live view (heap / GUI objects).']
    for lo, hi, name in DUMPS:
        lines.append('  python -I installer/project/g80_ram_dump.py --dump %#x %#x %s' % (lo, hi, os.path.join(ddir, name)))
    return '\n'.join(lines)


def program_image(work, log):
    out = os.path.join(work, 'img', 'program.plaintext.bin')
    if os.path.exists(out):
        log('program: cached %s' % out); return out
    upd = os.path.join(PRES, 'g80_v16_loader6_v161_signed.bin')
    if os.path.exists(upd):
        sys.path.insert(0, os.path.join(REPO, 'installer')); sys.path.insert(0, HERE)
        from gx80inst import _modelkeys
        import fwdecrypt
        tmp = os.path.join(work, 'img', 'ldr6')
        fwdecrypt.decrypt_workspace(upd, tmp, _modelkeys.BUILTIN_KEYS[b'MC361'].hex(), verbose=False)
        p = os.path.join(tmp, 'program.plaintext.bin')
        if os.path.exists(p):
            shutil.copy(p, out); shutil.rmtree(tmp)
            stock = open(os.path.join(G80D, 'program.plaintext.bin'), 'rb').read(); ld = open(out, 'rb').read()
            diff = [i for i in range(0, min(len(stock), len(ld)), 4) if stock[i:i + 4] != ld[i:i + 4]]
            log('program: loader v6 image from %s (%d words differ from stock, first %s)' % (
                os.path.basename(upd), len(diff), ', '.join('%#x' % (0x20000 + i) for i in diff[:6])))
            return out
    log('WARN program: loader6 UPD not decrypted, using the stock G80 program (no SD loader hook)')
    return os.path.join(G80D, 'program.plaintext.bin')


def synth_mem22(work, log):
    """the GX80 gx80_mem_22m dump (0..0x1600000) for the S9/menu tests: settings + EEPROM mirror (0x40000..) and the
    postboot2/5 code as loaded (0xd20000..). G80: g80_ram.bin (base 0x20000) + g80_postboot_ram.bin (base 0x920000)."""
    out = os.path.join(work, 'dumps', 'g80_mem_22m.bin')
    if os.path.exists(out): return out
    m = bytearray(0x1600000)
    for name, base in (('g80_ram.bin', 0x20000), ('g80_postboot_ram.bin', 0x920000)):
        p = os.path.join(PRES, name)
        if os.path.exists(p):
            b = open(p, 'rb').read()[:0x1600000 - base]; m[base:base + len(b)] = b
            log('g80_mem_22m: %s at %#x (%#x bytes)' % (name, base, len(b)))
    open(out, 'wb').write(m); return out


def synth_gx3(work, log):
    """identity V-Log tables in the GX3 card format (16-byte header + 9^3 RGB triplets of 0..63): the real ones were
    measured on a GX80"""
    d = os.path.join(work, 'tmp', 'dayVLOG', 'out'); os.makedirs(d, exist_ok=True)
    tab = bytes(c * 63 // 8 for b in range(9) for g in range(9) for r in range(9) for c in (r, g, b))
    for n in ('VLOGL_LIFT.GX3', 'VLOGL_VGO.GX3'):
        open(os.path.join(d, n), 'wb').write(b'GX3L\x01\x00G80SYNTH\0\0' + tab)
    log('V-Log tables: synthetic identity (GX80-measured tables do not exist for G80: V-Log LUT checks not meaningful)')
    return d


def hook_report(tree, work, log):
    """emu.py addresses mapped into code (program 0x20000.., postboot1 0x920000..): G80 bytes vs the GX80 v1.2 twin"""
    v12 = os.path.join(PRES, 'decrypted_v12')
    img = {'gx': [(0x20000, open(os.path.join(v12, 'program.plaintext.bin'), 'rb').read()),
                  (0x920000, open(os.path.join(v12, 'postboot1.plaintext.bin'), 'rb').read())],
           'g8': [(0x20000, open(os.path.join(G80D, 'program.plaintext.bin'), 'rb').read()),
                  (0x920000, open(os.path.join(G80D, 'postboot1.plaintext.bin'), 'rb').read())]}
    def rd(k, a, n=4):
        for base, b in img[k]:
            if base <= a < base + len(b) - n: return b[a - base:a - base + n]
        return None
    rows = []; same = near = differ = 0
    for ln in open(os.path.join(tree, 'G80_REWRITE.tsv'), encoding='utf-8').read().splitlines()[1:]:
        f = ln.split('\t')
        if len(f) < 5 or f[0] != 'emu.py' or f[4] not in ('addr:call', 'addr:hook', 'addr:patch'): continue
        try: a12, a80 = int(f[2], 16) & ~1, int(f[3], 16) & ~1
        except ValueError: continue
        x, y = rd('gx', a12, 8), rd('g8', a80, 8)
        if x is None or y is None: continue
        hw = lambda b: [struct.unpack_from('<H', b, i)[0] for i in range(0, 8, 2)]
        if x == y: v = 'same'; same += 1
        elif hw(x)[0] == hw(y)[0] or sum(p == q for p, q in zip(hw(x), hw(y))) >= 2: v = 'near'; near += 1   # same prologue; a bl / literal offset differs
        else: v = 'DIFFER'; differ += 1
        rows.append(('emu.py', f[1], f[4], '%#x' % a12, '%#x' % a80, x.hex(), y.hex(), v))
    # the literals mkg80 could not map stay GX80 values in the tree: a test that depends on one is not a G80 result
    os.environ.setdefault('GX80_ROOT', PRES); sys.path.insert(0, HERE)
    import extract_addrs as X, mkg80
    pr = mkg80.PortReloc(); un = 0
    for r in X.collect(os.path.abspath(os.path.join(HERE, '..', '..')))[0]:
        if not (r['file'] == 'emu.py' or r['file'].replace('\\', '/').startswith('test/boot/')) or not r['kind'].startswith('addr:'): continue
        rr = pr.reloc(r['value'])
        if rr['new'] is None or rr['conf'] != 'high':
            rows.append((r['file'].replace('\\', '/'), str(r['line']), r['kind'], '%#x' % r['value'], '-', '', '', 'UNMAPPED')); un += 1
    order = {'DIFFER': 0, 'UNMAPPED': 1}
    rows = sorted(set(rows), key=lambda r: (order.get(r[7], 2), r[0], int(r[1] or 0)))
    with open(os.path.join(work, 'emug80_hooks.tsv'), 'w', encoding='utf-8', newline='') as fh:
        fh.write('file\tline\tkind\tgx80_v12\tg80\tgx80_bytes\tg80_bytes\tverdict\n')
        for r in rows: fh.write('\t'.join(r) + '\n')
    log('hook sites (emu.py call/hook/patch addresses in code): %d same, %d near, %d DIFFER; %d emu.py/test/boot literals'
        ' UNMAPPED (still GX80 values) -> emug80_hooks.tsv' % (same, near, differ, un))
    return differ


# S2 (UI/camera working struct) fields with a known G80 twin: src/gx80_state.h #ifdef NOVA_G80 (ST_S2_REC, _REC_BST, _SDBUSY)
G80_S2_OFF = {0x3d1: 0x449, 0x8f7: 0x973, 0x474: 0x4ec}


def struct_offsets(tree, log):
    """mkg80 maps settings-struct field offsets (S + 0xNNN) only in src/; the emulator files write the same fields with
    GX80 offsets (e.g. the recording flag S2 + 0x3d1, which NOVA on G80 reads at S2 + 0x449), so a test would set a field
    NOVA never reads. Map S_ / S2 offsets in emu.py and test/boot/ the same way; offsets without a G80 twin are reported."""
    import re
    sys.path.insert(0, HERE); os.environ.setdefault('GX80_ROOT', PRES)
    import mkg80
    pat = re.compile(r"((?:\bS_|0x0?1f8af28u?)\s*\+\s*)0x([0-9a-f]+)\b|(\bS2\s*\+\s*)0x([0-9a-f]+)\b")
    paths = [os.path.join(tree, 'emu.py')] + [os.path.join(tree, 'test', 'boot', f) for f in sorted(os.listdir(os.path.join(tree, 'test', 'boot'))) if f.endswith('.py')]
    n = 0; miss = set()
    for p in paths:
        t = open(p, encoding='utf-8').read()
        def rep(mo):
            nonlocal n
            if mo.group(1):
                o = int(mo.group(2), 16); m = mkg80.G80_S_OFF.get(o); pre = mo.group(1); tag = 'S'
            else:
                o = int(mo.group(4), 16); m = G80_S2_OFF.get(o); pre = mo.group(3); tag = 'S2'
            if m is None: miss.add((os.path.basename(p), tag, o)); return mo.group(0)
            n += 1; return '%s%#x' % (pre, m)
        t2 = pat.sub(rep, t)
        if t2 != t: open(p, 'w', encoding='utf-8', newline='').write(t2)
    log('struct offsets: %d S_/S2 field offsets mapped to G80 in emu.py + test/boot' % n)
    for f, tag, o in sorted(miss):
        log('UNMAPPED %s offset %s+%#x in %s (still the GX80 field: a test using it is not a G80 result)' % (tag, tag, o, f))


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('tree'); ap.add_argument('work')
    ap.add_argument('--dumps', default=os.path.join(PRES, 'g80emu_dumps'))
    a = ap.parse_args()
    tree, work, ddir = (os.path.abspath(x) for x in (a.tree, a.work, a.dumps))
    if not os.path.exists(os.path.join(tree, 'G80_REWRITE.tsv')):
        sys.exit('%s is not a mkg80 --write tree (no G80_REWRITE.tsv)' % tree)
    for d in ('img', 'dumps', 'tmp'): os.makedirs(os.path.join(work, d), exist_ok=True)
    logf = open(os.path.join(work, 'emug80_adjust.txt'), 'w', encoding='utf-8')
    def log(s): print(s); logf.write(s + '\n')

    missing = [n for lo, hi, n in DUMPS if not os.path.exists(os.path.join(ddir, n))]
    prog = program_image(work, log)
    mem22 = synth_mem22(work, log)
    gx3 = synth_gx3(work, log)
    for n in ('NOVALUTS.BIN', 'THEME2UI.BIN', 'THEMEDCW.BIN', 'NOVALANG.BIN'):
        os.makedirs(os.path.join(tree, 'out'), exist_ok=True)
        shutil.copy(os.path.join(FW, 'upstream_release', n), os.path.join(tree, 'out', n))
    log('card overlays: NOVALUTS/THEME2UI/THEMEDCW/NOVALANG from firmware/upstream_release -> TREE/out/')
    differ = hook_report(tree, work, log)

    e = open(os.path.join(tree, 'emu.py'), encoding='utf-8').read()
    dl = ', '.join('(%#x, %r)' % (lo, n) for lo, hi, n in DUMPS)
    rep = [("G + '/decrypted_v12loader/program.plaintext.bin'", repr(prog)),
           ("open(G + '/decrypted_v12/postboot1.plaintext.bin', 'rb').read()[:%#x]" % PB1_LEN_GX80,
            "open(%r, 'rb').read()[:%#x]" % (os.path.join(G80D, 'postboot1.plaintext.bin'), PB1_LEN_G80)),
           ("G + '/decrypted_v12/postboot2.plaintext.bin'", repr(os.path.join(G80D, 'postboot2.plaintext.bin'))),
           ("G + '/decrypted_v12/osdover.plaintext.bin'", repr(os.path.join(G80D, 'osdover.plaintext.bin'))),
           ("G + '/dumps/gx80_mem_22m.bin'", repr(mem22)),
           ("G + '/tmp/dayVLOG/out/", repr(gx3 + '/')[:-1] + "' + '"),
           ("LOADADDR = %#x if PAYLOAD else BASE" % PAYLOAD_GX80, "LOADADDR = %#x if PAYLOAD else BASE   # G80: payload linked at 0x822000 (mkemug80)" % PAYLOAD_G80),
           ('%#x' % PROG_END_GX80, '%#x' % PROG_END_G80),
           # the GX80 workspace search walks up from developer/; on Windows it never ends at a drive root
           ("while not os.path.isdir(G + '/decrypted_v12') and len(os.path.abspath(G)) > 1: G += '/..'", 'G = %r   # G80: firmware workspace (mkemug80)' % PRES)]
    # the dump list: mkg80 moved its first base like a RAM address (0x1d00000 -> 0x1d20000); G80 loads its own captures
    i = e.find("for base, f in [("); j = e.find("]:", i)
    if i < 0 or j < 0: sys.exit('emu.py: dump list not found')
    e = e[:i] + 'for base, f in [%s]:' % dl + e[j + 2:]
    log('emu.py: dump list -> %s' % dl)
    rep.append(("open(G + '/dumps/' + f, 'rb')", "open(%r + f, 'rb')" % (ddir + '/')))
    # G80 firmware code calls into postboot2 at start-up and after a restart (e.g. 0x1bfeea bl 0xd27958); the GX80 emulator
    # loads 0xd20000.. only for the S9 menu tests. Load postboot2..5 as captured live (g80_postboot_ram.bin, base 0x920000).
    pbr = os.path.join(PRES, 'g80_postboot_ram.bin')
    if os.path.exists(pbr):
        rep.append(("mu.mem_write(0x920000, PB1)\nmu.mem_write(%#x" % PROG_END_G80,   # after the program-end rewrite above
                    "mu.mem_write(0x920000, PB1)\nmu.mem_write(0x920000 + len(PB1), b'\\xff' * (0x400000 - len(PB1)))   # G80: the postboot1 window's 0xFF tail, copied by the loader (i18n.c's language arena)\n"
                    "mu.mem_write(0xd20000, open(%r, 'rb').read()[0xd20000 - 0x920000:])   # G80: postboot2..5 as loaded (mkemug80)\nmu.mem_write(%#x" % (pbr, PROG_END_G80)))
    else:
        log('WARN no g80_postboot_ram.bin: postboot2..5 not loaded (G80 code calling into 0xd20000.. will crash)')
    # a real card NOVA starts from always holds the loader. Without it the G80 card keeper takes the emulated card for one
    # without NOVA and opens its "Copy NOVA to this card?" question at start-up: the menu stays open and every NOVA.CFG
    # save waits for it (scenario D). No NOVAG80.BIN: the keeper then leaves the card alone (KC_OTHER).
    card = "for f in ('THEME2UI.BIN', 'THEMEDCW.BIN'): files['a:\\\\' + f] = open(HERE + '/out/' + f, 'rb').read()"
    rep.append((card, card + "\nif os.path.exists(HERE + '/out/test/GX80LDR_nova.BIN'): files['a:\\\\GX80LDR.BIN'] = open(HERE + '/out/test/GX80LDR_nova.BIN', 'rb').read()   # G80: the loader on the card (mkemug80)"))
    for old, new in rep:
        c = e.count(old); e = e.replace(old, new); log('emu.py: %dx %s -> %s' % (c, old, new))
        if c == 0: log('WARN emu.py: pattern not found: %s' % old)
    open(os.path.join(tree, 'emu.py'), 'w', encoding='utf-8', newline='').write(e)
    struct_offsets(tree, log)
    left = sorted(set(l.strip() for l in e.splitlines() if "G + '/" in l))
    for l in left: log("GX80 workspace path left (tests that need it fail on G80): " + l[:150])
    logf.close()
    if missing:
        print('\n' + capture_help(ddir)); sys.exit(3)
    print('\nready: cd %s && NOVA_PAYLOAD=1 python test/boot/emu_boot.py' % tree)
    if differ: print('NOTE %d hook sites differ from their GX80 twin: read emug80_hooks.tsv before trusting a PASS' % differ)


if __name__ == '__main__':
    main()
