/* natfont.c — G80 1.6: NOVA's text in the camera's own font, through a glyph cache (on by default since 22 Dec 2026).
 * Included by gfx.c (text16 asks nf_text16 first; -1 = not cached yet: gfx.c draws F_SM, the one Barlow size the G80 build
 * still carries, see gen/mkassets_g80.py). See docs/NATIVE-FONTS.md.
 * Pre-stored as soon as the engine is measured (nf_warm): ASCII in F_SM (start-up chip), what the live-view HUD can show
 * for the first time while recording, when no letter is fetched (EV/ISO numerals, tag words, names in F_MD), and ASCII in
 * F_ROW / F_LG (a menu page's first open). Everything else on demand.
 *
 * Glyphs come from the firmware's own DigiType engine (mode-1 handle [0x3c052ec], the one its text path builder uses):
 * one job in the camera's UI task (p_ui_call) takes the firmware's font lock, points the vgAppendPathData wrapper
 * (0x93bd90) at nf_hook, asks for the outline of each requested letter (text->path 0x92dc70, path argument 0 = the
 * engine's own scratch path, so nothing is created), puts the word back and releases the lock. The hook takes only the
 * engine's own calls (caller 0x928000..0x92e400) and flattens the outline into edges; the job rasterises them (8 sub-rows,
 * exact horizontal coverage, non-zero) into the same 4-bit RLE records gfx.c draws for its own fonts, so drawing a cached
 * letter costs what a built-in one costs. Only letters the main UI font maps are asked for (its character map, read in
 * RAM), so the engine never reaches for the language font slot.
 * Japanese, Chinese, Korean (22 Dec): with the camera set to one of them, its language font sits in the 1 MB buffer 0x520ed00
 * (cache byte 0x530ecff: 1 Japanese, 2 Simplified, 3 Traditional Chinese, 4 Korean). font_load creates the firmware's handles
 * with that font as fallback, so letters the main font lacks are asked of the same handle. Should it give no outline, the job
 * makes a handle of its own with the fallback and destroys it before it lets the lock go (nothing of NOVA's outlives a job:
 * the camera re-creates its handles and reloads the buffer on a language change).
 *
 * Cache: 96 KB of NOVA's own .bss (nf_mem: the room the Barlow menu fonts left, gen/mkassets_g80.py).
 * Key = code point + camera pixel size + bold. Full -> emptied by the NOVA task and refilled on demand. */

#define NF_SEM_PTR    0x0003bed0u   /* font lock id (literal of the path builder 0x93b434)                 */
#define NF_HANDLE_PTR 0x03c052ecu   /* engine block 0x3c052e4 +8: the mode-1 (outline) handle             */
#define NF_SEM_TAKE   0x000312b8u   /* (id, wait forever)                                                 */
#define NF_SEM_GIVE   0x0002fb3au
#define NF_STYLE      0x00928d88u   /* (handle, id, value)                                                */
#define NF_TXT2PATH   0x0092dc70u   /* (handle, u16 codes, n, &vgpath, 0)                                 */
#define NF_APPEND     0x0093bd90u   /* vgAppendPathData wrapper (path, nseg, segs, coords)                */
#define NF_APPEND_W   0x41f0e92du   /* stock: push.w {r4-r8, lr}                                          */
#define NF_TXT2PATH_W 0x4fffe92du
#define NF_STYLE_W    0x41f0e92du
#define NF_ENG_LO     0x00928000u   /* callers of the wrapper that belong to the engine                   */
#define NF_ENG_HI     0x0092e400u
#define NF_FONT       0x00a9a600u   /* main UI font, resident (postboot1 0x17a600)                        */
#define NF_FONT_LEN   0x00059a7bu   /* its length (the engine's own font record)                         */
#define NF_CREATE     0x0092a54au   /* (engine, {font,len}*, 1, fallback {font,len}* or 0, 0) -> handle    */
#define NF_CREATE_W   0x5fffe92du
#define NF_DESTROY    0x0092a696u   /* (handle), as font_load 0x94118e uses it                            */
#define NF_DESTROY_W  0x41f0e92du
#define NF_LF         (0x520edu << 8)                 /* language font buffer (shifts: mkg80 rewrites address-like hex)  */
#define NF_LF_IDX     ((0x530ecu << 8) | 0xffu)        /* the buffer's last byte: resident language font (font_load)      */

#define NF_MEMSZ   (96 * 1024)
#define NF_MAGIC   0x3143464eu      /* "NFC1" */
#define NF_NENT    1536             /* index entries (16 B), <= 75 % used                                  */
#define NF_MAXE    640              /* edge scratch for one letter (8 B each)                              */
#define NF_QN      256              /* request ring                                                        */
#define NF_PER_JOB 96               /* letters per UI-task job (~2 ms)                                     */
#define NF_SCALE   92               /* % of the cap-height match: the camera's letters are ~9 % wider than Barlow's (22 Dec, BT.709 chip cut) */
#define NF_PEND    0xfffffffeu      /* glyph.off states */
#define NF_MISS    0xfffffffdu
#define NF_CPMASK  ((1u << 21) - 1)   /* code point bits of a key (a shift: mkg80 would take 0x1fffff for an address) */

typedef struct { i16 x0, y0, x1, y1; } nf_edge;            /* 1/16 px, y down */
typedef struct { u32 magic, ndata, nused, full; } nf_hdr;
typedef struct { u32 key; glyph g; } nf_ent;
static u32 nf_mem[NF_MEMSZ / 4];
#define NF_C_LO  ((u32)nf_mem)
#define NF_H     ((volatile nf_hdr *)NF_C_LO)
#define NF_IDX   ((nf_ent *)(NF_C_LO + 16))
#define NF_EDGES ((nf_edge *)(NF_C_LO + 16 + 16 * NF_NENT))
#define NF_DATA  ((const u8 *)(NF_C_LO + 16 + 16 * NF_NENT + 8 * NF_MAXE))
#define NF_DCAP  (NF_MEMSZ - (16 + 16 * NF_NENT + 8 * NF_MAXE))

int nf_shrink = 0;                      /* 22 Dec: % of the size, 0 = off (feat.c: the ISO's last two digits small, as the camera's own) */
int nf_heavy = 0;                       /* 22 Dec: HUD tags (feat.c) draw heavier, as the camera's own ISO label: key bit 9 of size/bold */
int nf_on = 1;
int nf_missed;                          /* 22 Dec: a text drew blank (letter on its way); ovl.c redraws the chip when letters arrive */
u32 natfont_gen(void);
static int nf_warm, nf_warming;      /* HUD set pre-stored (reset with the cache) / pass running */
static int nf_state;                    /* 0 not set up yet, 1 ready */
static volatile int nf_busy;            /* a job is queued or running */
static volatile int nf_err;             /* last job refusal */
static u32 nf_q[NF_QN]; static volatile u32 nf_qh, nf_qt;
static volatile int nf_base16, nf_cap16, nf_lsb16; /* baseline, cap height, left bearing of 'H' in font units * 16 (0 = not measured yet) */
static volatile u32 nf_ms_job, nf_jobs, nf_glyphs, nf_resets, nf_fwd, nf_over;
static volatile int nf_cap;             /* the hook records only while set (UI task, font lock held) */

/* ---------------------------------------------------------------- index (NOVA task inserts, UI task fills) */
static nf_ent *nf_find(u32 key, int insert)
{
    u32 i = (key * 2654435761u) >> 21;                       /* 11 bits */
    for (u32 n = 0; n < NF_NENT; n++, i++) {
        nf_ent *e = &NF_IDX[i % NF_NENT];
        if (e->key == key) return e;
        if (!e->key) {
            if (!insert || NF_H->nused >= NF_NENT * 3 / 4) return 0;
            e->g.off = NF_PEND; e->key = key; NF_H->nused++; return e;
        }
    }
    return 0;
}
static void nf_reset(void)
{
    p_memset((void *)NF_IDX, 0, 16 * NF_NENT);
    NF_H->ndata = 0; NF_H->nused = 0; NF_H->full = 0; nf_qt = nf_qh; nf_resets++; nf_warm = 0;
}
static int nf_ready(void)
{
    if (nf_state) return nf_state > 0;
    NF_H->magic = NF_MAGIC; nf_reset(); nf_resets = 0; nf_state = 1;
    return 1;
}

/* ---------------------------------------------------------------- outline capture (UI task) */
static int c_ox, c_oy, c_size, c_sx, c_sy, c_cx, c_cy, c_sub, c_ne, c_nap, c_lastap;   /* c_lastap: first edge of the last glyph */
static int nf_f16(u32 b)                                  /* float bits -> value * 16, rounded (soft-float build) */
{
    int e = (int)((b >> 23) & 255); if (e == 0) return 0;
    u32 m = (b & 0x7fffffu) | 0x800000u; int sh = e - 150 + 4, v;
    if (sh >= 0) { if (sh > 6) sh = 6; v = (int)(m << sh); }
    else { if (sh < -24) return 0; v = (int)((m + (1u << (-sh - 1))) >> -sh); }
    return (b >> 31) ? -v : v;
}
static int nf_px(int fu16) { return c_ox + fu16 * c_size / 1000; }
static int nf_py(int fu16) { return c_oy + fu16 * c_size / 1000; }      /* the live engine gives y down */
static void nf_line(int x0, int y0, int x1, int y1)
{
    if (y0 == y1) return;
    if (c_ne >= NF_MAXE || x0 < -32000 || x0 > 32000 || x1 < -32000 || x1 > 32000 || y0 < -32000 || y0 > 32000 || y1 < -32000 || y1 > 32000) { nf_over++; return; }
    nf_edge *e = &NF_EDGES[c_ne++]; e->x0 = (i16)x0; e->y0 = (i16)y0; e->x1 = (i16)x1; e->y1 = (i16)y1;
}
static void nf_to(int x, int y) { nf_line(c_cx, c_cy, x, y); c_cx = x; c_cy = y; }
static void nf_close(void) { if (c_sub) nf_to(c_sx, c_sy); c_sub = 0; }

/* called by nf_hook with r = {r0, r1, r2, r3, r4, lr} of the wrapper call; 1 = taken, 0 = run the firmware's own */
u32 nf_append_c(u32 *r)
{
    if (!nf_cap || r[5] < NF_ENG_LO || r[5] >= NF_ENG_HI) { nf_fwd++; return 0; }
    u32 ns = r[1]; const u8 *sg = (const u8 *)r[2]; const u32 *co = (const u32 *)r[3];
    nf_close(); c_lastap = c_ne; c_nap++;                         /* one call per glyph */
    for (u32 i = 0; i < ns; i++) {
        if (sg[i] & 1) { nf_over++; return 1; }                 /* relative: never seen from this engine */
        switch (sg[i] & 0x1e) {
        case 0: nf_close(); break;
        case 2: nf_close(); c_sx = c_cx = nf_px(nf_f16(co[0])); c_sy = c_cy = nf_py(nf_f16(co[1])); c_sub = 1; co += 2; break;
        case 4: nf_to(nf_px(nf_f16(co[0])), nf_py(nf_f16(co[1]))); co += 2; break;
        case 6: nf_to(nf_px(nf_f16(co[0])), c_cy); co += 1; break;
        case 8: nf_to(c_cx, nf_py(nf_f16(co[0]))); co += 1; break;
        case 10: {
            int x0 = c_cx, y0 = c_cy, x1 = nf_px(nf_f16(co[0])), y1 = nf_py(nf_f16(co[1])), x2 = nf_px(nf_f16(co[2])), y2 = nf_py(nf_f16(co[3]));
            int N = c_size < 20 ? 3 : c_size < 40 ? 4 : 6;
            for (int k = 1; k <= N; k++) { int a = (N - k) * (N - k), b = 2 * k * (N - k), d = k * k;
                nf_to((a * x0 + b * x1 + d * x2) / (N * N), (a * y0 + b * y1 + d * y2) / (N * N)); }
            co += 4; break; }
        case 12: {
            int x0 = c_cx, y0 = c_cy, x1 = nf_px(nf_f16(co[0])), y1 = nf_py(nf_f16(co[1])), x2 = nf_px(nf_f16(co[2])), y2 = nf_py(nf_f16(co[3])),
                x3 = nf_px(nf_f16(co[4])), y3 = nf_py(nf_f16(co[5]));
            const int N = 6;
            for (int k = 1; k <= N; k++) { int u = N - k, a = u * u * u, b = 3 * k * u * u, d = 3 * k * k * u, f = k * k * k;
                nf_to((a * x0 + b * x1 + d * x2 + f * x3) / (N * N * N), (a * y0 + b * y1 + d * y2 + f * y3) / (N * N * N)); }
            co += 6; break; }
        default: nf_over++; return 1;                            /* smooth / arc segments: never seen from this engine */
        }
    }
    return 1;
}

/* entered by the B.W at 0x93bd90 (the wrapper's first word); not ours -> the displaced push.w, then the wrapper's rest.
 * Taken calls return 0, as the wrapper does (it returns vgGetError()). */
__asm__(
    "  .text\n  .align 2\n  .global nf_hook\n  .type nf_hook, %function\n  .thumb_func\n"
    "nf_hook:\n"
    "  push {r0, r1, r2, r3, r4, lr}\n"
    "  mov r0, sp\n"
    "  bl nf_append_c\n"
    "  cmp r0, #0\n"
    "  pop {r0, r1, r2, r3, r4, lr}\n"
    "  bne 1f\n"
    "  push.w {r4, r5, r6, r7, r8, lr}\n"
    "  ldr.w ip, =0x0093bd95\n"
    "  bx ip\n"
    "1:\n"
    "  movs r0, #0\n"
    "  bx lr\n"
    "  .ltorg\n");
void nf_hook(void);

static u32 nf_bw(u32 from, u32 to)
{
    i32 off = (i32)(to & ~1u) - (i32)(from + 4);
    u32 s = (off >> 24) & 1, i1 = (off >> 23) & 1, i2 = (off >> 22) & 1;
    u32 j1 = (~(i1 ^ s)) & 1, j2 = (~(i2 ^ s)) & 1;
    return (0xf000 | (s << 10) | ((off >> 12) & 0x3ff)) | ((0x9000 | (j1 << 13) | (j2 << 11) | ((off >> 1) & 0x7ff)) << 16);
}

/* a font's character map: {u16 first, u16 last, u16 glyph} at +D+0x16 (D = u32 at +0x2e) until the ranges stop ascending
 * (main font: some hundred ranges; Japanese: 4111). Counted once per font, then searched by halves. */
static const u8 *nf_map(u32 font) { const u8 *f = (const u8 *)font; return f + ((u32)f[0x2e] | (u32)f[0x2f] << 8 | (u32)f[0x30] << 16 | (u32)f[0x31] << 24) + 0x16; }
static int nf_count(u32 font)
{
    const u8 *m = nf_map(font); u32 prev = 0; int k;
    for (k = 0; k < 8000; k++, m += 6) { u32 lo = (u32)m[0] | (u32)m[1] << 8, hi = (u32)m[2] | (u32)m[3] << 8;
        if (hi < lo || (k && lo <= prev)) break; prev = hi; }
    return k;
}
static int nf_in(u32 font, int n, u32 cp)
{
    if (cp > 0xffff || n <= 0) return 0;
    const u8 *m = nf_map(font); int lo = 0, hi = n;
    while (lo < hi) { int k = (lo + hi) >> 1; const u8 *r = m + 6 * k;
        u32 a = (u32)r[0] | (u32)r[1] << 8, b = (u32)r[2] | (u32)r[3] << 8;
        if (cp < a) hi = k; else if (cp > b) lo = k + 1; else return 1; }
    return 0;
}
static int nf_nmain = -1, nf_nl = -1, nf_nl_for;
static int nf_has_main(u32 cp) { if (nf_nmain < 0) nf_nmain = nf_count(NF_FONT); return nf_in(NF_FONT, nf_nmain, cp); }
/* the language font in the camera's buffer: 1 Japanese, 2 / 3 Chinese, 4 Korean, 0 none (Thai, Arabic, Hindi: not drawn) */
int natfont_lfont(void)
{
    u32 i = p_peek8(NF_LF_IDX);
    return i >= 1 && i <= 4 && p_peek32(NF_LF) == 0x204c4446u && p_peek32(NF_LF + 4) == 0x746e6f46u ? (int)i : 0;   /* "FDL Font" */
}
static int nf_has_l(u32 cp)
{
    int i = natfont_lfont(); if (!i) return 0;
    if (nf_nl_for != i) { nf_nl = nf_count(NF_LF); nf_nl_for = i; }
    return nf_in(NF_LF, nf_nl, cp);
}
static int nf_has(u32 cp) { return nf_has_main(cp) || nf_has_l(cp); }

typedef u32 (*nf_f3)(u32, u32, u32);
typedef u32 (*nf_f5)(u32, u32, u32, u32, u32);

/* edges of one letter (c_ne, NF_EDGES; 1/16 px, pen at x 0, baseline at y 0) -> 4-bit RLE record in NF_DATA */
static u16 nf_acc[256], nf_act[NF_MAXE];
typedef struct { int x; int d; } nf_x;
static int nf_raster(glyph *g, int bold256)
{
    int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
    for (int k = 0; k < c_ne; k++) { nf_edge *e = &NF_EDGES[k];
        int a = e->x0 < e->x1 ? e->x0 : e->x1, b = e->x0 < e->x1 ? e->x1 : e->x0, c = e->y0 < e->y1 ? e->y0 : e->y1, d = e->y0 < e->y1 ? e->y1 : e->y0;
        if (a < x0) x0 = a; if (b > x1) x1 = b; if (c < y0) y0 = c; if (d > y1) y1 = d; }
    g->off = 0; g->w = 0; g->h = 0; g->bx = 0; g->by = 0;
    if (c_ne == 0) return 0;                                   /* space: advance only */
    int px0 = x0 >> 4, py0 = y0 >> 4, px1 = (x1 + 15 + (bold256 >> 4)) >> 4, py1 = (y1 + 15) >> 4, w = px1 - px0, h = py1 - py0;
    if (w <= 0 || h <= 0 || w > 255 || h > 255 || px0 < -128 || px0 > 127 || py0 < -128 || py0 > 127) { nf_over++; return 0; }
    u32 room = NF_DCAP - NF_H->ndata; if ((u32)(w * h) + 8 > room) return -1;       /* worst case: one byte a pixel */
    u8 *out = (u8 *)NF_DATA + NF_H->ndata, *o = out; int rv = -1, rn = 0; nf_x xs[96];
#define NF_EMIT() do { if (rn) { if (rv == 0) *o++ = (u8)(0x80 | (rn - 1)); else *o++ = (u8)(((rn - 1) << 4) | rv); } rn = 0; } while (0)
    for (int y = py0; y < py1; y++) {
        for (int i = 0; i < w; i++) nf_acc[i] = 0;
        int na = 0, ry0 = y * 16, ry1 = ry0 + 16;
        for (int j = 0; j < c_ne; j++) { nf_edge *e = &NF_EDGES[j]; int lo = e->y0 < e->y1 ? e->y0 : e->y1, hi = e->y0 < e->y1 ? e->y1 : e->y0;
            if (hi > ry0 && lo < ry1) nf_act[na++] = (u16)j; }
        for (int k = 0; k < 8 && na; k++) {
            int ys = ry0 + 2 * k + 1, n = 0;
            for (int q = 0; q < na; q++) { nf_edge *e = &NF_EDGES[nf_act[q]]; int d;
                if (e->y0 <= ys && ys < e->y1) d = 1; else if (e->y1 <= ys && ys < e->y0) d = -1; else continue;
                if (n >= 96) break;
                int x = e->x0 * 16 + (ys - e->y0) * (e->x1 - e->x0) * 16 / (e->y1 - e->y0);
                int m = n++; while (m > 0 && xs[m - 1].x > x) { xs[m] = xs[m - 1]; m--; } xs[m].x = x; xs[m].d = d; }
            int wind = 0, start = 0;
            for (int m = 0; m < n; m++) {
                int was = wind; wind += xs[m].d;
                if (!was && wind) start = xs[m].x;
                else if (was && !wind) {
                    int sa = start - px0 * 256, sb = xs[m].x + bold256 - px0 * 256;
                    if (sa < 0) sa = 0; if (sb > w * 256) sb = w * 256; if (sa >= sb) continue;
                    int pa = sa >> 8, pb = sb >> 8;
                    if (pa == pb) nf_acc[pa] += (u16)(sb - sa);
                    else { nf_acc[pa] += (u16)(256 - (sa & 255)); for (int p = pa + 1; p < pb; p++) nf_acc[p] += 256; if (pb < w) nf_acc[pb] += (u16)(sb & 255); }
                }
            }
        }
        for (int i = 0; i < w; i++) {
            u32 a = nf_acc[i]; a = a >= 2048 ? 255 : a >> 3;
            int v = (int)((a * 15 + 127) / 255);
            if (v != rv || (v == 0 && rn == 128) || (v && rn == 8)) { NF_EMIT(); rv = v; }   /* gfx.c: bit 7 = blank run, so a coloured run is at most 8 */
            rn++;
        }
    }
    NF_EMIT();
#undef NF_EMIT
    g->off = (u32)(out - NF_DATA); g->bx = (signed char)px0; g->by = (signed char)py0; g->w = (u8)w; g->h = (u8)h;
    NF_H->ndata += (u32)(o - out + 3) & ~3u;
    return 0;
}

static void nf_styles(u32 h)
{
    ((nf_f3)(NF_STYLE | 1))(h, 1, 256); ((nf_f3)(NF_STYLE | 1))(h, 2, 256);      /* outlines are in font units whatever the size; advances in 1/256 em */
    ((nf_f3)(NF_STYLE | 1))(h, 0x2f, 0); ((nf_f3)(NF_STYLE | 1))(h, 0x2a, 0x200e); ((nf_f3)(NF_STYLE | 1))(h, 0x14, 0);
}
/* the letter followed by 'H': the H's left edge gives the letter's advance (no measure call: the firmware measures only
 * small sizes in its 7 KB work buffer). Leaves the letter's edges in NF_EDGES[0..c_ne); returns the advance in 1/16 px */
static int nf_outline(u32 h, u16 cp, int size)
{
    u16 two[2] = { cp, 'H' }; u32 path = 0;
    c_ne = 0; c_nap = 0; c_lastap = 0; c_sub = 0; c_cx = c_cy = c_sx = c_sy = 0; c_size = size; c_ox = 0; c_oy = -(nf_base16 * size / 1000);
    ((nf_f5)(NF_TXT2PATH | 1))(h, (u32)two, 2, (u32)&path, 0);
    nf_close();
    if (c_nap < 1 || c_lastap >= c_ne) { c_ne = 0; return -1; }
    int mx = 1 << 30;
    for (int k = c_lastap; k < c_ne; k++) { int a = NF_EDGES[k].x0 < NF_EDGES[k].x1 ? NF_EDGES[k].x0 : NF_EDGES[k].x1; if (a < mx) mx = a; }
    c_ne = c_nap >= 2 ? c_lastap : 0;                          /* one append only: the letter has no outline (space) */
    return mx - nf_lsb16 * size / 1000;
}

/* UI task, font lock held: a handle with the language font as fallback, for this job only (the firmware's did not give one) */
static u32 nf_lflen(int i) { return i == 1 ? (0x7d13u << 4 | 0xeu) : i == 2 ? (0xfdaeu << 4 | 4u) : i == 3 ? (0xc334u << 4 | 0xfu) : (0x3923u << 4); }
static u32 nf_lflist[4];
static volatile u32 nf_own;             /* jobs that needed their own handle (diagnostics) */
static u32 nf_own_handle(u32 *hl)
{
    if (*hl) return *hl == 1 ? 0 : *hl;
    u32 eng = p_peek32(NF_HANDLE_PTR - 8); int i = natfont_lfont(); *hl = 1;
    if (!eng || !i || p_peek32(NF_CREATE) != NF_CREATE_W || p_peek32(NF_DESTROY) != NF_DESTROY_W) return 0;
    nf_lflist[0] = NF_FONT; nf_lflist[1] = NF_FONT_LEN; nf_lflist[2] = NF_LF; nf_lflist[3] = nf_lflen(i);
    u32 h = ((nf_f5)(NF_CREATE | 1))(eng, (u32)nf_lflist, 1, (u32)&nf_lflist[2], 0);
    if (!h) return 0;
    nf_styles(h); *hl = h; nf_own++; return h;
}

/* UI task (queued by p_ui_call) */
static u32 nf_job(u32 a0, u32 a1, u32 a2, u32 a3)
{
    (void)a0; (void)a1; (void)a2; (void)a3;
    u32 h = p_peek32(NF_HANDLE_PTR), sem = p_peek32(NF_SEM_PTR), t0 = p_ticks();
    if (!h || !sem) { nf_err = -2; nf_busy = 0; return 0; }
    if (p_peek32(NF_APPEND) != NF_APPEND_W || p_peek32(NF_TXT2PATH) != NF_TXT2PATH_W || p_peek32(NF_STYLE) != NF_STYLE_W ||
        p_peek32(NF_FONT) != 0x204c4446u || p_peek32(NF_FONT + 4) != 0x746e6f46u) { nf_err = -3; nf_busy = 0; return 0; }   /* "FDL Font" */
    if (p_call(NF_SEM_TAKE | 1, sem, 0xffffffffu, 0, 0) != 0) { nf_err = -4; nf_busy = 0; return 0; }
    u32 w = nf_bw(NF_APPEND, (u32)nf_hook), stock = NF_APPEND_W;
    p_code_patch(NF_APPEND, (const u8 *)&w, 4);
    nf_cap = 1;
    nf_styles(h);
    if (!nf_base16) {                                          /* baseline / cap height from 'H', in font units * 16 */
        c_ne = 0; c_nap = 0; c_lastap = 0; c_sub = 0; c_size = 1000; c_ox = c_oy = 0; u16 H = 'H'; u32 path = 0;
        ((nf_f5)(NF_TXT2PATH | 1))(h, (u32)&H, 1, (u32)&path, 0); nf_close();
        int lo = 1 << 30, hi = -(1 << 30), lx = 1 << 30;
        for (int k = 0; k < c_ne; k++) { nf_edge *q = &NF_EDGES[k]; int a = q->y0, b = q->y1;
            if (a < lo) lo = a; if (b < lo) lo = b; if (a > hi) hi = a; if (b > hi) hi = b; if (q->x0 < lx) lx = q->x0; if (q->x1 < lx) lx = q->x1; }
        if (c_ne && hi > lo) { nf_cap16 = hi - lo; nf_lsb16 = lx; nf_base16 = hi; } else nf_err = -5;
    }
    u32 hl = 0;                                                /* own language handle: 0 not tried, 1 refused */
    for (int n = 0; n < NF_PER_JOB && nf_base16 && nf_qt != nf_qh && !NF_H->full; n++) {
        u32 key = nf_q[nf_qt % NF_QN];
        nf_ent *e = nf_find(key, 0);
        if (e && e->g.off == NF_PEND) {
            u32 cp = key & NF_CPMASK, sb = key >> 21, size = (sb >> 1) & 255, bold = sb & 1; glyph g;
            int lf = !nf_has_main(cp);
            if (lf && !nf_has_l(cp)) { e->g.w = 0; e->g.adv16 = 0; e->g.off = NF_MISS; }
            else {
                int bold256 = sb >> 9 ? (int)size * 256 / 14 : bold ? (int)size * 256 / 28 : 0;
                int adv = nf_outline(h, (u16)cp, (int)size);
                if (lf && (adv < 0 || !c_ne)) { u32 ho = nf_own_handle(&hl); adv = ho ? nf_outline(ho, (u16)cp, (int)size) : -1; }   /* CJK: never empty */
                if (adv < 0 || adv > 0xfff0) { e->g.w = 0; e->g.adv16 = 0; e->g.off = NF_MISS; nf_qt++; continue; }
                if (nf_raster(&g, bold256) < 0) { NF_H->full = 1; break; }
                g.adv16 = (u16)(adv + bold256 / 16);
                e->g.bx = g.bx; e->g.by = g.by; e->g.w = g.w; e->g.h = g.h; e->g.adv16 = g.adv16;
                e->g.off = g.off;                                /* last: the NOVA task draws from here on */
                nf_glyphs++;
            }
        }
        nf_qt++;
    }
    if (hl > 1) ((nf_f3)(NF_DESTROY | 1))(hl, 0, 0);
    nf_cap = 0;
    p_code_patch(NF_APPEND, (const u8 *)&stock, 4);
    p_call(NF_SEM_GIVE | 1, sem, 0, 0, 0);
    nf_ms_job = p_ticks() - t0; nf_jobs++; if (nf_err != -5) nf_err = 0;
    nf_busy = 0;
    return 0;
}

/* ---------------------------------------------------------------- NOVA task: gfx.c text16 asks here first */
static const font *const NF_FONTS[] = { &F_XS, &F_SM, &F_MD, &F_MDB, &F_LG, &F_ROW, &F_XL, &F_LNAME, &F_SMALL, &F_BODY, &F_BOLD, &F_TITLE, &F_S9L, &F_EVS };   /* F_EVS: live-view EV/ISO numerals (feat.c ev_digits) */
#define NF_NF (int)(sizeof NF_FONTS / sizeof NF_FONTS[0])
static u8 nf_sb[NF_NF];                                   /* size * 2 + bold, 0 = not worked out yet */
static int nf_slot(const font *f)                          /* -1 = not a text font of ours, 0 = not ready yet */
{
    for (int i = 0; i < NF_NF; i++) if (NF_FONTS[i] == f) {
        if (!nf_sb[i] && nf_cap16) {                           /* camera size whose cap height matches the built-in font's 'H' */
            const font *m = f == &F_XS ? &F_SM : f;            /* 22 Dec: floor = F_SM's size (camera text under it was unreadable) */
            int ev = f == &F_EVS, gi = find(m, ev ? '0' : 'H'); if (gi < 0) return -1;   /* numerals only: cap from '0', full size (as the camera's own ISO) */
            int sc = ev ? 100 : NF_SCALE, cap = m->g[gi].h, size = (cap * 16000 * sc + nf_cap16 * 50) / (nf_cap16 * 100);
            if (size < 6) size = 6; if (size > 120) size = 120;
            nf_sb[i] = (u8)(size * 2 + (f == &F_MDB || f == &F_BOLD));
        }
        return nf_sb[i];
    }
    return -1;
}
static void nf_kick(void)
{
    if (nf_busy || p_recording()) return;                      /* 22 Dec: live view too (HUD), never while recording */
    if (nf_base16 && nf_qt == nf_qh) return;
    nf_busy = 1;
    if (p_ui_call((u32)nf_job | 1, 0, 0, 0, 0) < 0) nf_busy = 0;
}
static int nf_text16(const font *f, int x, int ytop, const char *s, u32 c, int track, int draw);
/* one pass over the HUD set (queues what is missing, up to the ring); 1 = all cached */
static int nf_prewarm(void)
{
    static const char ascii[] = " !\"#$%&'()*+,-./0123456789:;<=>?@ABCDEFGHIJKLMNOPQRSTUVWXYZ[\\]^_`abcdefghijklmnopqrstuvwxyz{|}~\xc2\xb7\xc3\x97\xe2\x80\xa6\xe2\x80\x93\xe2\x80\x99\xc2\xb0";   /* + · × … – ’ ° (fit ellipsis, ranges, units) */
    int ok = 1, sh = nf_shrink, hv = nf_heavy; nf_warming = 1;            /* a caller may be mid-draw with its own weight / size */
    ok &= nf_text16(&F_SM, 0, 0, ascii, 0, 0, 0) >= 0;                  /* first: the start-up chip, toasts, help */
    ok &= nf_text16(&F_EVS, 0, 0, "+-.0123456789", 0, 0, 0) >= 0;
    nf_shrink = 72; ok &= nf_text16(&F_EVS, 0, 0, "0123456789", 0, 0, 0) >= 0; nf_shrink = 0;
    nf_heavy = 1; ok &= nf_text16(&F_SM, 0, 0, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789", 0, 0, 0) >= 0; nf_heavy = 0;
    ok &= nf_text16(&F_MD, 0, 0, ascii, 0, 0, 0) >= 0;
    ok &= nf_text16(&F_ROW, 0, 0, ascii, 0, 0, 0) >= 0;                 /* menu rows and titles: no flash on a page's first open */
    ok &= nf_text16(&F_LG, 0, 0, ascii, 0, 0, 0) >= 0;
    ok &= nf_text16(&F_MDB, 0, 0, ascii, 0, 0, 0) >= 0;                 /* row values (right-aligned) */
    nf_shrink = sh; nf_heavy = hv; nf_warming = 0;
    return ok;
}
u32 natfont_gen(void) { return nf_glyphs; }
/* i18n.c: a language's native name in the Language row (else its English name) */
int natfont_can(const char *s)
{
    while (*s) { unsigned c = next_cp(&s); if (c >= 0x80 && !nf_has(c)) return 0; }
    return 1;
}
/* gfx.c: a letter not cached yet is left out for a frame or two (no Barlow flash) while the camera font works; F_SM's
 * pixels only if the engine is not up */
int nf_blank(void) { return nf_on && nf_state > 0 && nf_base16 && !nf_err; }
int nf_stripped(const font *f) { return f == &F_XS || f == &F_MD || f == &F_BODY || f == &F_MDB || f == &F_BOLD || f == &F_LG || f == &F_TITLE || f == &F_ROW || f == &F_XL; }
/* width in px, or -1: draw with the built-in font (a letter not cached yet is requested; it shows from a later frame on) */
static int nf_text16(const font *f, int x, int ytop, const char *s, u32 c, int track, int draw)
{
    if (!nf_on || !nf_ready()) return -1;
    if (NF_H->full && !nf_busy) nf_reset();
    if (nf_qt != nf_qh) nf_kick();                           /* a job takes 40: the rest of the ring goes next, missed or not */
    if (!nf_warm && !nf_warming && nf_base16 && !nf_busy && nf_qt == nf_qh) nf_warm = nf_prewarm();   /* ring empty: next part of the HUD set */
    int sb = nf_slot(f); if (sb < 0) return -1;
    if (sb == 0) { nf_kick(); return -1; }                   /* baseline not measured yet */
    if (nf_shrink) { int sz = (sb >> 1) * nf_shrink / 100; if (sz < 6) sz = 6; sb = (sb & 1) | sz << 1; }
    if (nf_heavy) sb |= 512;
    const char *p = s; int ok = 1;
    while (*p) {
        unsigned cp = next_cp(&p); u32 key = (cp & NF_CPMASK) | (u32)sb << 21;
        nf_ent *e = nf_find(key, 0);
        if (!e) { if (nf_qh - nf_qt < NF_QN && (e = nf_find(key, 1)) != 0) { nf_q[nf_qh % NF_QN] = key; nf_qh++; } ok = 0; continue; }
        if (e->g.off >= NF_MISS) ok = 0;
    }
    if (!ok) { nf_kick(); return -1; }
    int pen = x * 16, any = 0, base = ytop + f->ascent;
    for (p = s; *p; ) {
        unsigned cp = next_cp(&p); nf_ent *e = nf_find((cp & NF_CPMASK) | (u32)sb << 21, 0);
        if (draw && e->g.w) glyph_draw(&e->g, NF_DATA, (pen + 8) >> 4, base, c);
        pen += e->g.adv16 + track; any = 1;
    }
    if (any) pen -= track;
    return (pen - x * 16 + 8) >> 4;
}
