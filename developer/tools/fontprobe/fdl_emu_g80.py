"""G80 1.6 variant (addresses verified 22 Dec: outlines + widths identical to the GX80 run). Run the firmware's own DigiType (DynaComware) engine under unicorn and capture the OpenVG path data.
Ground truth for fdl_decode.py. PC only."""
import os, sys, struct, site
sys.path.append(site.getusersitepackages())
from unicorn import *
from unicorn.arm_const import *
R = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'firmware', 'preserved') + '/'
PB1 = open(R + 'g80_decrypted/postboot1.plaintext.bin', 'rb').read()
PROG = open(R + 'g80_decrypted/program.plaintext.bin', 'rb').read()
DT_INIT, DT_CREATE, DT_STYLE, DT_PATH, DT_MEASURE = 0x92e899, 0x92a54b, 0x928d89, 0x92dc71, 0x92b011
VG_CREATE, VG_APPEND = 0x93bcbc, 0x93bd90
FONT = 0x08000000; WORK = 0x09000000; STK = 0x0a000000; SCR = 0x0b000000; RET = 0xfff00000

class Engine:
    def __init__(self, fonts, trace=False):
        """fonts: list of bytes blobs (FDL fonts). font 0 is the base font."""
        mu = self.mu = Uc(UC_ARCH_ARM, UC_MODE_THUMB); mu.ctl_set_cpu_model(UC_CPU_ARM_CORTEX_A15)
        mu.reg_write(UC_ARM_REG_C1_C0_2, mu.reg_read(UC_ARM_REG_C1_C0_2) | (0xf << 20)); mu.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
        mu.mem_map(0, 0x6000000); mu.mem_write(0x20000, PROG); mu.mem_write(0x920000, PB1)
        mu.mem_map(FONT, 0x800000); mu.mem_map(WORK, 0x400000); mu.mem_map(STK, 0x100000); mu.mem_map(SCR, 0x100000); mu.mem_map(RET, 0x1000)
        self.calls = []; self.segs = []; self.npath = 0; self.ext = {}
        a = FONT; lst = b''
        for f in fonts:
            mu.mem_write(a, f); lst += struct.pack('<II', a, len(f)); a = (a + len(f) + 0xfff) & ~0xfff
        self.list = SCR; mu.mem_write(SCR, lst)
        for a in (VG_CREATE, VG_APPEND, 0x93bdc2, 0x93bd68): mu.hook_add(UC_HOOK_BLOCK, self._ext, begin=a, end=a)   # OpenVG wrappers
        mu.hook_add(UC_HOOK_BLOCK, self._ext, begin=0x967324, end=0x969324)      # OpenVG
        self.brk = WORK; self.sz = {}
        mu.hook_add(UC_HOOK_CODE, self._malloc, begin=0x9580b8, end=0x9580b8)
        mu.hook_add(UC_HOOK_CODE, self._realloc, begin=0x9580f4, end=0x9580f4)
        mu.hook_add(UC_HOOK_CODE, lambda m, a, s, u: self._ret(0), begin=0x958130, end=0x958130)
        if trace: mu.hook_add(UC_HOOK_BLOCK, self._blk)
        # engine configuration globals (.data), values read from a live G80 RAM dump (same addresses on both models)
        g = [0x4020400, 0, 1, 0x39000, 1, 0, 0, 0, 0, 0, 0x7e0020, 0x6ff0600, 0x97f0900, 0xe7f0e00, 0x25cc25cc, 0xe07fe000,
             0xe08fe080, 0xefffef00, 0xf3fff200, 0xfdfffb50, 0xfefefe70, 0xff9fff61, 0, 1, 0x15e0, 0, 1, 0xbb8, 0x3e8, 0x80, 0, 0, 0, 10, 0, 0, 0, 0x190, 0, 0]
        mu.mem_write(0x3c029f0, struct.pack('<40I', *g))
        self.eng = self.call(DT_INIT, 0, 0)
        assert self.eng, 'DT init failed'
        self.calls = []
        self.h = self.call(DT_CREATE, self.eng, self.list, 1, self.list + 8 if len(fonts) > 1 else 0, 0)
        assert self.h, 'font create failed'
    def _ret(self, v=0):
        mu = self.mu; mu.reg_write(UC_ARM_REG_R0, v); lr = mu.reg_read(UC_ARM_REG_LR); mu.reg_write(UC_ARM_REG_PC, lr)
    def _ext(self, mu, addr, size, ud):
        if addr == VG_APPEND: return self._vg_append(mu, addr, size, ud)
        a = [mu.reg_read(UC_ARM_REG_R0 + i) for i in range(4)]
        self.calls.append((addr, a, mu.reg_read(UC_ARM_REG_LR)))
        if addr == VG_CREATE: self.npath += 1; return self._ret(0x5000 + self.npath)
        self._ret(0)
    def _vg_append(self, mu, addr, size, ud):
        n = mu.reg_read(UC_ARM_REG_R1); s = bytes(mu.mem_read(mu.reg_read(UC_ARM_REG_R2), n))
        nc = sum({0: 0, 2: 2, 4: 2, 6: 1, 8: 1, 10: 4, 12: 6, 14: 2, 16: 4}.get(c & 0x1e, 0) for c in s)
        co = struct.unpack('<%df' % nc, bytes(mu.mem_read(mu.reg_read(UC_ARM_REG_R3), 4 * nc)))
        self.segs.append((mu.reg_read(UC_ARM_REG_R0), s, co)); self._ret(0)
    def _alloc(self, n):
        p = self.brk; self.brk = (p + n + 15) & ~7; self.sz[p] = n
        assert self.brk < WORK + 0x400000, 'out of work memory'
        return p
    def _malloc(self, mu, addr, size, ud): self._ret(self._alloc(mu.reg_read(UC_ARM_REG_R0)))
    def _realloc(self, mu, addr, size, ud):
        old, n = mu.reg_read(UC_ARM_REG_R0), mu.reg_read(UC_ARM_REG_R1); p = self._alloc(n)
        if old: mu.mem_write(p, bytes(mu.mem_read(old, min(n, self.sz.get(old, 0)))))
        self._ret(p)
    def _blk(self, mu, addr, size, ud):
        if not (0x924000 <= addr < 0x95c000): self.ext[addr] = self.ext.get(addr, 0) + 1
    def call(self, fn, *args):
        mu = self.mu; sp = STK + 0xf0000
        for i, a in enumerate(args[4:]): mu.mem_write(sp + 4 * i, struct.pack('<I', a & 0xffffffff))
        for i, a in enumerate(args[:4]): mu.reg_write(UC_ARM_REG_R0 + i, a & 0xffffffff)
        mu.reg_write(UC_ARM_REG_SP, sp); mu.reg_write(UC_ARM_REG_LR, RET | 1)
        mu.emu_start(fn, RET, count=200000000)
        return mu.reg_read(UC_ARM_REG_R0)
    def style(self, k, v): return self.call(DT_STYLE, self.h, k, v)
    def path(self, text):
        codes = SCR + 0x2000; out = SCR + 0x3000
        self.mu.mem_write(codes, b''.join(struct.pack('<H', ord(c)) for c in text) + b'\0\0')
        self.mu.mem_write(out, struct.pack('<I', 0x1234)); self.segs = []
        r = self.call(DT_PATH, self.h, codes, len(text), out, 0)
        return r, self.segs
    def measure(self, text):
        codes = SCR + 0x2000; out = SCR + 0x4000; buf = SCR + 0x5000
        self.mu.mem_write(codes, b''.join(struct.pack('<H', ord(c)) for c in text) + b'\0\0')
        r = self.call(DT_MEASURE, self.h, codes, len(text), out, 0, buf)
        return r, struct.unpack('<4i', bytes(self.mu.mem_read(out, 16)))

STYLE_DEFAULTS = struct.unpack_from('<6i', PB1, 0xaf7668 - 0x920000)      # the firmware's own table (0xafd124): styles 0..5

def open_engine(fonts, size=100):
    """engine set up the way the firmware's text path builder (0x95d144) does it"""
    e = Engine(fonts)
    for k, v in enumerate(STYLE_DEFAULTS): e.style(k, v)
    for k, v in ((0x32, 0), (0x3c, 0), (1, size), (2, size), (0x2f, 0), (0x2a, 0x200e), (0x14, 0)): e.style(k, v)
    return e

SEG_N = {0: 0, 2: 2, 4: 2, 10: 4, 12: 6}
def contours(segs):
    """captured vgAppendPathData calls -> list of contours, each [('M'|'L'|'Q'|'C', x, y, ...)], font units (1000/em, y up)"""
    out = []
    for _, s, co in segs:
        i = 0
        for c in s:
            c &= 0x1e; n = SEG_N[c]; p = co[i:i + n]; i += n
            if c == 2: out.append([('M',) + p])
            elif c == 0: pass
            else: out[-1].append(({4: 'L', 10: 'Q', 12: 'C'}[c],) + p)
    return out

if __name__ == '__main__':
    e = open_engine([PB1[0x17a600:0x17a600 + 0x59a7b]])
    print(e.measure('A')); print(contours(e.path('A')[1]))
