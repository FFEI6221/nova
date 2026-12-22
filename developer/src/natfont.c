/* natfont.c — 22 Dec 2026 on-camera proof (G80 1.6, TEST BUILD ONLY): NOVA text drawn with the camera's own font.
 * Included by menu.c under #if defined(NOVA_G80) && NATFONT_TEST; never part of a release. See docs/NATIVE-FONTS.md.
 *
 * How: one job in the camera's UI task (p_ui_call) takes the firmware's font lock, points the firmware's
 * vgAppendPathData wrapper (0x93bd90) at nf_hook for the length of the job, and asks the firmware's own DigiType
 * engine (mode-1 handle, the one its text path builder 0x93b3d4 uses) for the outlines of each test string
 * (text->path 0x92dc70). The engine appends one glyph at a time to its scratch path; nf_hook takes those calls
 * (only from inside the engine, 0x928000..0x92e400) and flattens the outlines into NOVA's edge list instead, so
 * the OpenVG path stays empty. Then the word is put back and the lock released. NOVA rasterises the edges itself
 * (8 sub-rows, exact horizontal coverage, non-zero winding) into its own frame like any other text.
 * Nothing is allocated or created in the firmware: no handle, no path, no language font slot. */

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

#define NF_MAXE   2400              /* edges, 8 bytes each                                                */
#define NF_NSTR   4
#define NF_REPS   8                 /* timing: every string is built this many times                     */

typedef struct { i16 x0, y0, x1, y1; } nf_edge;            /* 1/16 px, y down */
typedef struct { const u16 *s; int n, size, x, y; } nf_req; /* y = top of the em box */
typedef struct { int e0, ne, bx0, by0, bx1, by1, rc; } nf_out;

static nf_edge nf_e[NF_MAXE];
static nf_out nf_o[NF_NSTR];
static int nf_ne, nf_over;
static volatile int nf_state;          /* 0 idle, 1 queued, 2 done, <0 refused (see nf_job) */
static volatile int nf_cap;            /* the hook records only while this is set (UI task, font lock held) */
static u32 nf_ms_cap, nf_ms_ras, nf_ms_ras_max, nf_calls, nf_fwd;
static int nf_show;

/* capture state (UI task) */
static int c_ox, c_oy, c_size, c_sx, c_sy, c_cx, c_cy, c_sub;

static const u16 NF_S0[] = u"Frame rates   25p";
static const u16 NF_S1[] = u"ISO 3200   1/50";
static const u16 NF_S2[] = u"Экспозиция  Ελληνικά";
static const u16 NF_S3[] = u"カメラのフォント";
static const char *const NF_B[NF_NSTR] = { "Frame rates   25p", "ISO 3200   1/50", "Экспозиция  Ελληνικά", 0 };
static nf_req nf_r[NF_NSTR] = {
    { NF_S0, sizeof NF_S0 / 2 - 1, 26, 40, 58 },
    { NF_S1, sizeof NF_S1 / 2 - 1, 26, 40, 158 },
    { NF_S2, sizeof NF_S2 / 2 - 1, 26, 40, 258 },
    { NF_S3, sizeof NF_S3 / 2 - 1, 26, 40, 358 },
};

/* float bits -> value * 16, rounded (soft-float build: no FPU code) */
static int nf_f16(u32 b)
{
    int e = (int)((b >> 23) & 255); if (e == 0) return 0;
    u32 m = (b & 0x7fffffu) | 0x800000u; int sh = e - 150 + 4, v;
    if (sh >= 0) { if (sh > 6) sh = 6; v = (int)(m << sh); }
    else { if (sh < -24) return 0; v = (int)((m + (1u << (-sh - 1))) >> -sh); }
    return (b >> 31) ? -v : v;
}
static int nf_px(int fu16) { return c_ox + fu16 * c_size / 1000; }                  /* font units*16 -> 1/16 px */
static int nf_py(int fu16) { return c_oy + fu16 * c_size / 1000; }                  /* live engine: y down (the emulator run was y up) */
static void nf_line(int x0, int y0, int x1, int y1)
{
    if (y0 == y1) return;
    if (nf_ne >= NF_MAXE) { nf_over++; return; }
    if (x0 < -32000 || x0 > 32000 || x1 < -32000 || x1 > 32000 || y0 < -32000 || y0 > 32000 || y1 < -32000 || y1 > 32000) { nf_over++; return; }
    nf_edge *e = &nf_e[nf_ne++]; e->x0 = (i16)x0; e->y0 = (i16)y0; e->x1 = (i16)x1; e->y1 = (i16)y1;
}
static void nf_to(int x, int y) { nf_line(c_cx, c_cy, x, y); c_cx = x; c_cy = y; }
static void nf_close(void) { if (c_sub) nf_to(c_sx, c_sy); c_sub = 0; }

/* called by nf_hook with r = {r0, r1, r2, r3, r4, lr} of the wrapper call; 1 = taken, 0 = run the firmware's own */
u32 nf_append_c(u32 *r)
{
    if (!nf_cap || r[5] < NF_ENG_LO || r[5] >= NF_ENG_HI) { nf_fwd++; return 0; }
    u32 ns = r[1]; const u8 *sg = (const u8 *)r[2]; const u32 *co = (const u32 *)r[3];
    nf_calls++;
    for (u32 i = 0; i < ns; i++) {
        u32 c = sg[i] & 0x1e;
        if (sg[i] & 1) { nf_over++; return 1; }                     /* relative: never seen from this engine */
        switch (c) {
        case 0: nf_close(); break;
        case 2: nf_close(); c_sx = c_cx = nf_px(nf_f16(co[0])); c_sy = c_cy = nf_py(nf_f16(co[1])); c_sub = 1; co += 2; break;
        case 4: nf_to(nf_px(nf_f16(co[0])), nf_py(nf_f16(co[1]))); co += 2; break;
        case 6: nf_to(nf_px(nf_f16(co[0])), c_cy); co += 1; break;
        case 8: nf_to(c_cx, nf_py(nf_f16(co[0]))); co += 1; break;
        case 10: {
            int x0 = c_cx, y0 = c_cy, x1 = nf_px(nf_f16(co[0])), y1 = nf_py(nf_f16(co[1])), x2 = nf_px(nf_f16(co[2])), y2 = nf_py(nf_f16(co[3]));
            const int N = 4;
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
        default: nf_over++; return 1;                                /* smooth / arc segments: never seen from this engine */
        }
    }
    return 1;
}

/* entered by the B.W at 0x93bd90 (the wrapper's first word); not ours -> the displaced push.w, then the wrapper's rest */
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
    "  movs r0, #0\n"                        /* the wrapper returns vgGetError(): 0 */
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

typedef u32 (*nf_f3)(u32, u32, u32);
typedef u32 (*nf_f5)(u32, u32, u32, u32, u32);

/* UI task (queued by p_ui_call) */
static u32 nf_job(u32 a0, u32 a1, u32 a2, u32 a3)
{
    (void)a0; (void)a1; (void)a2; (void)a3;
    u32 h = p_peek32(NF_HANDLE_PTR), sem = p_peek32(NF_SEM_PTR);
    if (!h || !sem) { nf_state = -2; return 0; }
    if (p_peek32(NF_APPEND) != NF_APPEND_W || p_peek32(NF_TXT2PATH) != NF_TXT2PATH_W || p_peek32(NF_STYLE) != NF_STYLE_W) { nf_state = -3; return 0; }
    if (p_call(NF_SEM_TAKE | 1, sem, 0xffffffffu, 0, 0) != 0) { nf_state = -4; return 0; }
    u32 w = nf_bw(NF_APPEND, (u32)nf_hook), stock = NF_APPEND_W;
    p_code_patch(NF_APPEND, (const u8 *)&w, 4);
    nf_cap = 1; nf_calls = 0; nf_fwd = 0;
    u32 t0 = p_ticks();
    for (int rep = 0; rep < NF_REPS; rep++) {
        nf_ne = 0; nf_over = 0;
        for (int i = 0; i < NF_NSTR; i++) {
            nf_req *q = &nf_r[i]; nf_out *o = &nf_o[i];
            c_ox = q->x * 16; c_oy = q->y * 16; c_size = q->size; c_sub = 0; c_cx = c_cy = c_sx = c_sy = 0;
            ((nf_f3)(NF_STYLE | 1))(h, 1, (u32)q->size);
            ((nf_f3)(NF_STYLE | 1))(h, 2, (u32)q->size);
            ((nf_f3)(NF_STYLE | 1))(h, 0x2f, 0);
            ((nf_f3)(NF_STYLE | 1))(h, 0x2a, 0x200e);
            ((nf_f3)(NF_STYLE | 1))(h, 0x14, 0);
            u32 path = 0;
            o->e0 = nf_ne;
            o->rc = (int)((nf_f5)(NF_TXT2PATH | 1))(h, (u32)q->s, (u32)q->n, (u32)&path, 0);
            nf_close();
            o->ne = nf_ne - o->e0;
        }
    }
    nf_ms_cap = p_ticks() - t0;
    nf_cap = 0;
    p_code_patch(NF_APPEND, (const u8 *)&stock, 4);
    p_call(NF_SEM_GIVE | 1, sem, 0, 0, 0);
    for (int i = 0; i < NF_NSTR; i++) {
        nf_out *o = &nf_o[i]; int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30);
        for (int k = o->e0; k < o->e0 + o->ne; k++) { nf_edge *e = &nf_e[k];
            int a = e->x0 < e->x1 ? e->x0 : e->x1, b = e->x0 < e->x1 ? e->x1 : e->x0, c = e->y0 < e->y1 ? e->y0 : e->y1, d = e->y0 < e->y1 ? e->y1 : e->y0;
            if (a < x0) x0 = a; if (b > x1) x1 = b; if (c < y0) y0 = c; if (d > y1) y1 = d; }
        o->bx0 = x0 >> 4; o->by0 = y0 >> 4; o->bx1 = (x1 + 15) >> 4; o->by1 = (y1 + 15) >> 4;
    }
    nf_state = 2;
    return 0;
}

/* ---------------------------------------------------------------- NOVA task: raster */
static u16 nf_acc[SCR_W];
static u16 nf_act[512];
typedef struct { int x; int d; } nf_x;
static void nf_draw(const nf_out *o, u32 col)
{
    int cx0, cy0, cx1, cy1; g_getclip(&cx0, &cy0, &cx1, &cy1);
    int ya = o->by0 > cy0 ? o->by0 : cy0, yb = o->by1 < cy1 ? o->by1 : cy1;
    int xa = o->bx0 > cx0 ? o->bx0 : cx0, xb = o->bx1 < cx1 ? o->bx1 : cx1;
    if (ya >= yb || xa >= xb || o->ne <= 0) return;
    int w = xb - xa; nf_x xs[96];
    for (int y = ya; y < yb; y++) {
        for (int i = 0; i < w; i++) nf_acc[i] = 0;
        int any = 0, na = 0, ry0 = y * 16, ry1 = ry0 + 16;
        for (int j = o->e0; j < o->e0 + o->ne && na < 512; j++) { const nf_edge *e = &nf_e[j];   /* edges that touch this row */
            int lo = e->y0 < e->y1 ? e->y0 : e->y1, hi = e->y0 < e->y1 ? e->y1 : e->y0;
            if (hi > ry0 && lo < ry1) nf_act[na++] = (u16)j; }
        if (!na) continue;
        for (int k = 0; k < 8; k++) {
            int ys = y * 16 + 2 * k + 1, n = 0;
            for (int q = 0; q < na; q++) { const nf_edge *e = &nf_e[nf_act[q]]; int d;
                if (e->y0 <= ys && ys < e->y1) d = 1; else if (e->y1 <= ys && ys < e->y0) d = -1; else continue;
                if (n >= 96) break;
                int x = e->x0 * 16 + (ys - e->y0) * (e->x1 - e->x0) * 16 / (e->y1 - e->y0);
                int m = n++; while (m > 0 && xs[m - 1].x > x) { xs[m] = xs[m - 1]; m--; } xs[m].x = x; xs[m].d = d; }
            int wind = 0, start = 0;
            for (int m = 0; m < n; m++) {
                int was = wind; wind += xs[m].d;
                if (!was && wind) start = xs[m].x;
                else if (was && !wind) {
                    int sa = start - xa * 256, sb = xs[m].x - xa * 256;
                    if (sa < 0) sa = 0; if (sb > w * 256) sb = w * 256; if (sa >= sb) continue;
                    int pa = sa >> 8, pb = sb >> 8; any = 1;
                    if (pa == pb) nf_acc[pa] += (u16)(sb - sa);
                    else { nf_acc[pa] += (u16)(256 - (sa & 255)); for (int p = pa + 1; p < pb; p++) nf_acc[p] += 256; if (pb < w) nf_acc[pb] += (u16)(sb & 255); }
                }
            }
        }
        if (!any) continue;
        u32 *row = g_row(y) + xa;
        for (int i = 0; i < w; i++) { u32 a = nf_acc[i]; if (!a) continue; a = a >= 2048 ? 255 : a >> 3; row[i] = g_mix(row[i], col, a); }
    }
}

/* menu hooks */
static void natfont_key(void)
{
    if (nf_show) { nf_show = 0; return; }
    nf_show = 1;
    if (nf_state == 1) return;
    nf_state = 1;
    if (p_ui_call((u32)nf_job | 1, 0, 0, 0, 0) < 0) nf_state = -1;
}
static void natfont_draw(void)
{
    if (!nf_show) return;
    u32 dt = 0;
    g_fill(0, 0, SCR_W, SCR_H, RGB(16, 16, 18));
    char b[160]; int k;
    for (int i = 0; i < NF_NSTR; i++) {
        int y = nf_r[i].y;
        g_textb(&F_XS, 8, y + 14, "CAM", RGB(120, 120, 120), 24);
        if (nf_state == 2 && nf_o[i].rc == 0) { u32 t0 = p_ticks(); nf_draw(&nf_o[i], RGB(235, 235, 235)); dt += p_ticks() - t0; }
        if (NF_B[i]) { g_textb(&F_XS, 8, y + 56, "NOVA", RGB(120, 120, 120), 24); g_textb(&F_ROW, nf_r[i].x, y + 56, NF_B[i], RGB(235, 235, 235), 0); }
    }
    k = 0; const char *t = "state "; while (*t) b[k++] = *t++; k += fmt_int(b + k, nf_state);
    t = "  capture "; while (*t) b[k++] = *t++; k += fmt_int(b + k, (int)nf_ms_cap);
    t = " ms / 8x4 str  raster "; while (*t) b[k++] = *t++; k += fmt_int(b + k, (int)nf_ms_ras); b[k++] = '/'; k += fmt_int(b + k, (int)nf_ms_ras_max);
    t = " ms  edges "; while (*t) b[k++] = *t++; k += fmt_int(b + k, nf_ne);
    t = " over "; while (*t) b[k++] = *t++; k += fmt_int(b + k, nf_over);
    b[k] = 0;
    g_textb(&F_XS, 8, 440, b, RGB(255, 200, 0), 0);
    k = 0; t = "rc "; while (*t) b[k++] = *t++;
    for (int i = 0; i < NF_NSTR; i++) { k += fmt_int(b + k, nf_o[i].rc); b[k++] = ' '; }
    t = " calls "; while (*t) b[k++] = *t++; k += fmt_int(b + k, (int)nf_calls);
    t = " fwd "; while (*t) b[k++] = *t++; k += fmt_int(b + k, (int)nf_fwd);
    t = "   AF/AE: close"; while (*t) b[k++] = *t++; b[k] = 0;
    g_textb(&F_XS, 8, 464, b, RGB(255, 200, 0), 0);
    { static u32 acc; int y0, y1; if (g_rows(&y0, &y1) && y0 == 0) { nf_ms_ras = acc; if (acc > nf_ms_ras_max) nf_ms_ras_max = acc; acc = 0; } acc += dt; }
}
