/* NOVA HUD: native-like live-view overlay elements (GX80 firmware v1.2 only). See hud.h and map/native-overlays.md.
 * Freestanding C, Thumb-2, no libc, no unaligned accesses. Uses plat.h (p_peek*, p_code_patch, p_ticks) and the
 * loader SDK (gx80.h: irq_lock/irq_restore, dcache_clean). Pass dayHUD, 19 Nov 2026. */
#include "hud.h"
#include "disp.h"
#include "gx80.h"

#define DMB() __asm volatile("dmb ish" ::: "memory")
#define DSB() __asm volatile("dsb sy" ::: "memory")

/* ---------------- firmware facts (v1.2), evidence in map/native-overlays.md ---------------- */
/* night 4: the compositing point moved from the present 0x966d08 to the swap funnel 0x964408 (disp.c): every buffer
 * exchange of the UI surface, including the frame-begin swap 0x973d88 -> 0x966cf0 -> 0x9720e4 that never passed 0x966d08,
 * now carries the HUD composition. */
#define OSD0        0x0564cd00u
#define OSD1        0x059d0d00u
#ifdef NOVA_G80
#define OSD_STRIDE  4096u          /* port13 G80: bytes (1024 px) */
#else
#define OSD_STRIDE  5120u          /* bytes (1280 px) */
#endif
#define SCRTAB      0x03dc3058u    /* LCD screen entry; +0x2c -> screen-surface record */
#define SHADOW_D    0x01d93640u    /* register shadow: UI-plane source address (bus handle) */
#define TVSCREEN    0x03c0543cu    /* s32 [0x3c05420+0x1c]: -1 = no TV/HDMI output */
#define UI_APP      0x01d6dbd4u    /* u32 current app id, 1 = shooting screen */
#define UI_SCREEN   0x01d6dba0u    /* u16 screen id, 0x1001 = rec live view */
#define UI_MSG      0x01d6dbaau    /* u16 current firmware message number, 0 = none */
#define EGL_WAIT_CLIENT 0x98b31fu  /* eglWaitClient(void): EGL sync point for the current (GUI-thread) context */
#define DC_CLEAN_INV ((void (*)(void *, u32))0x434028)   /* ARM: DCCIMVAC loop, 64-byte lines, IRQ-masked */
#define TOUCH_REC   0x03e035f0u    /* 22 hit-region records, stride 0x254 (pb1 0xa535f4) */
#define TOUCH_N     22
#define D_BASE      0x03dfce90u    /* pb1 drawing mirror (header + S2 copy) */
#define DISP_MODE   (0x01f600c8u + 0x197)   /* S+0x197 DISP. mode */

/* ---------------- state ---------------- */
static hud_elem E[HUD_MAX];
static int n_elem, installed;
static volatile u32 hlock;                /* compositor lock (LDREX/STREX): held by the GUI task across a whole swap */
static volatile u32 swaps;                /* incremented by the GUI task before it composes into a back buffer */
static volatile u32 hook_busy;
static int sync_on = 1;
static hud_stats ST;
static int cur_style = -1;
static volatile u32 suspended;            /* hud_suspend: NOVA's task is gone / NOVA stays out of the way */
static int gui_got;                       /* the GUI task holds hlock between hud_swap_begin and hud_swap_end */
#ifdef NOVA_G80
/* 21 Dec: the EV/ISO readout flashing in colour while a wheel turns. A one-buffer sprite (nbuf 1: the chip = EV/ISO
 * readout and messages, the SET tag, the tag column) is drawn IN PLACE by NOVA's task: cleared, drawn in the renderer's
 * 0xAARRGGBB words, and only at the very end turned into OSD words 0xRRGGBBAA (ovl.c draw_end). The swap hook (GUI
 * task, runs beside NOVA's task) copied the sprite whenever a swap came, also in the middle of that. Such a frame
 * carries a half-drawn readout read in the wrong byte order: the dark outline 0xff080808 becomes red ff with alpha 08,
 * so numerals get a red edge or are red shapes, and fields are missing. A wheel makes it likely: the readout is redrawn
 * every tick and the camera swaps all the time.
 * Now the task names the sprite it is about to redraw while it holds the compositor lock (no swap is composing then),
 * and a swap leaves that element alone: the buffer keeps the last complete sprite, the task writes the new one.
 * Read from the firmware, not yet measured on a camera (EVT_DIAG [2] / [3] does): the UI plane's source is programmed
 * only at mode set-up (pb1 0x942114, 0x943372) and after the swap of a full frame (0x9434fc -> 0x943150 -> AVIO
 * 0xf644a). The two swaps of a live-view frame (begin 0x9430c0, back 0x943404) only move the GPU's render target: the
 * camera draws that frame into the buffer that is on the scan-out, and what the hook writes at the second swap shows
 * at once. */
static hud_elem *volatile spr_busy;                                      /* the one-buffer sprite the task is redrawing now */
#ifndef EVT_DIAG
#define EVT_DIAG 0                           /* 21 Dec diag (ovl.c shows it; set both, or build with -DEVT_DIAG=1) */
#endif
#if EVT_DIAG
/* [0] swaps that met a sprite being redrawn (each one was a flash before); [1] times the camera's own ISO numerals had
 * to be dimmed again (= it repainted them); second swap of a live-view frame: [2] its buffer already was the plane's
 * source (the camera drew into the shown buffer), [3] it was not */
volatile u32 hud_evt[4];
#define EVT(i) (hud_evt[i]++)
#else
#define EVT(i) ((void)0)
#endif
#endif

/* ---------------- helpers ---------------- */
static int lock_try(void)
{
    u32 old, fail = 1;
    __asm volatile("ldrex %0, [%1]" : "=&r"(old) : "r"(&hlock) : "memory");
    if (old == 0) __asm volatile("strex %0, %2, [%1]" : "=&r"(fail) : "r"(&hlock), "r"(1u) : "memory");
    else __asm volatile("clrex" ::: "memory");
    if (fail) return 0;
    DMB(); return 1;
}
static void lock_rel(void) { DMB(); hlock = 0; DMB(); }

/* screen-surface record (pb1 0x963f3c): +0xe u16 index, +0x10/+0x14 buffer handles; displayed = 0x972e30 rule */
static u32 surf_rec(void)
{
    u32 s = p_peek32(SCRTAB + 0x2c);
    if (s < 0x03c00000u || s >= 0x03e14000u || (s & 3)) return 0;
    u32 a = p_peek32(s + 0x10) & ~0x10000000u, b = p_peek32(s + 0x14) & ~0x10000000u;
    if (!((a == OSD0 && b == OSD1) || (a == OSD1 && b == OSD0))) return 0;
    return s;
}
static u32 osd_front(void) { u32 s = surf_rec(); if (!s) return 0; return (p_peek16(s + 0xe) == 1 ? p_peek32(s + 0x10) : p_peek32(s + 0x14)) & ~0x10000000u; }
static u32 osd_back(void)  { u32 s = surf_rec(); if (!s) return 0; return (p_peek16(s + 0xe) == 1 ? p_peek32(s + 0x14) : p_peek32(s + 0x10)) & ~0x10000000u; }
static int bufidx(u32 fb) { return fb == OSD1; }

#define HASH0 0x811c9dc5u
/* hash + 'all transparent' test of a rect in an OSD buffer (cache lines cleaned+invalidated first) */
#ifdef NOVA_G80
static u32 under_mark;                                                   /* the current mark of the under elements */
u32 nat_bg(int x, int y);                                                /* ovl.c: the camera-drawn line/band word at an LCD pixel, or 0 */
static u32 dim_mark;                                                     /* 19 Dec: OSD word of the darkening the camera's GUI pass draws */
#define IS_MARK(v) ((v) && ((v) == under_mark || (v) == dim_mark))
static u32 over_bg(u32 v, u32 bg);
static u32 swap_t;                                                       /* tick of the last LCD OSD swap */
/* 19 Dec 2026: the EVF shows the whole 1024x768 OSD surface, the LCD its top-left 720x480. NOVA keeps its layout in
 * LCD pixels; with the EVF on (evf) every read and write goes through this scaler (x 64/45, y 8/5): LCD pixel (x, y)
 * covers EVF columns EX(x) .. EX(x+1)-1 and rows EY(y) .. EY(y+1)-1; reads take the block's top-left pixel. */
static int evf;
static int EX(int x) { return evf ? (x * 64 + 44) / 45 : x; }
static int EY(int y) { return evf ? (y * 8 + 4) / 5 : y; }
static u32 *PX(u32 fb, int x, int y) { return (u32 *)(fb + (u32)EY(y) * OSD_STRIDE + (u32)EX(x) * 4); }
#if SCREEN_GRAB
u32 hud_grab_front(void) { return evf ? 0 : osd_front(); }               /* LCD only: the EVF surface is scaled */
#endif
static void ev_inv(u32 fb, int x, int y, int w) { DC_CLEAN_INV(PX(fb, x, y), (u32)(EX(x + w) - EX(x)) * 4); }   /* the sampled EVF row */
static u32 evrow[SCR_W];                                                 /* gathered LCD row (writers hold the lock) */
static u32 *ev_get(u32 fb, int x, int y, int w)
{
    const u32 *q = PX(fb, x, y); int b0 = EX(x);
    ev_inv(fb, x, y, w);
    for (int i = 0; i < w; i++) evrow[i] = q[EX(x + i) - b0];
    return evrow;
}
static void ev_put(u32 fb, int x, int y, int w, const u32 *d)            /* LCD row d -> its EVF block */
{
    int X0 = EX(x), X1 = EX(x + w);
    for (int dy = EY(y); dy < EY(y + 1) && dy < 768; dy++) {
        u32 *q = (u32 *)(fb + (u32)dy * OSD_STRIDE);
        for (int dx = X0; dx < X1 && dx < 1024; dx++) q[dx] = d[dx * 45 / 64 - x];
        dcache_clean(q + X0, (u32)(X1 - X0) * 4);
    }
}
#endif
#ifdef NOVA_G80
#define YIELD_MS(e) 250u                                    /* 21 Dec: 1 s for the tag column made it worse (owner video): back to 250 ms */
#else
#define YIELD_MS(e) 250u
#endif
#ifdef NOVA_G80
/* 22 Dec (firmware: G80 pb1 0x942fce frame begin / 0x943394 present; GX80 0x9720e4 / 0x9724be): the camera draws a
 * live-view frame as swap (frame begin) -> draw -> swap (present). The picture lives in ONE buffer; the other one
 * (standby) is on the scan-out only while the camera draws and is not repainted: after the Rec Quality picker closed
 * it kept the picker's panel for seconds, unseen. The tag column judged that buffer at every frame-begin swap, gave
 * way, blinked and hopped. Now the standby buffer decides nothing for the column:
 *  - at a frame-begin swap it gets the displayed buffer's pixels in the column's rects (col_mirror), no ownership test;
 *  - while it is on the scan-out nothing is judged, written or placed (g80_standby);
 *  - the column never draws over a foreign pixel (no leftover rules; one exception: the 4:3 frame line, LN_X below), and
 *    gives way (hide, block, move) only to pixels that stay COL_HOLD_MS in presented frames (col_soft); until then it is
 *    just not drawn into that frame.
 * 22 Dec, later (owner videos, 120 fps: after power-on the EV/ISO readout showed for single frames only, about every 0.25 s
 * or a multiple of it, for 5 s after the camera's date line had left; then steady). The same fault, in the chip: at every
 * frame-begin swap it was judged against the standby buffer, which still held the start-up screen (the date line reaches
 * into the readout's rows), gave way for 250 ms and was erased from the picture buffer at the present swap; when the 250 ms
 * were over NOVA's task drew it again, for one frame. The chip (IS_MIR) now gets the first two rules of the column: mirrored
 * at the frame-begin swap, nothing judged or written while the standby buffer is on the scan-out. It still gives way at once
 * to a foreign pixel in a presented frame (no hold). */
#define IS_COL(e) ((e)->id == HUD_ID_LEFT && (e)->slot == HUD_SLOT_CHIP)
#define IS_MIR(e) (IS_COL(e) || (e)->id == HUD_ID_CHIP)
#define COL_HOLD_MS 300u
static volatile u32 g80_site, g80_inframe, g80_frame_t;
void hud_swap_site(int begin) { g80_site = begin ? 1u : 0u; }
static int g80_standby(void) { return g80_inframe && (u32)(p_ticks() - g80_frame_t) < 100u; }
static int col_soft(hud_elem *e, u32 now)                                /* 1 = foreign pixels, but not long enough to give way */
{
    static u32 t0, tl; static int on;
    if (!IS_COL(e)) return 0;
    if (!on || (u32)(now - tl) > 250u) { on = 1; t0 = now; }             /* first sighting (after a clean spell) */
    tl = now;
    if ((u32)(now - t0) < COL_HOLD_MS) return 1;
    on = 0; return 0;
}
static void box_copy(u32 dst, u32 src, int x, int y, int w, int h)       /* LCD rect, raw words (EVF: its block) */
{
    int X0 = EX(x), X1 = EX(x + w), Y0 = EY(y), Y1 = EY(y + h);
    if (X0 < 0 || Y0 < 0 || X1 > 1024 || Y1 > 768 || X1 <= X0) return;
    for (int r = Y0; r < Y1; r++) {
        const u32 *s = (const u32 *)(src + (u32)r * OSD_STRIDE) + X0; u32 *d = (u32 *)(dst + (u32)r * OSD_STRIDE) + X0; u32 n = (u32)(X1 - X0);
        DC_CLEAN_INV((void *)s, n * 4); DC_CLEAN_INV(d, n * 4);
        for (u32 i = 0; i < n; i++) d[i] = s[i];
        dcache_clean(d, n * 4);
    }
}
/* frame-begin swap: buffer b (standby) is about to cover for the displayed one while the camera draws: same pixels */
static void col_mirror(hud_elem *e, u32 fb, int b)
{
    int o = b ^ 1; u32 src = fb == OSD0 ? OSD1 : OSD0;
    if (e->bw[b] && !(e->bw[o] && e->bx[o] == e->bx[b] && e->by[o] == e->by[b] && e->bw[o] == e->bw[b] && e->bh[o] == e->bh[b]))
        box_copy(fb, src, e->bx[b], e->by[b], e->bw[b], e->bh[b]);       /* an old rect of ours there: now as on screen (no ghost) */
    if (e->bw[o]) box_copy(fb, src, e->bx[o], e->by[o], e->bw[o], e->bh[o]);
    e->bx[b] = e->bx[o]; e->by[b] = e->by[o]; e->bw[b] = e->bw[o]; e->bh[b] = e->bh[o]; e->bhash[b] = e->bhash[o]; e->bseq[b] = e->bseq[o]; e->bunk[b] = e->bunk[o];
}
/* 21 Dec, later (owner: the column at the screen's edge in 4:3 / open gate too, not right of the frame line). With a 4:3
 * picture on the LCD (rect 40..680) the camera's GUI pass draws a frame line one GUI unit left of the picture: LCD
 * x 38..39, every row, palette 0x3a = 0x6c6c6cff, opaque. Nothing else is drawn in the side bar (it is black because
 * there is no picture, not because of OSD pixels): camera diag "P 38,188 6c6c6cff" = x 4..37 empty, first pixel the
 * line. The line is static: the camera draws it with the screen and does not repaint a cleared piece (owner video: the
 * piece under a column drawn at 8,8 and erased stayed away); like the icons it lives in the picture buffer only.
 * For the column only, on the LCD only, that exact word in those two columns is background, like a guide mark:
 *  - it counts as free (placement) and as ours (ownership); any other word there, and that word in any other column,
 *    is the camera's as before: never drawn over (an icon across the line still keeps the column away);
 *  - where the line runs on next to the rect (ln_ctx: the row above or below it, never our own pixels, holds the word
 *    in both columns and not left or right of them), the two columns are written as sprite over line, and line where
 *    the sprite is transparent: also on an erase, which puts the covered piece back. No line next to the rect (16:9,
 *    3:2): written as before, nothing is ever made up. */
static int g80_lnx = 38;                                                 /* owner 21 Dec: 1:1 photo has its line near x 115: follows g80_find_line */
#define LN_X g80_lnx
#define LN_RGBA 0x6c6c6cffu
static int ln_x = -1;                                                    /* rows_write: LN_X = this call's rect lies on the line */
static int ln_li(const hud_elem *e, int x, int w) { return IS_COL(e) && !evf && x <= LN_X && LN_X + 2 <= x + w ? LN_X - x : -9; }   /* index of LN_X in the rect, or none */
static __attribute__((noinline)) int ln_own(u32 v, u32 sv) { return v == LN_RGBA || v == over_bg(sv, LN_RGBA); }   /* in a line column: the line, bare or under sprite word sv */
static __attribute__((noinline)) void ln_ctx(const hud_elem *e, u32 fb, int x, int y, int w, int h)   /* before rows_write (writers hold the lock); after it: ln_x = -1 */
{
    ln_x = -1;
    if (ln_li(e, x, w) < 0) return;
    for (int k = 0, r = y - 1; k < 2; k++, r = y + h) { if (r < 0 || r >= SCR_H) continue;
        u32 *p = (u32 *)(fb + (u32)r * OSD_STRIDE) + LN_X; DC_CLEAN_INV(p - 1, 16);
        if (p[0] == LN_RGBA && p[1] == LN_RGBA && p[-1] != LN_RGBA && p[2] != LN_RGBA) { ln_x = LN_X; return; } }
}
#endif
static u32 rect_hash(u32 fb, int x, int y, int w, int h, int *zero)
{
    u32 hsh = HASH0, any = 0;
#ifdef NOVA_G80
    if (evf) {
        for (int r = 0; r < h; r++) { ev_inv(fb, x, y + r, w);
            for (int i = 0; i < w; i++) { u32 v = *PX(fb, x + i, y + r); if (IS_MARK(v)) v = 0; any |= v; hsh = (hsh ^ v) * 0x01000193u; } }
        *zero = any == 0; return hsh;
    }
#endif
    for (int r = 0; r < h; r++) {
        u32 *p = (u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4);
        DC_CLEAN_INV(p, (u32)w * 4);
        for (int i = 0; i < w; i++) { u32 v = p[i];
#ifdef NOVA_G80
            if (IS_MARK(v)) v = 0;                                  /* under-drawn guide pixels: free for everyone */
#endif
            any |= v; hsh = (hsh ^ v) * 0x01000193u; }
    }
    *zero = any == 0; return hsh;
}
/* copy rows r0..r1 of a sprite (NULL = transparent) into the rect; returns the running hash of the words actually
 * written (same order as rect_hash), and ORs them into *any, so a torn one-buffer sprite still hashes correctly */
static u32 rows_write(u32 fb, int x, int y, int w, int r0, int r1, const u32 *src, u32 hsh, u32 *any, u32 solid)
{
    u32 a = 0;
#ifdef NOVA_G80
    int li = ln_x >= 0 ? ln_x - x : -9;                                                /* 21 Dec: the 4:3 frame line under the tag column (ln_ctx) */
    if ((under_mark || dim_mark || li >= 0) && !solid) {                               /* 19 Dec: guide pixels (the mark colour, drawn by the
                                           camera's GUI pass) stay where the sprite is transparent, and survive an erase */
        for (int r = r0; r < r1; r++) {
            u32 *d = evf ? ev_get(fb, x, y + r, w) : (u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4); const u32 *s = src ? src + r * w : 0;
            if (!evf) DC_CLEAN_INV(d, (u32)w * 4);
            for (int i = 0; i < w; i++) { u32 v = s ? s[i] : 0, o = d[i], bg = IS_MARK(o) ? o : nat_bg(x + i, y + r);
                if (!bg && (unsigned)(i - li) < 2u) {                       /* a line column: sprite over the line; the line shows / comes
                                           back where the sprite is transparent. Hashed as written (rect_hash reads the same words) */
                    v = v ? over_bg(v, LN_RGBA) : LN_RGBA; if (o != v) d[i] = v; a |= v; hsh = (hsh ^ v) * 0x01000193u; continue; }
                if (!v && bg) { if (o != bg) d[i] = bg; hsh = hsh * 0x01000193u; continue; }   /* the camera's line/band shows through */
                if (v && bg) v = over_bg(v, bg);                            /* premultiplied: sprite over the line/band */
                d[i] = v; a |= v; hsh = (hsh ^ v) * 0x01000193u; }
            if (evf) ev_put(fb, x, y + r, w, d); else dcache_clean(d, (u32)w * 4);
        }
        if (any) *any |= a;
        return hsh;
    }
    if (evf) {                                                           /* plain path on the EVF */
        for (int r = r0; r < r1; r++) {
            u32 *d = evrow;
            if (src) { const u32 *s = src + r * w; for (int i = 0; i < w; i++) { u32 v = s[i]; d[i] = v; a |= v; hsh = (hsh ^ v) * 0x01000193u; } }
            else if (solid) { for (int i = 0; i < w; i++) { d[i] = solid; hsh = (hsh ^ solid) * 0x01000193u; } a |= solid; }
            else for (int i = 0; i < w; i++) d[i] = 0;
            ev_put(fb, x, y + r, w, d);
        }
        if (any) *any |= a;
        return hsh;
    }
#endif
    for (int r = r0; r < r1; r++) {
        u32 *d = (u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4);
        if (src) { const u32 *s = src + r * w; for (int i = 0; i < w; i++) { u32 v = s[i]; d[i] = v; a |= v; hsh = (hsh ^ v) * 0x01000193u; } }
        else if (solid) { for (int i = 0; i < w; i++) { d[i] = solid; hsh = (hsh ^ solid) * 0x01000193u; } a |= solid; }   /* build 2: solid element (no sprite memory) */
        else for (int i = 0; i < w; i++) d[i] = 0;
        dcache_clean(d, (u32)w * 4);
    }
    if (any) *any |= a;
    return hsh;
}

#ifdef NOVA_G80
/* 18 Dec 2026: dim a native element in place (the camera's ISO, which NOVA's Smooth ISO makes a setting, not the real
 * ISO). OSD word 0xRRGGBBAA: colour scaled by k/256, alpha kept; empty pixels become a translucent box. undo = the
 * inverse (box -> empty, colour scaled back up). Returns the hash of the words written, like rows_write. */
#define DIM_BOX 0x00000078u
static u32 rows_dim(u32 fb, int x, int y, int w, int h, u32 k, int undo, u32 *any)
{
    u32 hsh = HASH0, a = 0;
    for (int r = 0; r < h; r++) {
        u32 *d = evf ? ev_get(fb, x, y + r, w) : (u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4);
        if (!evf) DC_CLEAN_INV(d, (u32)w * 4);
        for (int i = 0; i < w; i++) {
            u32 v = d[i], al = v & 255u, c[3];
            if (IS_MARK(v)) { hsh = hsh * 0x01000193u; continue; }      /* 19 Dec: the camera-drawn line/band stays (hashed as empty, like rect_hash) */
            if (undo && v == DIM_BOX) v = 0;
            else if (!undo && !al) v = DIM_BOX;
            else if (al) {
                for (int j = 0; j < 3; j++) { u32 q = (v >> (24 - 8 * j)) & 255u; q = undo ? q * 256u / k : q * k >> 8; c[j] = q > 255u ? 255u : q; }
                v = c[0] << 24 | c[1] << 16 | c[2] << 8 | al;
            }
            d[i] = v; a |= v; hsh = (hsh ^ v) * 0x01000193u;
        }
        if (evf) ev_put(fb, x, y + r, w, d); else dcache_clean(d, (u32)w * 4);
    }
    if (any) *any |= a;
    return hsh;
}
#endif

/* ---------------- visibility ---------------- */
static int hidden_reason_now(void)
{
    if (suspended) return HUD_HIDE_OFF;
    if (disp_owned()) return HUD_HIDE_MENU;                              /* NOVA's own menu owns the whole screen */
    if ((int)p_peek32(TVSCREEN) != -1) return HUD_HIDE_TV;
                /* HDMI/TV: different raster, not handled */
    if (p_peek32(UI_APP) != 1) return HUD_HIDE_APP;                      /* menu, Q.MENU, playback, popups */
    u16 scr = p_peek16(UI_SCREEN);
    if (scr != 0x1001) return HUD_HIDE_SCREEN;
    if (p_peek8(D_BASE) || p_peek8(D_BASE + 1) || p_peek8(D_BASE + 2) || p_peek16(D_BASE + 4) || p_peek16(D_BASE + 6) != 0x1001)
        return HUD_HIDE_SCREEN;                                          /* pb1 'plain live view' gate (0x9db852, 0x9e3790): no overlay/popup */
    if (p_peek8(DISP_MODE) == 10) return HUD_HIDE_SCREEN;                /* monitor-info black screen */
    if (p_peek16(UI_MSG) != 0) return HUD_HIDE_MESSAGE;                  /* firmware message/toast up */
    if (!surf_rec()) return HUD_HIDE_NOSURF;
    return HUD_HIDE_NONE;
}
int hud_hidden_reason(void) { return hidden_reason_now(); }
#ifdef NOVA_G80
static int pb_reason_k(u32 k)                                            /* 24 Dec: elements with pb set: 1 playback, 2 power-off "!" screen */
{
    extern int p_playback(void), p_off_screen(void);
    if (suspended) return HUD_HIDE_OFF;
    if (disp_owned()) return HUD_HIDE_MENU;
    if ((int)p_peek32(TVSCREEN) != -1) return HUD_HIDE_TV;
    if (k == 2 ? !p_off_screen() : !p_playback()) return HUD_HIDE_APP;
    if (!surf_rec()) return HUD_HIDE_NOSURF;
    return HUD_HIDE_NONE;
}
static int pb_reason(void) { return pb_reason_k(1); }
/* 24 Dec (power-off line, camera-verified): the sprite straight into both LCD OSD buffers, no ownership rules. NOVA task only */
void hud_blit_both(const u32 *spr, int x, int y, int w, int h)
{
    for (int b = 0; b < 2; b++) { u32 fb = b ? OSD1 : OSD0;
        for (int r = 0; r < h; r++) { u32 *d = (u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4); const u32 *s = spr + r * w;
            for (int i = 0; i < w; i++) d[i] = s[i];
            DC_CLEAN_INV(d, (u32)w * 4); } }
}
#define E_HIDE(e, h, hp) ((e)->pb ? ((e)->pb == 2 ? pb_reason_k(2) : (hp)) : (h))
#else
#define E_HIDE(e, h, hp) (h)
#endif

/* ---------------- compositing one element into one buffer (caller holds the lock if needed) ---------------- */
enum { OWN_FREE = 0, OWN_OURS, OWN_NATIVE };
/* who owns rect (x,y,w,h) of buffer b now: transparent, ours (unchanged since we wrote it), or a native element */
#ifdef NOVA_G80
/* 19 Dec: a pixel as rows_write leaves it: sprite word v over the camera's line/band word bg */
static u32 over_bg(u32 v, u32 bg)
{
    if (!v) return bg;
    if (!bg || (v & 0xffu) == 0xffu) return v;
    u32 k = 255u - (v & 0xffu), t = 0;
    for (int sh = 0; sh < 32; sh += 8) { u32 c = ((v >> sh) & 0xffu) + (((bg >> sh) & 0xffu) * k + 127u) / 255u; t |= (c > 255u ? 255u : c) << sh; }
    return t;
}
/* 19 Dec: the camera repaints its band over part of a readout when a value changes; what is left (band, empty, our own
 * pixels of either sprite buffer) is still ours to redraw at once. Any other pixel is the camera's: yield. */
static int only_ours(hud_elem *e, u32 fb, int x, int y, int w, int h)
{
    const u32 *s0 = e->spr[0], *s1 = e->spr[1]; int li = ln_li(e, x, w);
    for (int r = 0; r < h; r++) {
        const u32 *p = (const u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4);
        for (int i = 0; i < w; i++) { u32 v = evf ? *PX(fb, x + i, y + r) : p[i]; if (!v || IS_MARK(v)) continue;
            u32 bg = nat_bg(x + i, y + r);
            if (s0 && v == over_bg(s0[r * w + i], bg)) continue;
            if (s1 && v == over_bg(s1[r * w + i], bg)) continue;
            if (!bg && (unsigned)(i - li) < 2u && ln_own(v, s0[r * w + i])) continue;   /* the tag column (one sprite): the camera's 4:3
                                           frame line, bare or under our pixel (LN_X) */
            return 0; }
    }
    return 1;
}
#endif
static int owner(hud_elem *e, u32 fb, int b, int x, int y, int w, int h)
{
    int zero; u32 hs = rect_hash(fb, x, y, w, h, &zero);
    if (zero) return OWN_FREE;
    if (e->bunk[b] && e->bw[b] && e->bx[b] == x && e->by[b] == y && e->bw[b] == w && e->bh[b] == h) return OWN_OURS;
    if (e->bw[b] && e->bx[b] == x && e->by[b] == y && e->bw[b] == w && e->bh[b] == h && e->bhash[b] == hs) return OWN_OURS;
#ifdef NOVA_G80
    if (!e->lent && (((under_mark || dim_mark) && !e->under && !e->dimk) || IS_COL(e)) && w == e->w && h == e->h && only_ours(e, fb, x, y, w, h)) return OWN_OURS;
#endif
    return OWN_NATIVE;
}
/* erase what e left in buffer b, if it is still ours */
#ifdef NOVA_G80
/* under elements: clear only our own mark pixels (m1 now, m2 the mark last written there) */
static void under_clear(u32 fb, int x, int y, int w, int h, u32 m1, u32 m2)
{
    for (int r = 0; r < h; r++) {
        u32 *d = evf ? ev_get(fb, x, y + r, w) : (u32 *)(fb + (u32)(y + r) * OSD_STRIDE + (u32)x * 4); int ch = 0;
        if (!evf) DC_CLEAN_INV(d, (u32)w * 4);
        for (int i = 0; i < w; i++) { u32 v = d[i]; if (v && (v == m1 || v == m2)) { d[i] = 0; ch = 1; } }
        if (ch) { if (evf) ev_put(fb, x, y + r, w, d); else dcache_clean(d, (u32)w * 4); }
    }
}
#endif
static void erase_in(hud_elem *e, u32 fb, int b)
{
    if (!e->bw[b]) return;
#ifdef NOVA_G80
    if (e->under) { under_clear(fb, e->bx[b], e->by[b], e->bw[b], e->bh[b], e->under, e->bhash[b]); e->bw[b] = 0; e->bunk[b] = 0; return; }
#endif
    if (owner(e, fb, b, e->bx[b], e->by[b], e->bw[b], e->bh[b]) == OWN_OURS)
#ifdef NOVA_G80
        { if (e->dimk) rows_dim(fb, e->bx[b], e->by[b], e->bw[b], e->bh[b], e->dimk, 1, 0); else { ln_ctx(e, fb, e->bx[b], e->by[b], e->bw[b], e->bh[b]);
#endif
        rows_write(fb, e->bx[b], e->by[b], e->bw[b], 0, e->bh[b], 0, 0, 0, 0);
#ifdef NOVA_G80
        ln_x = -1; } }
#endif
    e->bw[b] = 0; e->bunk[b] = 0;
}
#ifdef NOVA_G80
static void dim_in(hud_elem *e, u32 fb, int b)     /* hook, or the task with the lock: dim once per native redraw */
{
    int o = owner(e, fb, b, e->x, e->y, e->w, e->h);
    if (o != OWN_NATIVE) { if (o == OWN_FREE) e->bw[b] = 0; return; }   /* nothing shown there / already dimmed */
    EVT(1);
    u32 any = 0, hs = rows_dim(fb, e->x, e->y, e->w, e->h, e->dimk, 0, &any);
    e->bx[b] = e->x; e->by[b] = e->y; e->bw[b] = e->w; e->bh[b] = e->h; e->bseq[b] = e->seq; e->bunk[b] = 0; e->bhash[b] = hs;
}
#endif
#ifdef NOVA_G80
/* 18 Dec: guide lines, darkening tiles and safe-area lines (id >= 20) step aside for NOVA's own readouts (id < 20:
 * ISO/EV tag, chip, Open gate tag, recording frame) where their rects overlap. Without this the two see each other as
 * native pixels and whichever was drawn first keeps the spot (a guide piece won over the Auto ISO readout). */
#define HUD_LOW_ID 20
static int hi_end;                                                       /* elements [0, hi_end) hold every id < 20 */
static int behind(const hud_elem *e)
{
    if (e->id < HUD_LOW_ID || e->under) return 0;                    /* 22 Dec: an under piece leaves holes pixel-wise (under_in);
                                           hidden whole it cut the bottom line beside the EV/ISO readout */
    for (int i = 0; i < hi_end; i++) { const hud_elem *f = &E[i];
        if (f->id >= HUD_LOW_ID || !f->want || !f->placed) continue;
        if (e->x < f->x + f->w && f->x < e->x + e->w && e->y < f->y + f->h && f->y < e->y + e->h) return 1; }
    return 0;
}
void hud_set_under_mark(u32 m) { under_mark = m; }
#ifdef NOVA_G80
u32 hud_peek(int x, int y)                /* 22 Dec: the OSD word on screen at LCD pixel (x, y) (EVF: its block), 0 = none */
{
    u32 fb = osd_front(); if (!fb || x < 0 || y < 0 || x >= SCR_W || y >= SCR_H) return 0;
    u32 *p = PX(fb, x, y); DC_CLEAN_INV(p, 4); return *p;
}
#endif
void hud_set_dim_mark(u32 m) { dim_mark = m; }
static int info_off;                                                     /* DISP "no info" view: info elements hide */
int hud_disp_mode(void) { return p_peek8(DISP_MODE); }
#define NOT_BEHIND(e) && !behind(e) && !(e->info && info_off)
#else
#define NOT_BEHIND(e)
#endif
#ifdef NOVA_G80
/* draw an under element into buffer b: its sprite pixels only where the OSD is empty or holds a mark of ours, never
 * inside a shown NOVA readout (id < 20, whose transparent pixels must stay empty for its own bookkeeping) */
static void under_in(hud_elem *e, u32 fb, int b, int show)
{
    if (e->bw[b] && (!show || e->bx[b] != e->x || e->by[b] != e->y || e->bw[b] != e->w || e->bh[b] != e->h)) erase_in(e, fb, b);
    if (!show) return;
    under_mark = e->under;
    int hx[8][4], nh = 0;
    for (int i = 0; i < hi_end && nh < 8; i++) { const hud_elem *f = &E[i]; if (f->id >= HUD_LOW_ID || f == e) continue;
        if (f->want && f->placed && !f->over && !(f->info && info_off) && e->x < f->x + f->w && f->x < e->x + e->w && e->y < f->y + f->h && f->y < e->y + e->h)
            { hx[nh][0] = f->x; hx[nh][1] = f->y; hx[nh][2] = f->x + f->w; hx[nh][3] = f->y + f->h; nh++; }
        if (nh < 8 && f->bw[b] && e->x < f->bx[b] + f->bw[b] && f->bx[b] < e->x + e->w && e->y < f->by[b] + f->bh[b] && f->by[b] < e->y + e->h)
            { hx[nh][0] = f->bx[b]; hx[nh][1] = f->by[b]; hx[nh][2] = f->bx[b] + f->bw[b]; hx[nh][3] = f->by[b] + f->bh[b]; nh++; } }
    u32 m = e->under, old = e->bw[b] ? e->bhash[b] : m; const u32 *s = e->spr[e->pub & 1];
    for (int r = 0; r < e->h; r++) {
        int y = e->y + r; u32 *d = evf ? ev_get(fb, e->x, y, e->w) : (u32 *)(fb + (u32)y * OSD_STRIDE + (u32)e->x * 4); int ch = 0;
        if (!evf) DC_CLEAN_INV(d, (u32)e->w * 4);
        for (int i = 0; i < e->w; i++) {
            u32 v = d[i]; int dm = dim_mark && v == dim_mark;             /* 22 Dec: the darkening: a line pixel goes over it, a
                                           transparent sprite pixel leaves it */
            if ((v & 255u) >= 16u && v != m && v != old && !dm) continue;   /* native or another element: it stays on top.
                                           (Almost) transparent pixels count as empty: in the clean DISP view the camera leaves
                                           invisible words where its exposure row was (seen 18 Dec: gaps in the bottom line) */
            u32 nv = s[r * e->w + i] ? m : 0; if (nv == v || (dm && !nv)) continue;
            int x = e->x + i, in = 0;
            for (int k = 0; k < nh; k++) if (x >= hx[k][0] && x < hx[k][2] && y >= hx[k][1] && y < hx[k][3]) { in = 1; break; }
            if (in && nv) continue;
            d[i] = nv; ch = 1;
        }
        if (ch) { if (evf) ev_put(fb, e->x, y, e->w, d); else dcache_clean(d, (u32)e->w * 4); }
    }
    e->bx[b] = e->x; e->by[b] = e->y; e->bw[b] = e->w; e->bh[b] = e->h; e->bseq[b] = e->seq; e->bunk[b] = 0; e->bhash[b] = m;
}
#endif
#ifdef NOVA_G80
/* 21 Dec diag (YDIAG): why the tag column gives way: the first pixel in its box that is neither empty, a mark, nor its
 * own sprite pixel; shown by ovl.c as a message */
#ifndef YDIAG
#define YDIAG 0
#endif
volatile u32 ydg_n, ydg_x, ydg_y, ydg_v, ydg_b, ydg_path, ydg_sp, pdg_n, pdg_x, pdg_y, pdg_lv;
static void ydiag(hud_elem *e, u32 fb, int b, int path)
{
#if YDIAG
    /* extent of the foreign pixels (any colour, none skipped): count, bounding box, the column's box, and whether the
     * other buffer holds the same word at the box's top-left (21 Dec, advisor: the first hit only moved row by row) */
    if (e->id != HUD_ID_LEFT) return;
    const u32 *s = e->spr[0]; u32 n = 0; int x0 = 9999, y0 = 9999, x1 = -1, y1 = -1; u32 v0 = 0;
    for (int r = 0; r < e->h; r++) {
        const u32 *p = (const u32 *)(fb + (u32)(e->y + r) * OSD_STRIDE + (u32)e->x * 4);
        for (int i = 0; i < e->w; i++) { u32 v = evf ? *PX(fb, e->x + i, e->y + r) : p[i]; if (!v || IS_MARK(v)) continue;
            if (s && v == over_bg(s[r * e->w + i], nat_bg(e->x + i, e->y + r))) continue;
            if (e->spr[1] && v == over_bg(e->spr[1][r * e->w + i], nat_bg(e->x + i, e->y + r))) continue;
            int X = e->x + i, Y = e->y + r; n++;
            if (Y < y0 || (Y == y0 && X < x0)) v0 = v;
            if (X < x0) x0 = X; if (Y < y0) y0 = Y; if (X > x1) x1 = X; if (Y > y1) y1 = Y; }
    }
    u32 same = 0;
    if (n) { u32 ob = fb == OSD0 ? OSD1 : OSD0; u32 *q = evf ? PX(ob, x0, y0) : (u32 *)(ob + (u32)y0 * OSD_STRIDE) + x0;
        DC_CLEAN_INV((void *)((u32)q & ~31u), 32); same = *q == v0; }
    ydg_v = n; ydg_x = n ? (u32)x0 | (u32)x1 << 16 : 0; ydg_y = n ? (u32)y0 | (u32)y1 << 16 : 0;
    ydg_sp = (u32)e->x | (u32)e->y << 16; ydg_b = (u32)b | (u32)e->h << 8 | same << 16; ydg_path = (u32)path; ydg_n++;
#else
    (void)e; (void)fb; (void)b; (void)path;
#endif
}
#define YDIAG_AT(e, fb, b, p) ydiag(e, fb, b, p)
#else
#define YDIAG_AT(e, fb, b, p)
#endif
/* hook path: whole element in one go (GPU idle, buffer not displayed) */
static void compose_in(hud_elem *e, u32 fb, int b, u32 now)
{
#ifdef NOVA_G80
    if (e->under) { under_in(e, fb, b, e->want && e->placed); return; }
#endif
    int show = e->want && e->placed && (int)(now - e->yield_until) >= 0 NOT_BEHIND(e);
    if (e->bw[b] && (!show || e->bx[b] != e->x || e->by[b] != e->y || e->bw[b] != e->w || e->bh[b] != e->h)) erase_in(e, fb, b);
    if (!show) return;
#ifdef NOVA_G80
    if (e->dimk) { dim_in(e, fb, b); return; }
#endif
    int o = owner(e, fb, b, e->x, e->y, e->w, e->h);
    if (o == OWN_NATIVE && !e->force) {
#ifdef NOVA_G80
        if (col_soft(e, now)) { e->bw[b] = 0; return; }                  /* not in this frame; no giving way yet */
#endif
        YDIAG_AT(e, fb, b, 1); e->yield_until = now + YIELD_MS(e); e->n_yield++; ST.yields++; e->bw[b] = 0; return; }
#ifdef NOVA_G80
    if (o == OWN_FREE && e->over) { e->bw[b] = 0; return; }
#endif
    u32 k = e->pub & 1; const u32 *s = e->spr[k];
    u32 sq = e->seq;
#ifdef NOVA_G80
    ln_ctx(e, fb, e->x, e->y, e->w, e->h);
#endif
    u32 any = 0, hs = rows_write(fb, e->x, e->y, e->w, 0, e->h, e->solid ? 0 : s, HASH0, &any, e->solid);
#ifdef NOVA_G80
    ln_x = -1;
#endif
    e->bx[b] = e->x; e->by[b] = e->y; e->bw[b] = e->w; e->bh[b] = e->h; e->bseq[b] = sq; e->bunk[b] = 0;
    e->bhash[b] = hs;
    if (!any) e->bw[b] = 0;                                              /* fully transparent sprite: nothing of ours there */
}

#ifdef NOVA_G80
/* 22 Dec 2026, later (owner photos: gaps in the darkening on the camera's slimmed recording screen). There the camera's GUI
 * pass draws no darkening and NOVA drew its own as solid tiles: a tile gives way as a whole to a camera icon in its rect and
 * to a NOVA readout next to it (behind), so whole tiles were missing around the tag column, the level gauge and the
 * remaining time. Now NOVA does what the camera's pass does, with the same rectangles and the same OSD word (dim_mark): the
 * word goes into every EMPTY pixel of the rectangles (alpha < 16, as under_in), nothing else is touched. Camera icons stay
 * on top pixel-exact; NOVA's readouts treat the word as they do the camera's band (IS_MARK: free, kept where their sprite
 * is transparent, put back on an erase through nat_bg), so nothing gives way to it.
 * Cost (Smooth ISO must stay smooth): only in the swap hook (GUI task, IRQs on), never in NOVA's task with IRQs off. One
 * read pass over the rectangles for each presented frame (the camera clears what it redraws); the standby buffer, which
 * the camera does not draw in, four times a second (FILL_STBY_MS: should the camera repaint it after all, the darkening
 * is back within that time). Off (n 0) in the camera's own mode: no cost at all. */
#define FILL_STBY_MS 250u
#define FILL_MAX 8
static short fl_r[FILL_MAX][4], fl_or[FILL_MAX][4];                      /* LCD px {x0, y0, x1, y1}; the list before (to clear) */
static int fl_n, fl_on; static u32 fl_w, fl_ow;
static u8 fl_clr[2], fl_done[2]; static u32 fl_t[2];
/* NOVA task: a fill is set and a buffer has not had it yet (no swap came since) */
int hud_fill_pending(void) { return fl_n && !(fl_done[0] && fl_done[1]); }
void hud_set_fill(short (*r)[4], int n, u32 word, int keep)              /* the caller holds hud_lock */
{
    if (n > FILL_MAX) n = FILL_MAX; if (!word || n < 0) n = 0;
    int same = n == fl_n && (!n || word == fl_w);
    for (int i = 0; same && i < n; i++) for (int j = 0; j < 4; j++) if (r[i][j] != fl_r[i][j]) same = 0;
    if (same) return;
    if (fl_n && !keep) { for (int i = 0; i < fl_n; i++) for (int j = 0; j < 4; j++) fl_or[i][j] = fl_r[i][j];
        fl_on = fl_n; fl_ow = fl_w; fl_clr[0] = fl_clr[1] = 1; }
    for (int i = 0; i < n; i++) for (int j = 0; j < 4; j++) fl_r[i][j] = r[i][j];
    fl_n = n; fl_w = word; fl_done[0] = fl_done[1] = 0;
}
/* clear 0: word w into the empty pixels of the rects; 1: the pixels that hold w become empty */
static void fill_pass(u32 fb, short (*r)[4], int n, u32 w, int clear)
{
    int W = evf ? 1024 : SCR_W, H = evf ? 768 : SCR_H;
    for (int k = 0; k < n; k++) {
        int X0 = EX(r[k][0]), Y0 = EY(r[k][1]), X1 = EX(r[k][2]), Y1 = EY(r[k][3]);
        if (X0 < 0) X0 = 0; if (Y0 < 0) Y0 = 0; if (X1 > W) X1 = W; if (Y1 > H) Y1 = H;
        if (X1 <= X0) continue;
        u32 nx = (u32)(X1 - X0);
        for (int y = Y0; y < Y1; y++) {
            u32 *d = (u32 *)(fb + (u32)y * OSD_STRIDE) + X0; int ch = 0;
            DC_CLEAN_INV(d, nx * 4);
            if (clear) { for (u32 i = 0; i < nx; i++) if (d[i] == w) { d[i] = 0; ch = 1; } }
            else for (u32 i = 0; i < nx; i++) { u32 v = d[i]; if ((v & 255u) < 16u && v != w) { d[i] = w; ch = 1; } }
            if (ch) dcache_clean(d, nx * 4);
        }
    }
}
void hud_lend(hud_elem *e)
{
    if (!e || e->lent) return;                                           /* lent already (a menu frame after a menu frame) */
    u32 irq; hud_lock(&irq); e->lent = 1; e->dirty = 1; hud_unlock(irq);
}
#endif
static int any_shown(int b)
{
#ifdef NOVA_G80
    if (fl_n || fl_clr[b]) return 1;
#endif
    for (int i = 0; i < n_elem; i++) if (E[i].want || E[i].bw[b] || E[i].bw[b ^ 1]) return 1;
    return 0;
}
/* ---------------- swap-funnel hooks (GUI task, called by disp.c around EVERY real buffer exchange) ----------------
 * hud_swap_begin(back): back = the LCD buffer about to be shown (0 = TV surface or unknown: lock only). Takes the
 * compositor lock and keeps it until hud_swap_end, so NOVA's task never writes a buffer while it changes role. */
void hud_swap_begin(u32 fb)
{
    ST.presents++;
    gui_got = 0;
    if (!installed) return;
    for (u32 i = 0; i < 200000u && !(gui_got = lock_try()); i++) ;     /* the task holds it only with IRQs off, < 0.2 ms */
    if (!gui_got) ST.skipped_nolock++;
    hook_busy = 1; swaps++; DMB();
    if (!fb || (fb != OSD0 && fb != OSD1)) return;
    ST.swaps++;
    int b = bufidx(fb); ST.last_back = fb;
#ifdef NOVA_G80
    swap_t = p_ticks();
#if EVT_DIAG
    if (g80_inframe && !g80_site) EVT((p_peek32(SHADOW_D) & ~0x10000000u) == fb ? 2 : 3);
#endif
    int begin = (int)g80_site; g80_site = 0; g80_inframe = (u32)begin; g80_frame_t = swap_t;
#endif
    if (!any_shown(b)) return;                                           /* nothing of ours: leave the frame alone, no GPU wait */
    u32 t0 = p_ticks();
    if (sync_on) ((u32 (*)(void))EGL_WAIT_CLIENT)();                     /* GPU has finished the back buffer */
    u32 ts = p_ticks() - t0; if (ts > ST.sync_ms_max) ST.sync_ms_max = ts;
    int hide0 = hidden_reason_now(); ST.hidden_reason = (u32)hide0;
#ifdef NOVA_G80
    int hidep = 0; for (int i = 0; i < n_elem; i++) if (E[i].pb == 1) { hidep = pb_reason(); break; }
#else
    int hidep = 0;
#endif
    u32 now = p_ticks();
    for (int i = 0; i < n_elem; i++) {
        hud_elem *e = &E[i]; int hide = E_HIDE(e, hide0, hidep);
#ifdef NOVA_G80
        if (begin && IS_MIR(e)) { col_mirror(e, fb, b); continue; }
        if ((e == spr_busy || e->lent) && !hide) { EVT(0); continue; }  /* its sprite is half drawn / lent out: this buffer keeps what it has (hidden: erased as ever) */
#endif
        if (hide) { if (e->bw[b]) erase_in(e, fb, b); continue; }
        compose_in(e, fb, b, now);
    }
    int hide = hide0;
#ifdef NOVA_G80
    if (fl_clr[b]) { fl_clr[b] = 0; fill_pass(fb, fl_or, fl_on, fl_ow, 1); }
    if (hide) fl_done[0] = fl_done[1] = 0;                               /* another screen: the camera repaints both buffers */
    else if (fl_n && (!begin || !fl_done[b] || (u32)(now - fl_t[b]) >= FILL_STBY_MS)) { fill_pass(fb, fl_r, fl_n, fl_w, 0); fl_done[b] = 1; fl_t[b] = now; }
#endif
    DSB();
    if (hide) ST.skipped_hidden++; else ST.composed++;
    ST.hook_us_last = (p_ticks() - t0) * 1000u;
}
void hud_swap_end(u32 new_front)
{
    if (new_front) ST.last_front = new_front;
    hook_busy = 0; DMB();
    if (gui_got) { gui_got = 0; lock_rel(); }
}
/* disp.c copied buffer src over dst (GUI task, inside begin/end): dst now holds exactly what we wrote into src */
void hud_buffer_copied(u32 dst, u32 src)
{
    if ((dst != OSD0 && dst != OSD1) || (src != OSD0 && src != OSD1) || dst == src) return;
    int d = bufidx(dst), s2 = bufidx(src);
    for (int i = 0; i < n_elem; i++) { hud_elem *e = &E[i];
        e->bx[d] = e->bx[s2]; e->by[d] = e->by[s2]; e->bw[d] = e->bw[s2]; e->bh[d] = e->bh[s2]; e->bhash[d] = e->bhash[s2]; e->bseq[d] = e->bseq[s2]; e->bunk[d] = e->bunk[s2]; }
}
/* NOVA overwrote buffer fb completely (menu): nothing of ours is there any more */
void hud_buffer_lost(u32 fb)
{
    if (fb != OSD0 && fb != OSD1) return;
    int b = bufidx(fb);
    for (int i = 0; i < n_elem; i++) { E[i].bw[b] = 0; E[i].bunk[b] = 0; }
}
/* compat for the emulator test of the pre-night-4 harness: one present = one swap of the LCD back buffer */
void hud_present_hook(void) { hud_swap_begin(osd_back()); hud_swap_end(0); }

/* ---------------- task path: write a changed element into the displayed buffer ---------------- */
#define CHUNK_ROWS 16
/* night 4: the GUI task now holds the lock across a whole swap (possibly milliseconds while the GPU finishes), so the
 * task never spins long with IRQs off: bounded tries, then give up for this tick (counted) */
static int task_lock(u32 *irq)
{
    *irq = irq_lock();
    for (int i = 0; i < 4000; i++) if (lock_try()) return 1;
    irq_restore(*irq); ST.task_lock_fail++; return 0;
}
static void cut(hud_elem *e, int b)        /* a swap interrupted our write into buffer b (task holds no lock here) */
{
    u32 irq; while (!task_lock(&irq)) dly_tsk(1);
    e->bx[b] = e->x; e->by[b] = e->y; e->bw[b] = e->w; e->bh[b] = e->h; e->bunk[b] = 1; e->bseq[b] = 0;
    lock_rel(); irq_restore(irq);
}
static void task_write(hud_elem *e, u32 now)
{
    u32 fb = osd_front(); if (!fb) return;
    if ((p_peek32(SHADOW_D) & ~0x10000000u) != fb) { ST.front_mismatch++; return; }   /* scan-out is not where we think: write nothing */
    int b = bufidx(fb);
#ifdef NOVA_G80
    if (IS_MIR(e) && g80_standby()) return;                              /* the standby buffer is shown: the present swap composes */
#endif
#ifdef NOVA_G80
    int show = e->want && e->placed && !(e->pb ? pb_reason_k(e->pb) : hidden_reason_now()) && (int)(now - e->yield_until) >= 0 NOT_BEHIND(e);
#else
    int show = e->want && e->placed && !hidden_reason_now() && (int)(now - e->yield_until) >= 0 NOT_BEHIND(e);
#endif
    u32 s0 = swaps;
    if (hook_busy) return;                                               /* the hook will (re)compose this frame */
#ifdef NOVA_G80
    /* under2: only into a frame the camera has stopped drawing (no swap for 150 ms); while it redraws, the swap hook
     * adds the lines to each finished frame. Writing the shown frame every tick fought the camera's own redraws
     * (it clears an icon's area, NOVA refilled the line: flicker, ISO numerals covered) */
    if (e->under) { if ((u32)(now - swap_t) < 150u) return;
        u32 irq; if (!task_lock(&irq)) return;                           /* small (<= 72x2 / 4x60): one go under the lock */
        if (swaps == s0 && osd_front() == fb) under_in(e, fb, b, show);
        lock_rel(); irq_restore(irq); return; }
#endif
    /* 1. erase a stale rect of ours in the front buffer (moved / hidden) */
    if (e->bw[b] && (!show || e->bx[b] != e->x || e->by[b] != e->y || e->bw[b] != e->w || e->bh[b] != e->h)) {
        u32 irq; if (!task_lock(&irq)) return;
        if (swaps == s0 && osd_front() == fb) erase_in(e, fb, b);
        lock_rel(); irq_restore(irq);
    }
    if (!show) return;
#ifdef NOVA_G80
    if (e->lent) return;                                                 /* no sprite to read: the buffer keeps what it has */
    if (e->dimk) { u32 irq; if (!task_lock(&irq)) return;              /* one go under the lock: a cut dim would dim twice */
        if (swaps == s0 && osd_front() == fb) dim_in(e, fb, b);
        lock_rel(); irq_restore(irq); return; }
#endif
    if (e->bw[b] && e->bseq[b] == e->seq && e->bx[b] == e->x && e->by[b] == e->y) return;   /* already current */
    /* 2. ownership check (read-only, no lock: the hook never writes the displayed buffer) */
    int o = owner(e, fb, b, e->x, e->y, e->w, e->h);
    if (o == OWN_NATIVE && !e->force) {
#ifdef NOVA_G80
        if (col_soft(e, now)) return;
#endif
        YDIAG_AT(e, fb, b, 2); e->yield_until = now + YIELD_MS(e); e->n_yield++; ST.yields++; return; }
#ifdef NOVA_G80
    if (o == OWN_FREE && e->over) return;
#endif
    if (swaps != s0) return;
    /* 3. write in chunks; each chunk under the lock with IRQs off; abort if a swap happened */
    u32 k = e->pub & 1; const u32 *s = e->spr[k]; u32 sq = e->seq, hs = HASH0, any = 0;
    for (int r = 0; r < e->h; r += CHUNK_ROWS) {
        int r1 = r + CHUNK_ROWS < e->h ? r + CHUNK_ROWS : e->h;
        u32 irq; if (!task_lock(&irq)) { if (r) cut(e, b); return; }
        int ok = swaps == s0 && osd_front() == fb;
#ifdef NOVA_G80
        if (ok) ln_ctx(e, fb, e->x, e->y, e->w, e->h);
#endif
        if (ok) hs = rows_write(fb, e->x, e->y, e->w, r, r1, e->solid ? 0 : s, hs, &any, e->solid);
#ifdef NOVA_G80
        ln_x = -1;
#endif
        lock_rel(); irq_restore(irq);
        if (!ok) { if (r) cut(e, b); return; }   /* buffer became the back buffer mid-element: 'ours, hash unknown'; the next hook rewrites it */
    }
    u32 irq; while (!task_lock(&irq)) dly_tsk(1);
    if (swaps == s0) {
        e->bx[b] = e->x; e->by[b] = e->y; e->bw[b] = e->w; e->bh[b] = e->h; e->bseq[b] = sq;
        e->bhash[b] = hs;
        if (!any) e->bw[b] = 0;
        e->bunk[b] = 0; ST.task_writes++;
    } else { e->bx[b] = e->x; e->by[b] = e->y; e->bw[b] = e->w; e->bh[b] = e->h; e->bunk[b] = 1; e->bseq[b] = 0; }   /* same as cut(), lock already held */
    lock_rel(); irq_restore(irq);
}

/* ---------------- layout (map/native-overlays.md §3) ---------------- */
#define S_BASE   0x01f600c8u       /* settings working copy S */
#define S2_BASE  0x01f5d0c8u       /* UI/camera working struct S2 */
/* DISP. mode S+0x197: 1 info, 3 info+hist, 0 none, 12/13 info+gauge(+hist), 11 gauge, 10 black */
#define IMG_TAB  0x03dfc1acu       /* image rects {y0,y1,x0,x1} logical, LCD monitor style; 0x9f4888 */
typedef struct { short x, y, w, h; } box;
/* native element bands, info on, monitor style, px (layout table pb1 0xb50cca, decoded in tmp/dayHUD/layout/) */
static const box NB_INFO[] = {
    {   8,   8, 706,  54 },             /* row 1: mode, stabiliser, metering, AF area, ..., battery */
    { 100,  62, 468,  54 },             /* row 2 */
    { 560,  62, 152,  54 },             /* row 2 right (type 6 elements) */
    {   8, 116,  64, 108 },             /* left column */
    { 648, 170,  64,  54 },             /* right mid (element 66) */
    {   0, 328, 112,  92 },             /* bottom-left stack incl. touch icon (touch record 0x1037) */
    { 160, 344, 400,  56 },             /* centre band above the bottom row: messages / exposure meter / dial guide (extent G) */
    { 584, 310, 120, 108 },             /* right column, right-aligned at 704 (width G) */
    {   8, 436, 704,  40 },             /* bottom row: Tv, Av, EC, ISO ... */
};
static const box NB_GAUGE = { 232, 216, 256, 48 };   /* level gauge around the image centre (extent G) */
/* default slot positions (first free candidate wins; then 8-px slides) */
typedef struct { short x, y; } pos;
static const pos C_AUDIO_MOVIE[] = { { 208, 404 }, { 608, 224 } };
static const pos C_AUDIO_PHOTO[] = { { 608, 224 }, { 208, 404 } };
#ifndef NOVA_G80                                          /* G80: g80_chip_place */
static const pos C_CHIP_INFO[]   = { { 208, 120 }, { 208, 224 } };
static const pos C_CHIP_NOINFO[] = { { 208,   8 }, { 208, 120 } };
#endif
static const pos C_SCOPE[]       = { { 384, 116 }, { 384,   8 }, { 208, 224 } };

int hud_style(void)
{
    if (p_peek32(UI_APP) != 1 || p_peek16(UI_SCREEN) != 0x1001) return 0;
    int st = HUD_ST_LIVE, m = p_peek8(DISP_MODE);
    if (m == 0 || m == 10 || m == 11) st |= HUD_ST_INFO_OFF;
    if (m == 11 || m == 12 || m == 13) st |= HUD_ST_GAUGE;
    if (m == 3 || m == 13) st |= HUD_ST_HIST;
#ifdef NOVA_G80
    if (m == 14) st |= HUD_ST_INFO_OFF | HUD_ST_HIST;                    /* G80-only view (18 Dec): no info + histogram */
#endif
    if (m == 10) return 0;                                               /* monitor-info black screen: no live view */
#ifdef NOVA_G80
    u8 mode = p_peek8(S2_BASE + 0x3c0);                                 /* port13 G80: S2 mode field moved (+0x78) */
#else
    u8 mode = p_peek8(S2_BASE + 0x348);
#endif
    if (mode == 0x27 || mode == 0x34 || mode == 0x49) st |= HUD_ST_MOVIE;
#ifdef NOVA_G80
    if (p_peek8(S2_BASE + 0x449) || p_peek8(S2_BASE + 0x973)) st |= HUD_ST_REC;   /* port13 G80: fields moved (gx80_state.h ST_S2_REC) */
#else
    if (p_peek8(S2_BASE + 0x3d1) || p_peek8(S2_BASE + 0x8f7)) st |= HUD_ST_REC;
#endif
    if (p_peek8(S2_BASE + 0x24)) st |= HUD_ST_LVF;
    if (p_peek8(S_BASE + ((st & HUD_ST_LVF) ? 0x1c1 : 0x1c2)) == 0) st |= HUD_ST_VF_STYLE;
    return st;
}
#ifdef NOVA_G80
static void image_rect_lcd(int *x0, int *y0, int *x1, int *y1);
void hud_image_rect(int *x0, int *y0, int *x1, int *y1)                 /* in LCD pixels; on the EVF those that map onto its image */
{
    image_rect_lcd(x0, y0, x1, y1);
    if (!evf) return;
    int w = *x1 - *x0, h = *y1 - *y0, W, H;                              /* both panels have square pixels: same aspect, fitted to 1024x768 */
    if (w * 3 >= h * 4) { W = 1024; H = 1024 * h / w; } else { H = 768; W = 768 * w / h; }
    int X0 = (1024 - W) / 2, Y0 = (768 - H) / 2;
    *x0 = X0 * 45 / 64; *x1 = (X0 + W) * 45 / 64; *y0 = Y0 * 5 / 8; *y1 = (Y0 + H) * 5 / 8;
}
static void image_rect_lcd(int *x0, int *y0, int *x1, int *y1)
#else
void hud_image_rect(int *x0, int *y0, int *x1, int *y1)
#endif
{
#ifdef NOVA_G80
    { extern int og_is24(void); extern int og_fps(void); if (og_is24()) {   /* open gate: the 4:3 frame (LCD, step 2); 30p test: 3:2 */
        { extern int og_mode4(void); if (og_fps() == 30 && og_mode4()) { *x0 = 40; *y0 = 0; *x1 = 680; *y1 = 480; return; } }
        if (og_fps() == 30) { *x0 = 0; *y0 = 0; *x1 = 720; *y1 = 480; return; }
        *x0 = 40; *y0 = 0; *x1 = 680; *y1 = 480; return; } }
    { extern int k4_active(void), p_creative_video(void);                 /* 24 Dec (owner): 16:9 full width / recording: the 16:9 frame; */
      if (k4_active() || p_recording() || p_creative_video()) { *x0 = 0; *y0 = 38; *x1 = 720; *y1 = 442; return; } }   /* Creative Video
                                                                              without a running open gate set shows 16:9 whatever the
                                                                              photo Aspect Ratio says (owner: 3:2 drew a 3:2 guide) */
#endif
    u16 asp = p_peek16(S2_BASE + 0x67c);                                 /* 0x100 4:3, 0x200 3:2, 0x300 16:9, 0x400 1:1 */
    switch (asp) {                                                       /* monitor style (px, from the table at 0x3dfc1ac) */
    case 0x200: *x0 = 0;   *y0 = 0;  *x1 = 720; *y1 = 480; break;
    case 0x300: *x0 = 0;   *y0 = 38; *x1 = 720; *y1 = 442; break;
    case 0x400: *x0 = 120; *y0 = 0;  *x1 = 600; *y1 = 480; break;
    default:    *x0 = 40;  *y0 = 0;  *x1 = 680; *y1 = 480; break;
    }
}
static int touch_boxes(int *xywh, int max)
{
    int n = 0;
#ifdef NOVA_G80
    (void)xywh; (void)max; return n;          /* port13: TOUCH_REC (native hit regions) not mapped on G80: no yield boxes */
#endif
    for (int i = 0; i < TOUCH_N && n < max; i++) {
        u32 r = TOUCH_REC + (u32)i * 0x254;
        u16 grp = p_peek16(r), code = p_peek16(r + 2); u8 cnt = p_peek8(r + 4);
        if (grp == 0xffff || cnt > 48) continue;
        if (code == 0x1001) continue;                                    /* the touch-AF area = the live-view image itself */
        for (int k = 0; k < cnt && n < max; k++) {
            int x0 = p_peek16(r + 6 + 8 * (u32)k), y0 = p_peek16(r + 8 + 8 * (u32)k), x1 = p_peek16(r + 10 + 8 * (u32)k), y1 = p_peek16(r + 12 + 8 * (u32)k);
            if (x1 < x0 || y1 < y0 || x1 > 360 || y1 > 240) continue;     /* logical 360x240, inclusive; the tabs end at x1 = 360 */
            if ((x1 - x0) >= 300 && (y1 - y0) >= 200) continue;
            xywh[4 * n] = x0 * 2; xywh[4 * n + 1] = y0 * 2; xywh[4 * n + 2] = (x1 - x0 + 1) * 2; xywh[4 * n + 3] = (y1 - y0 + 1) * 2; n++;
        }
    }
    return n;
}
int hud_native_boxes(int *xywh, int max)
{
    int st = hud_style(), n = 0;
    if (!(st & HUD_ST_INFO_OFF))
        for (int i = 0; i < (int)(sizeof NB_INFO / sizeof NB_INFO[0]) && n < max; i++, n++) {
            xywh[4 * n] = NB_INFO[i].x; xywh[4 * n + 1] = NB_INFO[i].y; xywh[4 * n + 2] = NB_INFO[i].w; xywh[4 * n + 3] = NB_INFO[i].h;
        }
    if ((st & HUD_ST_GAUGE) && n < max) { xywh[4 * n] = NB_GAUGE.x; xywh[4 * n + 1] = NB_GAUGE.y; xywh[4 * n + 2] = NB_GAUGE.w; xywh[4 * n + 3] = NB_GAUGE.h; n++; }
    return n + touch_boxes(xywh + 4 * n, max - n);                       /* native histogram (0x102f), touch icon, tabs */
}
static int overlap(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh) { return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah; }
static int nb[4 * 32], nbn;
static int free_at(hud_elem *self, int x, int y, int w, int h)
{
    if (x < 0 || y < 0 || x + w > SCR_W || y + h > SCR_H) return 0;
    for (int i = 0; i < nbn; i++) if (overlap(x, y, w, h, nb[4 * i], nb[4 * i + 1], nb[4 * i + 2], nb[4 * i + 3])) return 0;
    for (int i = 0; i < n_elem; i++) if (&E[i] != self && E[i].placed && E[i].slot != HUD_SLOT_FIXED && overlap(x, y, w, h, E[i].x, E[i].y, E[i].w, E[i].h)) return 0;
    return 1;
}
int hud_rect_free(int x, int y, int w, int h) { nbn = hud_native_boxes(nb, 32); return free_at(0, x, y, w, h); }
#ifdef NOVA_G80
/* port13 G80: the native layout is not the GX80's (NB_INFO): the chip goes to the highest free spot in the top centre,
 * judged by the pixels of the displayed OSD buffer with a 4 px margin (our own chip pixels count as free; every other
 * pixel, native or NOVA, as taken), and is re-placed while it is shown (g80_chip_tick). No spot: not shown. */
static int g80_lx0 = -1, g80_lx1 = -1;
/* 21 Dec (owner: tags at the screen's edge): the camera draws a thin light line down the edge of a 4:3 frame (x 38..39);
 * find it in rows 90 / 160 / 230. Later 21 Dec: the tag column sits on that line (LN_X: exactly that word in those columns is
 * its background); this search only serves the second candidate, just right of a line the column may not cover (another
 * colour or place: the draw step yields to any other camera pixel). Light = any of r/g/b >= 0x40 (OSD = RGBA) */
static int g80_light(u32 v) { return v && !IS_MARK(v) && ((v >> 24) >= 0x40 || ((v >> 16) & 0xff) >= 0x40 || ((v >> 8) & 0xff) >= 0x40); }
static void g80_find_line(u32 fb)
{
    static const short ry[3] = { 90, 160, 230 }; u32 *row[3];
    for (int k = 0; k < 3; k++) { row[k] = (u32 *)(fb + (u32)ry[k] * OSD_STRIDE); if (evf) ev_inv(fb, 0, ry[k], 168); else DC_CLEAN_INV(row[k], 168 * 4); }
    g80_lx0 = g80_lx1 = -1;
    for (int x = 4; x < 160; x++) {                                     /* 1:1 photo: the line sits near x 115 */
        int line = 1;
        for (int k = 0; k < 3 && line; k++) {
            u32 a = evf ? *PX(fb, x, ry[k]) : row[k][x], b = evf ? *PX(fb, x + 4, ry[k]) : row[k][x + 4];
            line = g80_light(a) && !g80_light(b);
        }
        if (line) { if (g80_lx0 < 0) g80_lx0 = x; g80_lx1 = x; }
        else if (g80_lx0 >= 0) break;
    }
    if (g80_lx0 >= 0 && g80_lx1 - g80_lx0 > 3) g80_lx0 = g80_lx1 = -1;   /* thin lines only */
    if (g80_lx0 >= 0 && g80_lx1 == g80_lx0 + 1 && (evf ? *PX(fb, g80_lx0, ry[0]) : row[0][g80_lx0]) == LN_RGBA) g80_lnx = g80_lx0;   /* the
                                            line the column may sit on (LN_X); kept when not seen (it may be under the column) */
}
static int g80_px_free(hud_elem *self, u32 fb, int x, int y, int w, int h)
{
    int x0 = x - 4, y0 = y - 4, x1 = x + w + 4, y1 = y + h + 4, b = bufidx(fb);
    if (x0 < 0 || y0 < 0 || x1 > SCR_W || y1 > SCR_H) return 0;
    int lc = ln_li(self, x0, x1 - x0) < 0 ? -9 : LN_X;                  /* the tag column: the 4:3 frame line is free (LN_X) */
    for (int r = y0; r < y1; r++) {
        u32 *p = (u32 *)(fb + (u32)r * OSD_STRIDE);
        if (evf) ev_inv(fb, x0, r, x1 - x0); else DC_CLEAN_INV(p + x0, (u32)(x1 - x0) * 4);
        for (int i = x0; i < x1; i++) { u32 pv = evf ? *PX(fb, i, r) : p[i]; if (pv && !IS_MARK(pv)) {
            if (self->bw[b] && i >= self->bx[b] && i < self->bx[b] + self->bw[b] && r >= self->by[b] && r < self->by[b] + self->bh[b]) continue;
            int ln = (unsigned)(i - lc) < 2u;
            if (ln && pv == LN_RGBA) continue;
            /* our own chip where it stands now also counts as free in a buffer whose bookkeeping says otherwise (a write
             * cut by a swap): seen on the camera as "no spot" -> chip hidden -> found again -> shown, i.e. flashing */
            if (self->want && i >= self->x && i < self->x + self->w && r >= self->y && r < self->y + self->h) {
                if (!IS_COL(self) || self->lent) continue;
                u32 sv = self->spr[0][(r - self->y) * self->w + (i - self->x)];
                if (pv == over_bg(sv, nat_bg(i, r)) || (ln && ln_own(pv, sv))) continue;   /* the column: as the draw step (only_ours) */
            }
            return 0;
        } }
    }
    return 1;
}
/* spots where the chip had to give way to a native element (a blinking icon, a filter name that comes and goes) stay
 * blocked for 4 s, so the chip does not hop back and flash */
#define G80_NBLK 4
static struct { int y0, y1; u32 until; } g80_blk[G80_NBLK];
static u32 g80_settle;
volatile u32 g80_dg_fail, g80_dg_ret;                              /* COL_DIAG (ovl.c): left placements that found no spot, live-view returns */                                              /* 21 Dec: until then (2 s after live view comes back) a block lasts 0.8 s */
static int g80_blocked(int y, int h, u32 now)
{
    for (int i = 0; i < G80_NBLK; i++) if ((int)(g80_blk[i].until - now) > 0 && y < g80_blk[i].y1 && g80_blk[i].y0 < y + h) return 1;
    return 0;
}
static void g80_block(int y, int h, u32 now, int left)
{
    int k = 0;
    for (int i = 1; i < G80_NBLK; i++) if ((int)(g80_blk[i].until - g80_blk[k].until) < 0) k = i;   /* replace the oldest */
    g80_blk[k].y0 = y - 4; g80_blk[k].y1 = y + h + 4; g80_blk[k].until = now + (left ? 600 : (int)(g80_settle - now) > 0 ? 800 : 4000);   /* owner 21 Dec: the column took
                                                                    seconds to come back after a Rec Quality change (the camera's repaint blocked its spot 4 s) */
}
static u32 g80_t_place;                                                 /* tick of the last periodic placement */
static void g80_chip_place(hud_elem *e)
{
    for (int i = 0; i < 30 && g80_standby(); i++) dly_tsk(1);          /* the standby buffer is shown: look at the presented frame */
    u32 fb = osd_front(), now = p_ticks(); int cx = ((SCR_W - e->w) / 2) & ~(HUD_ALIGN - 1), ny = -1, col = IS_COL(e);
    if (fb && e->id == HUD_ID_LEFT) g80_find_line(fb);
    if (fb && e->id == HUD_ID_LEFT)                                      /* 19 Dec: the compact Open gate tag: left edge, top down to the
                                                                            middle (hardware: y 8..120 is all camera icons in full info) */
        for (int j = 0; j < 3 && ny < 0; j++) {                         /* x 8, in every picture shape (21 Dec: on the 4:3 frame line, LN_X);
                                                                            else just right of a line it may not cover; else 48 */
            int lx = j == 0 ? 8 : j == 1 ? (g80_lx1 >= 0 ? (g80_lx1 + 8) & ~(HUD_ALIGN - 1) : 8) : 48;
            if (j == 1 && lx == 8) continue;
            for (int y = 8, yb = lx + e->w <= (SCR_W - 320) / 2 ? 388 : 280; y + e->h <= yb && ny < 0; y += 4) if (!g80_blocked(y, e->h, now) && g80_px_free(e, fb, lx, y, e->w, e->h)) { ny = y; cx = lx; }   /* 21 Dec: above the message spot (ovl.c MSG_Y 290, centred, <= 320 wide); owner 21 Dec
                                            (recording: the timer and card icon take the top left): lower down when clear of it sideways */
        }
    if (fb && ny < 0) for (int y = 8; y <= 120 && ny < 0; y += 4) if (!g80_blocked(y, e->h, now) && g80_px_free(e, fb, cx, y, e->w, e->h)) ny = y;   /* else top centre */
#if YDIAG
    if (fb && e->id == HUD_ID_LEFT && ny >= 0 && cx != 8) {               /* 21 Dec diag: what kept the column off the screen edge */
        int got = 0;
        for (int r = ny - 4; r < ny + e->h + 4 && !got; r++) for (int i = 4; i < 8 + e->w + 4; i++) { u32 v = *((u32 *)(fb + (u32)r * OSD_STRIDE) + i);
            if (v && !IS_MARK(v) && !(e->want && i >= e->x && i < e->x + e->w && r >= e->y && r < e->y + e->h)) { pdg_lv = v; pdg_x = (u32)i; pdg_y = (u32)r; pdg_n++; got = 1; break; } }
    }
#endif
    int again = 0; u32 irq; hud_lock(&irq);
    if (!col) { if (ny >= 0) { e->x = cx; e->y = ny; e->placed = 1; } else { e->placed = 0; if (e->id == HUD_ID_LEFT) g80_dg_fail++; } }
    else {                                                               /* the column: the spot it has (or had last) at once; a new
                                           spot, or none, only when found twice (>= 250 ms apart): one odd frame moves nothing */
        static int px = -1, py = -1;
        if (ny < 0) cx = -2;
        if (ny >= 0 && cx == e->x && ny == e->y) { e->placed = 1; px = py = -1; }
        else if (ny < 0 && !e->placed) { px = py = -1; }
        else if (cx == px && ny == py) { if (ny >= 0) { e->x = cx; e->y = ny; e->placed = 1; } else { e->placed = 0; g80_dg_fail++; } px = py = -1; }
        else { px = cx; py = ny; again = 1; }
    }
    hud_unlock(irq);
    if (col && e->want && (again || !e->placed)) g80_t_place = now - 450;   /* look again in 250 ms */
}
static void g80_chip_tick(u32 now)
{
    static u32 ny_last[HUD_MAX];                                 /* per element: the chip and the Open gate tag */
    /* back on live view (after the camera's menu, Q.MENU, playback): its own OSD comes back over a few frames. Wait for
     * it before placing, and forget the spots blocked during the change (hardware 18 Dec: the Open gate tag flickered
     * from spot to spot for seconds after a Rec Quality change) */
    static int was_hidden = 1; int hid = hidden_reason_now() != 0;
    if (was_hidden && !hid) {
        for (int i = 0; i < G80_NBLK; i++) g80_blk[i].until = now;
        g80_settle = now + 2000; g80_dg_ret++;
        u32 irq; hud_lock(&irq);
        for (int i = 0; i < n_elem; i++) if (E[i].slot == HUD_SLOT_CHIP) { E[i].yield_until = now + 600; ny_last[i] = E[i].n_yield; }
        hud_unlock(irq);
        g80_t_place = now - 100;                                              /* the periodic placement runs once it has settled */
    }
    was_hidden = hid;
    for (int i = 0; i < n_elem; i++) if (E[i].slot == HUD_SLOT_CHIP) {
        hud_elem *e = &E[i];
        if (e->n_yield != ny_last[i]) {                                  /* gave way: block that spot, move now */
            ny_last[i] = e->n_yield;
            if (e->placed) g80_block(e->y, e->h, now, e->id == HUD_ID_LEFT);   /* 21 Dec diag (y +2, no-spot +60..100 a Rec Quality
                                                                    change): the column has one natural spot; a 4 s block kept it off 3-5 s */
            if (e->want) { g80_t_place = now; g80_chip_place(e); }
        }
    }
    if ((int)(now - g80_t_place) < 700) return;
    g80_t_place = now;
    for (int i = 0; i < n_elem; i++) if (E[i].slot == HUD_SLOT_CHIP && E[i].want) g80_chip_place(&E[i]);
}
#endif
int hud_layout(void)
{
    int st = hud_style(), placed = 0;
    nbn = hud_native_boxes(nb, 32);
    for (int i = 0; i < n_elem; i++) if (E[i].slot != HUD_SLOT_FIXED) E[i].placed = 0;
    for (int i = 0; i < n_elem; i++) {
        hud_elem *e = &E[i];
        if (e->slot == HUD_SLOT_FIXED) { placed += e->placed; continue; }
        const pos *c = 0; int nc = 0, fx = -1, fy = -1;
        switch (e->slot) {
        case HUD_SLOT_AUDIO: if (st & HUD_ST_MOVIE) { c = C_AUDIO_MOVIE; nc = 2; } else { c = C_AUDIO_PHOTO; nc = 2; } break;
#ifdef NOVA_G80
        case HUD_SLOT_CHIP:  g80_chip_place(e); placed += e->placed; continue;
#else
        case HUD_SLOT_CHIP:  if (st & HUD_ST_INFO_OFF) { c = C_CHIP_NOINFO; nc = 2; } else { c = C_CHIP_INFO; nc = 2; } break;
#endif
        case HUD_SLOT_SCOPE: c = C_SCOPE; nc = 3; break;
        case HUD_SLOT_FRAME_T: fx = 0; fy = 0; break;                    /* the firmware never draws in the 0..7 px margin (safe area 8..712 x 8..472) */
        case HUD_SLOT_FRAME_B: fx = 0; fy = SCR_H - e->h; break;
        case HUD_SLOT_FRAME_L: fx = 0; fy = 0; break;
        case HUD_SLOT_FRAME_R: fx = SCR_W - e->w; fy = 0; break;
        }
        e->placed = 0;
        if (fx >= 0) { e->x = fx; e->y = fy; e->placed = fx + e->w <= SCR_W && fy + e->h <= SCR_H; placed += e->placed; continue; }   /* margin strips: guard only */
        for (int k = 0; k < nc && !e->placed; k++)
            if (free_at(e, c[k].x, c[k].y, e->w, e->h)) { e->x = c[k].x; e->y = c[k].y; e->placed = 1; }
        for (int d = 8; d <= 160 && !e->placed && nc; d += 8) {          /* slide the first candidate vertically */
            if (free_at(e, c[0].x, c[0].y + d, e->w, e->h)) { e->x = c[0].x; e->y = c[0].y + d; e->placed = 1; }
            else if (free_at(e, c[0].x, c[0].y - d, e->w, e->h)) { e->x = c[0].x; e->y = c[0].y - d; e->placed = 1; }
        }
        placed += e->placed;
    }
    return placed;
}
int hud_add_hline(int id, int x0, int x1, int y, int thick, int seg, u32 *sprite)
{
    int n = 0;
    seg &= ~(HUD_ALIGN - 1); x0 &= ~(HUD_ALIGN - 1);
    if (seg <= 0) return 0;
    for (int x = x0; x + seg <= x1; x += seg) {
        hud_elem *e = hud_add(id, HUD_SLOT_FIXED, seg, thick, sprite, 0, 0, 0);
        if (!e) break;
        e->dirty = 0; e->seq = 1; e->want = 1; hud_place(e, x, y); n++;
    }
    return n;
}

/* ---------------- public API ---------------- */
/* build 2: an element of one colour (frame-guide darkening, safe-area lines): no sprite memory; colour may be changed
 * later under hud_lock (then bump seq) */
static u32 solid_dummy;
hud_elem *hud_add_solid(int id, int w, int h, u32 colour)
{
    hud_elem *e = hud_add(id, HUD_SLOT_FIXED, w, h, &solid_dummy, 0, 0, 0);
    if (e) { e->solid = colour; e->dirty = 0; e->seq = 1; }
    return e;
}
hud_elem *hud_add(int id, int slot, int w, int h, u32 *spr0, u32 *spr1, hud_draw_fn draw, void *user)
{
    if (n_elem >= HUD_MAX || !spr0 || w <= 0 || h <= 0 || (w % HUD_ALIGN) || w * h > HUD_MAX_AREA || w > SCR_W || h > SCR_H) return 0;
    if (((u32)spr0 & 3) || (spr1 && ((u32)spr1 & 3))) return 0;
    hud_elem *e = &E[n_elem];
    p_memset(e, 0, sizeof *e);
    e->id = id; e->slot = slot; e->w = w; e->h = h; e->spr[0] = spr0; e->spr[1] = spr1 ? spr1 : spr0; e->nbuf = spr1 ? 2 : 1;
    e->draw = draw; e->user = user; e->dirty = 1;
    if (draw) { p_memset(spr0, 0, (u32)(w * h) * 4); if (spr1) p_memset(spr1, 0, (u32)(w * h) * 4); }   /* draw == 0: static sprite owned/filled by the caller (may be shared) */
    DMB(); n_elem++;
#ifdef NOVA_G80
    if (id < HUD_LOW_ID) hi_end = n_elem;
#endif
    cur_style = -1;                                                      /* re-flow at the next tick */
    return e;
}
void hud_show(hud_elem *e, int on) { if (e) { e->want = on ? 1 : 0; e->dirty = 1; } }
void hud_invalidate(hud_elem *e) { if (e) e->dirty = 1; }
void hud_place(hud_elem *e, int x, int y) { if (e) { e->x = x & ~(HUD_ALIGN - 1); e->y = y; e->placed = e->x >= 0 && e->y >= 0 && e->x + e->w <= SCR_W && e->y + e->h <= SCR_H; } }
void hud_set_sync(int on) { sync_on = on ? 1 : 0; }
const hud_stats *hud_get_stats(void) { ST.last_front = osd_front(); ST.style = (u32)(cur_style < 0 ? 0 : cur_style); return &ST; }
void hud_suspend(int on) { suspended = on ? 1u : 0u; DMB(); }
void hud_lock(u32 *irq) { while (!task_lock(irq)) dly_tsk(1); }
void hud_unlock(u32 irq) { lock_rel(); irq_restore(irq); }
void hud_show_sync(hud_elem *e, int on)  /* like hud_show, but when it returns the compositor no longer reads e's sprite */
{
    if (!e) return;
    u32 irq; hud_lock(&irq); e->want = on ? 1 : 0; e->dirty = 1; hud_unlock(irq);
}
int hud_installed(void) { return installed; }
/* after a warm restart the firmware image may hold the original bytes again although our state says 'installed'
 * (integration): forget the install then, so the next hud_install() patches again; element registrations are kept */
void hud_recheck(void)
{
    if (!installed) return;
    disp_recheck();
    if (disp_installed()) return;                                        /* still patched (by us): fine */
    installed = 0;
    for (int i = 0; i < n_elem; i++) { E[i].bw[0] = E[i].bw[1] = 0; E[i].bunk[0] = E[i].bunk[1] = 0; }
}

void hud_tick(u32 now)
{
    if (!installed) return;
    int st = hud_style();
#ifdef NOVA_G80
    { int ev = (st & HUD_ST_LVF) != 0;                                  /* LCD <-> EVF: the camera repaints; our bookkeeping is void */
      if (ev != evf) { u32 irq; hud_lock(&irq); evf = ev; for (int i = 0; i < n_elem; i++) { E[i].bw[0] = E[i].bw[1] = 0; E[i].bunk[0] = E[i].bunk[1] = 0; } fl_done[0] = fl_done[1] = 0; hud_unlock(irq); } }
#endif
    if (st != cur_style) { cur_style = st; hud_layout(); }
#ifdef NOVA_G80
    info_off = (st & HUD_ST_INFO_OFF) != 0;
    g80_chip_tick(now);
#endif
    for (int i = 0; i < n_elem; i++) {
        hud_elem *e = &E[i];
        if (e->dirty && e->want && e->draw) {                            /* render into the unpublished sprite buffer */
            u32 k = e->nbuf == 2 ? (e->pub ^ 1) & 1 : 0;
#ifdef NOVA_G80
            if (e->nbuf != 2) { u32 irq; hud_lock(&irq); spr_busy = e; hud_unlock(irq); }   /* no swap is composing now; the next ones skip e */
#endif
            e->draw(e, e->spr[k], e->w, e->h, e->user);
            DMB(); e->pub = k; e->seq++; DMB(); e->dirty = 0;
#ifdef NOVA_G80
            e->lent = 0; DMB();                                          /* a lent sprite is whole again (hud_lend) */
            spr_busy = 0; DMB();                                         /* complete (and in OSD words) again */
#endif
        }
        task_write(e, now);
    }
}

int hud_install(void)
{
    if (installed) return 1;
    if (!surf_rec()) return -4;
    int r = disp_install();                                              /* the swap funnel carries the composition */
    if (r < 0) return r;
    installed = 1; DMB();
    return 1;
}
void hud_remove(void)
{
    if (!installed) return;
    for (int i = 0; i < n_elem; i++) E[i].want = 0;
    u32 irq; while (!task_lock(&irq)) dly_tsk(1);
    for (int i = 0; i < n_elem; i++) { erase_in(&E[i], OSD0, 0); erase_in(&E[i], OSD1, 1); }
    lock_rel(); irq_restore(irq);
    installed = 0;
    disp_remove();
}
