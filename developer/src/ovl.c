/* ovl.c: NOVA's live-view overlays as HUD elements (hud.c, map/native-overlays.md). Camera only (NOVA task).
 *
 * Every overlay is a small sprite that the HUD present hook composites into the firmware's frames, in areas that hold no
 * native pixels (ownership guard), so NOVA never fights the firmware's own drawing. Content is drawn with gfx.c into the
 * sprite (g_target, 0xAARRGGBB) and converted in place to the OSD word 0xRRGGBBAA (g_to_osd).
 *
 * Sprite memory (all 4-byte aligned, 64 for the large ones):
 *   chip            176 x 28   BSS   19.25 KiB   start-up message, notes while the menu is closed, look
 *   recording frame 18 segments (5 x 144x4 top, 5 bottom, 4 x 4x118 left, 4 right) sharing one 576-word red sprite
 *   frame guides    40 segments (2 lines x 20 / 16) sharing a 72x2 sprite (letterbox) or 4x60 sprites (pillarbox)
 *   darkening       up to 48 solid tiles outside the frame guide (no sprite memory; tiles over native info yield)
 *   safe area       up to 32 solid line segments (90 % / 80 % of the picture)
 * slim (phase 1): the info bar, the scope (histogram / waveform / clipping map) and the audio meters are gone; nothing
 * borrows the menu's band buffer any more (ovl_band_claim stays as a no-op entry point), except the G80's Open gate tag. */
#include "hud.h"
#include "feat.h"
#include "menu.h"
#include "gfx.h"
#include "opengate.h"
u32 *nova_band(u32 *len);                  /* fw.c: the raw band buffer (138 KiB) */
#define CHIP_W 176                           /* the HUD's CHIP slot (<= 176 wide: the scope's first place starts at x 384) */
#define CHIP_H 28
#define NREC 18
#ifdef NOVA_G80
#define NGUIDE 80                            /* 18 Dec: "16:9 + 9:16" = 2x20 line pieces + 2x20 short dashes */
#else
#define NGUIDE 40                            /* 14 Dec: 20 / 16 shorter pieces per line, so a piece that yields to
                                              native pixels leaves a smaller gap */
#endif
#define NDIM 48                              /* build 2: darkening tiles outside the frame guide (solid elements) */
#define NSAFE 32                             /* build 2: safe-area frame segments (solid elements); 14 Dec: 80 / 60 px pieces */
#ifdef NOVA_G80
/* 17 Dec 2026: the chip sprite also carries the message box (up to MSG_W x MSG_H, above the centre) and the EV readout
 * (EV_W x EV_H, above the exposure meter); w / h of the element change with the use. The SS tag (Synchro Scan holds
 * the shutter) sits on the shutter value like the camera's own ISO tag. Positions: G80 LCD, Creative Video, full info
 * (bottom row: shutter 211..267, meter labels from y 429, frame line y ~442; an element yields to any native pixel). */
#define MSG_W 320                            /* 320 x 30 still fits spr_chip (EV_W x EV_H = 9680 px) */
#define MSG_H 30
#define MSG_Y 290                            /* 21 Dec (agreed): one fixed spot, centred low; the tag column stays above y 280 (hud.c) */
#define EV_W 220
#define EV_H 44
#define EV_X 324
#define EV_Y 376
static u32 spr_chip[EV_W * EV_H] __attribute__((aligned(64), section(".g80hi")));   /* >= MSG_W * MSG_H; 22 Dec: outside the image (NOLOAD, 0xFF at start: cleared in setup) */
/* 21 Dec: the Hz tag's and the SET tag's sprites live in the band buffer's tail (after the tag column, 130,560 B), lent like
 * the Open gate tags': ovl_band_claim hides them, the next tick redraws them */
/* 18 Dec 2026, mock-up C: with NOVA's Smooth ISO the camera's own ISO is the user's setting, not the real ISO (that is
 * in the EV readout; writing the real one into the camera's ISO changed its exposure). Its "ISO" label becomes a hollow
 * "SET" tag and its numerals are dimmed in place. G80 LCD, Creative Video, full info: label 470..511 x 427..447,
 * numerals 431..512 x 438..474 (webcam frame, 18 Dec). Only over the native field: nothing drawn where it is not shown. */
#define IST_X 468
#define IST_Y 427
#define IST_W 44
#define IST_H 20
static hud_elem *e_ist, *e_isd[2]; static int ist_on;
/* 21 Dec (agreed): HUD style Native-like: one column of tags at the left edge (HUD_ID_LEFT; top centre when the left is
 * full): LOOK / LUT / GATE / SYNC, empty rows left out, 24 px a row. Replaces the Nova pill's look / LUT and the Hz tag on
 * the shutter. In the Nova style the column holds only the GATE row (agreed 21 Dec: one Open gate tag for both styles; the
 * two-line and compact tags are gone, the reason for a pause is a 3 s message). Its sprite lives in the menu's band buffer
 * (fw.c, 138 KiB): lent while the menu is closed, taken back by ovl_band_claim() before any p_scratch() user or menu frame
 * writes it; all of those run in NOVA's task. 340 x 96 x 4 = 130,560 <= 138,240 B */
#define COL_W 340
#define COL_H 96
extern int look_tag_style; void feat_note(const char *m, u32 ms); int feat_tag_rows(char *b); void feat_draw_tags(int w, const char *b, int hol);
#ifndef COL_CNT
#define COL_CNT 0
#endif
#ifndef COL_DIAG
#define COL_DIAG 0                           /* 21 Dec diag: GATE row + yields / band claims / no-spot / live-view returns */
#endif
#ifndef EVT_DIAG
#define EVT_DIAG 0                           /* 21 Dec diag (hud.c EVT_DIAG must be 1 too): readout flashes, see hud.c spr_busy */
#endif
static u32 col_claims; extern volatile u32 g80_dg_fail, g80_dg_ret;
static hud_elem *e_col; static char col_txt[160]; static int col_hol, col_rows = -1, col_w; static int col_once; static u32 col_t;
static void d_col(hud_elem *e, u32 *px, int w, int h, void *u);
/* 19 Dec: the ISO alone at the bottom (clean view, ISO out of reach) */
#define ISO_W 100
#define ISO_H 32
#define ISO_X ((SCR_W - ISO_W) / 2 & ~3)
#define ISO_Y (SCR_H - ISO_H - 6)
int og_paused(void);
static void d_ist(hud_elem *e, u32 *px, int w, int h, void *u);
int sg_hud(int *iso, int *ec, int *lim);
static int chip_mode, chip_mw, ss_on = -1;
void feat_draw_tag(int x, int y, int w, int h, const char *t, int hollow);
u32 sscan_held(void);
int sscan_locked(void); int sscan_cv(void);
#else
static u32 spr_chip[CHIP_W * CHIP_H] __attribute__((aligned(64)));
#endif
static u32 spr_rec[576] __attribute__((aligned(64)));
static u32 spr_gh[72 * 2] __attribute__((aligned(16))), spr_gvl[4 * 60] __attribute__((aligned(16))), spr_gvr[4 * 60] __attribute__((aligned(16)));
static hud_elem *e_chip, *e_rec[NREC], *e_guide[NGUIDE], *e_dim[NDIM], *e_safe[NSAFE];
static int d_key = -1, s_key = -1;
static int ready, refused, n_guides;
static char chip_txt[80]; static int chip_kind, chip_fixed;
/* b19: the start-up chip (kinds 5/6) sits at TOP CENTRE, just below the camera's top icon row (P / STD / flash / MP4 /
 * 4:3 L / RAW / AFS / metering / battery, y 8..40): x (720-176)/2 = 272, y 48..76. Notes and the look go back to the
 * chip slot (hud_layout's free place) afterwards. */
#define CHIP_BOOT_X ((SCR_W - CHIP_W) / 2)
#define CHIP_BOOT_Y 48
int hud_layout(void);
static int g_key = -1;
volatile u32 ovl_counts[4];               /* for the PC tools / emulator: installs, band claims, guide rebuilds, redraws */

static void draw_begin(u32 *px, int w, int h) { g_target(px, 0, 0, w, h, w); g_noclip(); }
static void draw_end(u32 *px, int w, int h) { g_to_osd(px, w, h, w); ovl_counts[3]++; }
#ifdef NOVA_G80
extern int nf_missed; u32 natfont_gen(void); static volatile int chip_short;     /* 22 Dec: the chip drew a letter blank (Japanese "NOVA ready" at boot) */
static void d_chip(hud_elem *e, u32 *px, int w, int h, void *u) { (void)e; (void)u; nf_missed = 0; draw_begin(px, w, h); feat_draw_chip(w, h, chip_txt, chip_kind); draw_end(px, w, h); chip_short = nf_missed; }
#else
static void d_chip(hud_elem *e, u32 *px, int w, int h, void *u) { (void)e; (void)u; draw_begin(px, w, h); feat_draw_chip(w, h, chip_txt, chip_kind); draw_end(px, w, h); }
#endif
static u32 osd(u32 c) { u32 a = c >> 24; return a ? (c << 8) | a : 0; }
#ifdef NOVA_G80
static void d_col(hud_elem *e, u32 *px, int w, int h, void *u)
{ (void)e; (void)u; draw_begin(px, w, h); g_clear(0); g_clip(0, 0, w, h); feat_draw_tags(w, col_txt, col_hol); g_noclip(); draw_end(px, w, h); }
static void d_ist(hud_elem *e, u32 *px, int w, int h, void *u)
{
    (void)e; (void)u; draw_begin(px, w, h); g_clear(0); feat_draw_tag(0, 0, w, h, "SET", 1); draw_end(px, w, h);
}
#endif

#ifdef NOVA_G80
/* 19 Dec TEST nat1: draw frame guides inside the camera's own GUI draw pass, like its native Guide Line (pb1 0x9f896e,
 * called early in every live-view screen draw, before the icons). The entry (push {r1-r7,lr}; mov r4,r0) becomes a
 * b.w to nat_guide_tramp, which draws ours with the GUI's fill_rect (pb1 0x9fb9f8: a0, a1, b0, b1, colour, mode;
 * likely a = y, b = x; colour = palette index, 0x19 = the native guide colour) and replays the two instructions. */
#define NGA(h, l) (((u32)(h) << 12) | (u32)(l))
u32 nat_cont;                                                            /* read by the tramp: 0x9f8972 | 1 */
static int nat_hooked;
static int nat_redraw;                                                   /* 19 Dec: the camera must repaint to show a new shape */
static int nat_own;                      /* 22 Dec: 1 = the camera's slimmed recording screen draws no guides: NOVA's own pieces */
static volatile u32 nat_calls;           /* GUI passes that drew the guides (nat_guides_draw) */
/* guide rectangles in GUI units (360x240: one unit = 2 LCD px): {a0, a1, b0, b1} = {y0, y1, x0, x1}, end exclusive.
 * Built by NOVA's task (nat_build), read by the GUI task while it draws: a new list is published by its count. */
#define NAT_MAX 64
static volatile short nat_r[NAT_MAX][4]; static volatile int nat_n;
#define NAT_SLOT 0x1f0u                                                  /* free GUI palette slot (0x10b..0x1ff are zero) */
static volatile u32 nat_col = NAT_SLOT, nat_rgba;                        /* nat_rgba = NOVA guide colour, exact marker bits, opaque */
#define NAT_DSLOT 0x1f1u                                                 /* the darkening outside the frame guide */
static volatile short nat_d[8][4]; static volatile int nat_dn; static volatile u32 nat_drgba;
static volatile short nat_s[4][4]; static volatile int nat_sn;           /* 19 Dec: safe area, same colour as the guides */
static void nat_pal(void) { if (nat_rgba) *(volatile u32 *)(NGA(0x3dec, 0x718) + NAT_SLOT * 4u) = nat_rgba;
    if (nat_drgba) *(volatile u32 *)(NGA(0x3dec, 0x718) + NAT_DSLOT * 4u) = nat_drgba; }
typedef void (*nat_fr_t)(int, int, int, int, u32, u32);
#define NAT_FR ((nat_fr_t)(NGA(0x9fb, 0x9f8) | 1u))
/* 22 Dec 2026 (owner: guides, darkening, safe area too small in the EVF): with the EVF on the GUI pass draws on the whole
 * 1024x768 surface, its units 512x384 instead of 360x240. Our rects stay in LCD units; scaled here like the HUD (hud.c
 * EX/EY: x 64/45, y 8/5), the same rounding on every edge so pieces that touch keep touching. */
static int nat_evf(void) { return p_peek8(0x01f5d0c8u + 0x24) != 0; }
static void nat_one(const volatile short *r, int ev, int ca0, int ca1, int cb0, int cb1, u32 col, int clip)
{
    int a0 = r[0], a1 = r[1], b0 = r[2], b1 = r[3];
    if (ev) { a0 = (a0 * 8 + 4) / 5; a1 = (a1 * 8 + 4) / 5; b0 = (b0 * 64 + 44) / 45; b1 = (b1 * 64 + 44) / 45; }
    if (clip) { if (a0 < ca0) a0 = ca0; if (a1 > ca1) a1 = ca1; if (b0 < cb0) b0 = cb0; if (b1 > cb1) b1 = cb1; }
    if (a0 < a1 && b0 < b1) NAT_FR(a0, a1, b0, b1, col, 0);
}
void nat_guides_draw(void)
{
    int n = nat_n, ev = nat_evf(); u32 c = nat_col; nat_pal(); nat_calls++;
    for (int i = 0, m = nat_dn; i < m; i++) nat_one(nat_d[i], ev, 0, 0, 0, 0, NAT_DSLOT, 0);
    for (int i = 0; i < n; i++) nat_one(nat_r[i], ev, 0, 0, 0, 0, c, 0);
    for (int i = 0, m = nat_sn; i < m; i++) nat_one(nat_s[i], ev, 0, 0, 0, 0, c, 0);
}
/* the camera redraws one icon: clears its rect, redraws the guide clipped to it (pb1 0xa2cdbc), draws the icon. Ours
 * follow the same way, clipped, on the same layer condition as the camera's ([0x3e056c0+0x451] == 1 vs the arg). */
void nat_clip_wrap(int a0, int a1, int b0, int b1, u32 col, u32 layer)
{
    ((nat_fr_t)(NGA(0xa2c, 0xdbc) | 1u))(a0, a1, b0, b1, col, layer);
    u32 f = p_peek8(NGA(0x3e05, 0x6c0) + 0x451) == 1; if (layer != f) return;
    int n = nat_n, ev = nat_evf(); u32 c = nat_col; nat_pal();
    for (int i = 0, m = nat_dn; i < m; i++) nat_one(nat_d[i], ev, a0, a1, b0, b1, NAT_DSLOT, 1);
    for (int i = 0; i < n; i++) nat_one(nat_r[i], ev, a0, a1, b0, b1, c, 1);
    for (int i = 0, m = nat_sn; i < m; i++) nat_one(nat_s[i], ev, a0, a1, b0, b1, c, 1);
}
static int nat_add(int k, int x0, int y0, int x1, int y1)               /* LCD px rect -> GUI units */
{
    if (k >= NAT_MAX) return k;
    int a0 = y0 / 2, a1 = (y1 + 1) / 2, b0 = x0 / 2, b1 = (x1 + 1) / 2;
    if (a1 <= a0) a1 = a0 + 1; if (b1 <= b0) b1 = b0 + 1;
    nat_r[k][0] = (short)a0; nat_r[k][1] = (short)a1; nat_r[k][2] = (short)b0; nat_r[k][3] = (short)b1; return k + 1;
}
/* the same geometry as guides_update, as rectangles: 2 px lines, 12 px dashes */
static int nat_build(int kind, int x0, int y0, int x1, int y1, int a, int b, int ca, int cb)
{
    int k = 0;
    if (kind == 1 || kind == 3) { k = nat_add(k, x0, a, x1, a + 2); k = nat_add(k, x0, b, x1, b + 2); }
    if (kind == 2) { k = nat_add(k, a, y0, a + 2, y1); k = nat_add(k, b, y0, b + 2, y1); }
    if (kind == 3) for (int l = 0; l < 2; l++) { int x = l ? cb : ca;
        for (int y = y0; y < y1 && k < NAT_MAX; y += 24) { if ((y <= a + 2 && y + 12 >= a) || (y <= b + 2 && y + 12 >= b)) continue;
            k = nat_add(k, x, y, x + 2, y + 12 < y1 ? y + 12 : y1); } }
    return k;
}
__asm__(
    "  .syntax unified\n  .thumb\n  .text\n"
    "  .global nat_guide_tramp\n  .type nat_guide_tramp, %function\n  .thumb_func\n"
    "nat_guide_tramp:\n"
    "  push {r0, r1, r2, r3, r4, r5, r6, lr}\n"
    "  bl nat_guides_draw\n"
    "  pop {r0, r1, r2, r3, r4, r5, r6, lr}\n"
    "  push {r1, r2, r3, r4, r5, r6, r7, lr}\n"
    "  mov r4, r0\n"
    "  ldr ip, =nat_cont\n  ldr ip, [ip]\n  bx ip\n"
    "  .ltorg\n");
void nat_guide_tramp(void);
static void nat_hook(void)
{
    u32 at = NGA(0x9f8, 0x96e); if (nat_hooked) return;
    if (p_peek8(at) != 0xfe || p_peek8(at + 1) != 0xb5 || p_peek8(at + 2) != 0x04 || p_peek8(at + 3) != 0x46) { nat_hooked = -1; return; }
    nat_cont = NGA(0x9f8, 0x972) | 1u;
    int off = (int)(((u32)nat_guide_tramp & ~1u) - (at + 4)); u32 o = (u32)off, s = (o >> 24) & 1, i1 = (o >> 23) & 1, i2 = (o >> 22) & 1;
    u16 h1 = (u16)(0xf000 | (s << 10) | ((o >> 12) & 0x3ff)), h2 = (u16)(0x9000 | (((~(i1 ^ s)) & 1) << 13) | (((~(i2 ^ s)) & 1) << 11) | ((o >> 1) & 0x7ff));
    u8 b[4] = { (u8)h1, (u8)(h1 >> 8), (u8)h2, (u8)(h2 >> 8) };
    p_code_patch(at, b, 4); nat_hooked = 1;
    u32 cs = NGA(0xa2c, 0xfd0);                                          /* bl 0xa2cdbc -> bl nat_clip_wrap */
    if (p_peek8(cs) == 0xff && p_peek8(cs + 1) == 0xf7 && p_peek8(cs + 2) == 0xf4 && p_peek8(cs + 3) == 0xfe) {
        off = (int)(((u32)nat_clip_wrap & ~1u) - (cs + 4)); o = (u32)off; s = (o >> 24) & 1; i1 = (o >> 23) & 1; i2 = (o >> 22) & 1;
        h1 = (u16)(0xf000 | (s << 10) | ((o >> 12) & 0x3ff)); h2 = (u16)(0xd000 | (((~(i1 ^ s)) & 1) << 13) | (((~(i2 ^ s)) & 1) << 11) | ((o >> 1) & 0x7ff));
        u8 c2[4] = { (u8)h1, (u8)(h1 >> 8), (u8)h2, (u8)(h2 >> 8) }; p_code_patch(cs, c2, 4); }
}
#endif
#ifdef NOVA_G80
/* 22 Dec 2026: the camera's ISO in the bottom bar is one icon ("ISO" box + numerals). pb1 0x9e96f4 picks its icon id and
 * leaves through one exit, 0x9e98a0 strh.w ip, [r5] (ip = id, r5 = the element's state record; r0-r3 and lr dead: the
 * function returns with pop pc). A bl there to iso_tramp hands over nova_iso_id instead (0 = the camera's own; id 0 from
 * the camera = no ISO shown, kept). Ids: pb1 table 0xb4bd1e {u16 iso, u16 id}. Research: scratchpad iso/REPORT.md. */
/* 22 Dec 2026 (owner-tested iso1 + iso2): the camera's bottom-bar ISO shows the ISO Smooth ISO runs at, not AUTO / the setting */
volatile u32 nova_iso_id;
u32 nova_scr = 0x01d6dba0u;                                              /* UI screen id (hud.c UI_SCREEN): the tramp swaps on 0x1001 only */
__asm__(".text\n  .syntax unified\n  .thumb\n  .align 2\n"
    "  .global iso_tramp\n  .type iso_tramp, %function\n  .thumb_func\n"
    "iso_tramp:\n"
    "  ldr r0, =nova_iso_id\n  ldr r0, [r0]\n  cbz r0, 1f\n"
    "  ldr r1, =nova_scr\n  ldr r1, [r1]\n  ldrh r1, [r1]\n  movw r2, #0x1001\n  cmp r1, r2\n  bne 1f\n"
    "  cmp ip, #0\n  it ne\n  movne ip, r0\n"
    "1:\n  strh.w ip, [r5]\n  bx lr\n  .ltorg\n");
void iso_tramp(void);
static int iso_hooked;
static void iso_hook(void)
{
    u32 at = NGA(0x9e9, 0x8a0); if (iso_hooked) return;
    if (p_peek8(at) != 0xa5 || p_peek8(at + 1) != 0xf8 || p_peek8(at + 2) != 0x00 || p_peek8(at + 3) != 0xc0) { iso_hooked = -1; return; }
    int off = (int)(((u32)iso_tramp & ~1u) - (at + 4)); u32 o = (u32)off, s = (o >> 24) & 1, i1 = (o >> 23) & 1, i2 = (o >> 22) & 1;
    u16 h1 = (u16)(0xf000 | (s << 10) | ((o >> 12) & 0x3ff)), h2 = (u16)(0xd000 | (((~(i1 ^ s)) & 1) << 13) | (((~(i2 ^ s)) & 1) << 11) | ((o >> 1) & 0x7ff));
    u8 b[4] = { (u8)h1, (u8)(h1 >> 8), (u8)h2, (u8)(h2 >> 8) };
    p_code_patch(at, b, 4); iso_hooked = 1;
}
/* 22 Dec (iso2, camera-tested): the bottom bar shows the ISO Smooth ISO runs at, as the camera's own icon (table pb1 0xb4bd1e:
 * the nearest step); the camera repaints the icon on its AE dirty bits (0x1f67e6(0xff), as at 0x2c5446), rate-limited */
static const u16 ISO_TAB[][2] = { {200,0x10e2},{250,0x1124},{320,0x1126},{400,0x10e3},{500,0x1127},{640,0x1128},{800,0x10e4},
    {1000,0x111f},{1250,0x1120},{1600,0x10e5},{2000,0x1122},{2500,0x1123},{3200,0x1125},{4000,0x1129},{5000,0x112a},{6400,0x112b},
    {8000,0x1421},{10000,0x141e},{12800,0x1420},{16000,0x1738},{20000,0x1739},{25600,0x173b} };
static void iso_tick(u32 now)
{
    static u32 last_t; static int ck = -1; int iso, ec, lim; u32 id = 0;
    if (iso_hooked == 1 && cfg.hud && sg_hud(&iso, &ec, &lim)) {
        int n = (int)(sizeof ISO_TAB / sizeof ISO_TAB[0]), k = 0; u32 q = (u32)iso * (u32)iso;
        while (k + 1 < n && q > (u32)ISO_TAB[k][0] * ISO_TAB[k + 1][0]) k++;   /* geometric midpoints */
        /* 22 Dec (owner video: readout flashing): an ISO sitting on a midpoint flipped the icon, and so repainted, every
         * 150 ms. Hysteresis: the shown step changes only 1/12 stop past the midpoint (q vs midpoint^2 * 1.12) */
        if (ck >= 0 && ck < n && (k == ck + 1 || k == ck - 1)) { u32 m = k > ck ? (u32)ISO_TAB[ck][0] * ISO_TAB[k][0] : (u32)ISO_TAB[k][0] * ISO_TAB[ck][0];
            if (k > ck ? q / 28u * 25u <= m : q / 25u * 28u >= m) k = ck; }
        ck = k; id = ISO_TAB[k][1];
    } else ck = -1;
    if (id != nova_iso_id && (int)(now - last_t) >= 300) { nova_iso_id = id; last_t = now;
        if (!menu_is_open()) p_ui_call(NGA(0x1f6, 0x7e6) | 1u, 0xff, 0, 0, 0); }
}
#endif
static void setup(void)
{
#ifdef NOVA_G80
    nat_hook();
    iso_hook();
#endif
#ifdef NOVA_G80
    p_memset(spr_chip, 0, sizeof spr_chip);
#endif
    e_chip = hud_add(1, HUD_SLOT_CHIP, CHIP_W, CHIP_H, spr_chip, 0, d_chip, 0);
#ifdef NOVA_G80
    u32 bl; u32 *bp = nova_band(&bl);
    if (bl >= (COL_W * COL_H + IST_W * IST_H) * 4u) e_ist = hud_add(3, HUD_SLOT_FIXED, IST_W, IST_H, bp + COL_W * COL_H, 0, d_ist, 0);
    {
      if (bl >= COL_W * COL_H * 4u) e_col = hud_add(HUD_ID_LEFT, HUD_SLOT_CHIP, COL_W, 24, bp, 0, d_col, 0); }
    if (e_ist) { hud_place(e_ist, IST_X, IST_Y); e_ist->force = 1; e_ist->over = 1; }
    e_isd[0] = hud_add_solid(4, 36, 10, 0xffu); e_isd[1] = hud_add_solid(4, 80, 28, 0xffu);   /* numerals left of the tag / below it */
    for (int i = 0; i < 2; i++) if (e_isd[i]) { e_isd[i]->solid = 0; e_isd[i]->dimk = 110; e_isd[i]->force = 1; e_isd[i]->over = 1; }
    hud_place(e_isd[0], 432, 437); hud_place(e_isd[1], 432, 447);
#endif
    u32 red = osd(RGB(235, 40, 40)); for (int i = 0; i < 576; i++) spr_rec[i] = red;
    for (int i = 0; i < 5; i++) { e_rec[i] = hud_add(10, HUD_SLOT_FIXED, 144, 4, spr_rec, 0, 0, 0); hud_place(e_rec[i], i * 144, 0);
                                  e_rec[5 + i] = hud_add(10, HUD_SLOT_FIXED, 144, 4, spr_rec, 0, 0, 0); hud_place(e_rec[5 + i], i * 144, SCR_H - 4); }
    for (int i = 0; i < 4; i++) { e_rec[10 + i] = hud_add(10, HUD_SLOT_FIXED, 4, 118, spr_rec, 0, 0, 0); hud_place(e_rec[10 + i], 0, 4 + i * 118);
                                  e_rec[14 + i] = hud_add(10, HUD_SLOT_FIXED, 4, 118, spr_rec, 0, 0, 0); hud_place(e_rec[14 + i], SCR_W - 4, 4 + i * 118); }
    for (int i = 0; i < NREC; i++) if (e_rec[i]) { e_rec[i]->seq = 1; e_rec[i]->dirty = 0; e_rec[i]->force = 1; }
#ifdef NOVA_G80
    { hud_elem *inf[] = { e_chip, e_ist, e_isd[0], e_isd[1] }; for (unsigned i = 0; i < sizeof inf / sizeof inf[0]; i++) if (inf[i]) inf[i]->info = 1; }
#endif
    for (int i = 0; i < NGUIDE; i++) { e_guide[i] = hud_add(20, HUD_SLOT_FIXED, 72, 2, spr_gh, 0, 0, 0); if (e_guide[i]) { e_guide[i]->seq = 1; e_guide[i]->dirty = 0; } }
    for (int i = 0; i < NDIM; i++) e_dim[i] = hud_add_solid(30, 4, 4, 0xffu);
    for (int i = 0; i < NSAFE; i++) e_safe[i] = hud_add_solid(31, 4, 4, 0xffu);
}
/* build 2: "Outside the frame": the area the frame guide crops away, darkened with solid tiles (one colour, no sprite
 * memory). Each tile is its own HUD element, so a tile that would cover a native element (camera info, AF frame,
 * touch icons) yields alone and leaves a gap exactly there: firmware pixels are never covered. */
static int tiles(hud_elem **pool, int *n, int max, int xs, int ys, int xe, int ye, int tw, int th, u32 col)
{
    xs = (xs + 3) & ~3; xe &= ~3; if (xe <= xs || ye <= ys) return 0;
    int w = xe - xs, h = ye - ys, nc = (w + tw - 1) / tw, nr = (h + th - 1) / th, k = 0;
    for (int r = 0; r < nr; r++) for (int c = 0; c < nc; c++) {
        if (*n >= max) return k;
        hud_elem *e = pool[(*n)++]; if (!e) continue;
        int x0 = (xs + w * c / nc) & ~3, x1 = c == nc - 1 ? xe : (xs + w * (c + 1) / nc) & ~3, y0 = ys + h * r / nr, y1 = ys + h * (r + 1) / nr;
        e->w = x1 - x0; e->h = y1 - y0; e->solid = col; hud_place(e, x0, y0); e->seq++; e->want = e->w > 0 && e->h > 0; k++;
    }
    return k;
}
#ifdef NOVA_G80
/* 20 Dec 2026 (Smooth ISO stutter): nat_bg runs for every pixel NOVA writes, with IRQs off (hud.c task_lock). With a
 * frame guide on it looped over up to ~70 rectangles a pixel; a readout redrawn every frame (Smooth ISO's changing ISO)
 * then held IRQs off long enough to make the camera's frame-start gain update late: single frames 0.1-0.35 EV off in
 * the recording (owner: gone with Frame Guide off). Now one lookup in a 2-bit map of the 360x240 GUI units (1 guide /
 * safe area, 2 darkening), rebuilt by NOVA's task (ovl_tick) when a list changes; the loop stays as the fallback while
 * the map is being rebuilt or for a pixel outside it. */
#define NM_W 360
#define NM_H 240
static u8 nat_map[NM_H][NM_W / 4] __attribute__((section(".g80hi")));   /* 22 Dec: 21.6 KB out of the image (NOLOAD; cleared by each rebuild, unused until then) */
static volatile int nat_map_ok, nat_map_dirty;
static void nat_map_stale(void) { nat_map_ok = 0; nat_map_dirty = 1; __asm volatile("dmb ish" ::: "memory"); }
static void nat_map_fill(volatile short (*r)[4], int n, u32 v)
{
    for (int i = 0; i < n; i++) {
        int y0 = r[i][0], y1 = r[i][1], x0 = r[i][2], x1 = r[i][3];
        if (y0 < 0) y0 = 0; if (x0 < 0) x0 = 0; if (y1 > NM_H) y1 = NM_H; if (x1 > NM_W) x1 = NM_W;
        for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) {
            u8 *p = &nat_map[y][x >> 2]; int sh = (x & 3) * 2; *p = (u8)((*p & ~(3u << sh)) | (v << sh)); }
    }
}
static void nat_map_build(void)            /* NOVA task, no lock */
{
    if (!nat_map_dirty) return;
    nat_map_dirty = 0; nat_map_ok = 0; __asm volatile("dmb ish" ::: "memory");
    for (int y = 0; y < NM_H; y++) for (int x = 0; x < NM_W / 4; x++) nat_map[y][x] = 0;
    nat_map_fill(nat_d, nat_dn, 2);                                      /* lowest priority first: lines win over darkening */
    nat_map_fill(nat_s, nat_sn, 1); nat_map_fill(nat_r, nat_n, 1);
    __asm volatile("dmb ish" ::: "memory");
    if (!nat_map_dirty) nat_map_ok = 1;
}
/* the word the camera's pass left at LCD pixel (x,y): a guide line over a band, or 0 (NOVA's readouts blend onto it) */
u32 nat_bg(int x, int y)
{
    int ux = x >> 1, uy = y >> 1;
    if (nat_map_ok && (unsigned)ux < NM_W && (unsigned)uy < NM_H) {
        u32 v = (nat_map[uy][ux >> 2] >> ((ux & 3) * 2)) & 3u;
        return v == 1 ? nat_rgba : v == 2 ? nat_drgba : 0;
    }
    for (int i = 0, n = nat_n; i < n; i++) if (uy >= nat_r[i][0] && uy < nat_r[i][1] && ux >= nat_r[i][2] && ux < nat_r[i][3]) return nat_rgba;
    for (int i = 0, n = nat_sn; i < n; i++) if (uy >= nat_s[i][0] && uy < nat_s[i][1] && ux >= nat_s[i][2] && ux < nat_s[i][3]) return nat_rgba;
    for (int i = 0, n = nat_dn; i < n; i++) if (uy >= nat_d[i][0] && uy < nat_d[i][1] && ux >= nat_d[i][2] && ux < nat_d[i][3]) return nat_drgba;
    return 0;
}
#endif
static void dim_update(void)
{
    static const u8 A[6] = { 0, 51, 102, 153, 204, 255 };
    int x0, y0, x1, y1, a = 0, b = 0; hud_image_rect(&x0, &y0, &x1, &y1);
    int kind = cfg.guide_dim > 0 && cfg.guide_dim <= 5 ? feat_guide_lines(x0, y0, x1, y1, &a, &b) : 0;
#ifdef NOVA_G80
    int fx0 = x0, fy0 = y0, fx1 = x1, fy1 = y1;                          /* the camera's pass draws to the picture edge */
#endif
    if (x0 < 8) x0 = 8; if (y0 < 8) y0 = 8; if (x1 > SCR_W - 8) x1 = SCR_W - 8; if (y1 > SCR_H - 8) y1 = SCR_H - 8;   /* the 0..7 px margin is the recording frame's */
    int key = kind | cfg.guides << 2 | cfg.guide_dim << 6 | x0 << 9 | y0 << 19;
    if (key == d_key) return;
    d_key = key;
    u32 irq; hud_lock(&irq); int n = 0; u32 col = A[cfg.guide_dim > 5 ? 5 : cfg.guide_dim < 0 ? 0 : cfg.guide_dim];
    for (int i = 0; i < NDIM; i++) if (e_dim[i]) e_dim[i]->want = 0;
#ifdef NOVA_G80
    if (nat_hooked == 1) {                                               /* 19 Dec: drawn by the camera's GUI pass, under its icons */
        nat_map_stale(); nat_dn = 0; __asm volatile("dmb ish" ::: "memory");
        u32 m = col >= 255u ? 0x000100ffu : col;                         /* the camera drops the marker green on a see-through */
        nat_drgba = m; hud_set_dim_mark(m);                              /* colour (19 Dec: wrote 00000066 for 00010066) */
        int k = 0; short (*d)[4] = (short (*)[4])nat_d;
        #define NAT_D(X0, Y0, X1, Y1) if ((X1) > (X0) && (Y1) > (Y0)) { d[k][0] = (short)((Y0) / 2); d[k][1] = (short)(((Y1) + 1) / 2); d[k][2] = (short)((X0) / 2); d[k][3] = (short)(((X1) + 1) / 2); k++; }
        if (kind == 1) { NAT_D(fx0, fy0, fx1, a) NAT_D(fx0, b + 2, fx1, fy1) }
        else if (kind == 2) { NAT_D(fx0, fy0, a, fy1) NAT_D(b + 2, fy0, fx1, fy1) }
        #undef NAT_D
        __asm volatile("dmb ish" ::: "memory"); nat_dn = col ? k : 0; kind = 0;
        if (!nat_own) nat_redraw = 1;
        /* 22 Dec, later (owner photos: whole tiles missing next to the tag column and the camera's icons): on the camera's
         * slimmed recording screen (nat_own) NOVA fills the same rectangles with the same word, under everything (hud.c
         * hud_set_fill); the list and the map stay, so the readouts treat it as the camera's band. No tiles any more. */
        { short f[8][4]; int nf = nat_own && col ? k : 0;
          for (int i = 0; i < nf; i++) { f[i][0] = (short)(d[i][2] * 2); f[i][1] = (short)(d[i][0] * 2); f[i][2] = (short)(d[i][3] * 2); f[i][3] = (short)(d[i][1] * 2); }
          hud_set_fill(f, nf, m, !nat_own); }
    }
#endif
#ifdef NOVA_G80
    /* 22 Dec (owner photo, slimmed recording screen, NOVA's own pieces): a tile that touches a readout or the tag column
     * gives way as a whole; small tiles keep the gap small (64 px wide, at most 2 rows a band / 8 in a side band: <= 40 / 48 of NDIM) */
    #define TH(h, r, m) ((h) > (m) * (r) ? ((h) + (r) - 1) / (r) : (m))     /* at most r rows */
    if (kind == 1) { tiles(e_dim, &n, NDIM, x0, y0, x1, a, 64, TH(a - y0, 2, 32), col); tiles(e_dim, &n, NDIM, x0, b + 2, x1, y1, 64, TH(y1 - b - 2, 2, 32), col); }
    else if (kind == 2) { tiles(e_dim, &n, NDIM, x0, y0, a, y1, 64, TH(y1 - y0, 8, 60), col); tiles(e_dim, &n, NDIM, b + 2, y0, x1, y1, 64, TH(y1 - y0, 8, 60), col); }
    #undef TH
#else
    if (kind == 1) { tiles(e_dim, &n, NDIM, x0, y0, x1, a, 160, 64, col); tiles(e_dim, &n, NDIM, x0, b + 2, x1, y1, 160, 64, col); }
    else if (kind == 2) { tiles(e_dim, &n, NDIM, x0, y0, a, y1, 120, 64, col); tiles(e_dim, &n, NDIM, b + 2, y0, x1, y1, 120, 64, col); }
#endif
    hud_unlock(irq);
}
/* build 2: safe area (90 % action / 80 % title) of the picture rect, as solid line segments that yield individually */
static void safe_update(void)
{
    int x0, y0, x1, y1; hud_image_rect(&x0, &y0, &x1, &y1);
    {   /* 19 Dec (owner): inside the frame guide when one is on; with 16:9 + 9:16, inside the 16:9 frame */
        int a = 0, b = 0, kind = feat_guide_lines(x0, y0, x1, y1, &a, &b);
#ifdef NOVA_G80
        { int ca = 0, cb = 0; int feat_guide_combo(int, int, int, int, int *, int *, int *, int *); if (feat_guide_combo(x0, y0, x1, y1, &a, &b, &ca, &cb)) kind = 1; }
#endif
        if (kind == 1 && b > a + 2) { y0 = a + 2; y1 = b; } else if (kind == 2 && b > a + 2) { x0 = a + 2; x1 = b; }
    }
    int key = cfg.safe | cfg.guide_color << 3 | x0 << 9 | y0 << 19;
    if (key == s_key) return;
    s_key = key;
    u32 irq; hud_lock(&irq); int n = 0; u32 c = osd(feat_guide_colour());
    for (int i = 0; i < NSAFE; i++) if (e_safe[i]) e_safe[i]->want = 0;
#ifdef NOVA_G80
    if (nat_hooked == 1 && !nat_own) {                                               /* 19 Dec: drawn by the camera's GUI pass, like the guides */
        nat_map_stale(); nat_sn = 0; __asm volatile("dmb ish" ::: "memory");
        int k = 0;
        if (cfg.safe == 1 || cfg.safe == 2) {
            int pc = cfg.safe == 1 ? 5 : 10, w = x1 - x0, h = y1 - y0, l = x0 + w * pc / 100, r = x1 - w * pc / 100, t = y0 + h * pc / 100, bo = y1 - h * pc / 100;
            short (*q)[4] = (short (*)[4])nat_s;
            #define NAT_S(X0, Y0, X1, Y1) { q[k][0] = (short)((Y0) / 2); q[k][1] = (short)(((Y1) + 1) / 2); q[k][2] = (short)((X0) / 2); q[k][3] = (short)(((X1) + 1) / 2); k++; }
            NAT_S(l, t, r, t + 2) NAT_S(l, bo - 2, r, bo) NAT_S(l, t + 2, l + 2, bo - 2) NAT_S(r - 2, t + 2, r, bo - 2)
            #undef NAT_S
        }
        __asm volatile("dmb ish" ::: "memory"); nat_sn = k; nat_redraw = 1;
        hud_unlock(irq); return;
    }
#endif
    if (cfg.safe == 1 || cfg.safe == 2) {
        int pc = cfg.safe == 1 ? 5 : 10, w = x1 - x0, h = y1 - y0, l = x0 + w * pc / 100, r = x1 - w * pc / 100, t = y0 + h * pc / 100, bo = y1 - h * pc / 100;
        tiles(e_safe, &n, NSAFE, l, t, r, t + 3, 80, 3, c); tiles(e_safe, &n, NSAFE, l, bo - 3, r, bo, 80, 3, c);
        tiles(e_safe, &n, NSAFE, l, t + 3, l + 4, bo - 3, 4, 60, c); tiles(e_safe, &n, NSAFE, r - 4, t + 3, r, bo - 3, 4, 60, c);
    }
    hud_unlock(irq);
}
int ovl_ready(void) { return ready; }
/* install the present hook (once) and register the elements; 0 = HUD not available (overlays stay off) */
int ovl_init(void)
{
#ifdef NOVA_G80
    if (refused && refused != -4 && refused != -5 && refused != -6) return 0;   /* port13 G80: those three mean 'postboot1 /
                                                                  the screen record not there yet' (first call runs during bring-up): retry */
#else
    if (refused) return 0;
#endif
    if (!hud_installed()) { int r = hud_install(); if (r < 0) { refused = r; return 0; } ovl_counts[0]++; }
    if (!ready) { setup(); ready = 1; }
    return 1;
}
int ovl_refused(void) { return refused; }
#ifdef NOVA_G80
/* 22 Dec 2026 (owner videos: the tag column blinks about four times while the camera starts). Every user of the band buffer
 * (p_scratch: the background .cube converter, one file a loop after power-on; LUT loads; the card keeper) took the column
 * off the screen for as long as it worked, and the next tick put it back. Now the column is lent out instead (hud_lend):
 * what is on screen stays, the compositor reads no sprite pixel meanwhile, and the next tick redraws the sprite. */
void ovl_band_claim(void) { if (e_col) { col_claims++; if (e_col->want) hud_lend(e_col); }
                            if (e_ist) { if (e_ist->want) hud_show_sync(e_ist, 0); hud_invalidate(e_ist); ist_on = -1; } }
#else
void ovl_band_claim(void) {}                /* slim: no element borrows the band buffer any more */
#endif
/* frame guide segments for the current picture rect and setting (rebuilt only when something changed) */
static void guides_update(void)
{
    int x0, y0, x1, y1, a = 0, b = 0; hud_image_rect(&x0, &y0, &x1, &y1);
    int kind = feat_guide_lines(x0, y0, x1, y1, &a, &b);
#ifdef NOVA_G80
    int ca = 0, cb = 0; { int feat_guide_combo(int, int, int, int, int *, int *, int *, int *); if (feat_guide_combo(x0, y0, x1, y1, &a, &b, &ca, &cb)) kind = 3; }
#endif
    int key = kind | cfg.guides << 2 | cfg.guide_color << 6 | x0 << 9 | y0 << 19;
    if (key == g_key) return;
#ifdef NOVA_G80
    if (nat_hooked == 1 && !nat_own) {                                               /* 19 Dec: drawn by the camera's own GUI pass */
        nat_map_stale(); nat_n = 0; __asm volatile("dmb ish" ::: "memory");
        { u32 m = (osd(feat_guide_colour()) & 0xfefefe00u) | 0x000100ffu; nat_rgba = m; hud_set_under_mark(m); }   /* readouts draw over these */
        int n = nat_build(kind, x0, y0, x1, y1, a, b, ca, cb); __asm volatile("dmb ish" ::: "memory"); nat_n = n; nat_redraw = 1;
        kind = 0;                                                        /* NOVA's own pieces off */
    }
#endif
    g_key = key; ovl_counts[2]++;
    u32 irq; hud_lock(&irq);                                             /* re-shape the pool while the hook is out */
    for (int i = 0; i < NGUIDE; i++) if (e_guide[i]) e_guide[i]->want = 0;
    u32 c = osd(feat_guide_colour()); n_guides = 0;
#ifdef NOVA_G80
    c = HUD_UNDER_MARK(c);                                               /* 18 Dec: guides are drawn under icons/readouts */
    for (int i = 0; i < NGUIDE; i++) if (e_guide[i]) e_guide[i]->under = c;
#endif
    if (kind == 1) {                                                    /* letterbox: two horizontal lines, 20 segments each */
        int lw = x1 - x0, seg = (lw / 20) & ~3; if (seg > 72) seg = 72;
        for (int i = 0; i < 72 * 2; i++) spr_gh[i] = c;
        for (int l = 0; l < 2; l++) for (int k = 0; k < 20 && n_guides < NGUIDE; k++) { hud_elem *e = e_guide[n_guides++]; if (!e) continue;
            e->w = seg; e->h = 2; e->spr[0] = e->spr[1] = spr_gh; hud_place(e, x0 + (lw - 20 * seg) / 2 + k * seg, l ? b : a); e->seq++; e->want = 1; }
    } else if (kind == 2) {                                             /* pillarbox: two vertical lines, 16 segments each */
        int lh = y1 - y0, seg = lh / 16; if (seg > 60) seg = 60;
        for (int i = 0; i < 4 * 60; i++) { spr_gvl[i] = (i & 3) < 2 ? c : 0; spr_gvr[i] = (i & 3) >= 2 ? c : 0; }
        for (int l = 0; l < 2; l++) { int x = l ? b : a, xa = x & ~3; u32 *sp = (x - xa) < 2 ? spr_gvl : spr_gvr;
            for (int k = 0; k < 16 && n_guides < NGUIDE; k++) { hud_elem *e = e_guide[n_guides++]; if (!e) continue;
                e->w = 4; e->h = seg; e->spr[0] = e->spr[1] = sp; hud_place(e, xa, y0 + (lh - 16 * seg) / 2 + k * seg); e->seq++; e->want = 1; } }
    }
#ifdef NOVA_G80
    else if (kind == 3) {                                               /* 16:9 + 9:16: solid 16:9 lines (20 pieces each, as
                                           kind 1), dashed 9:16 (12 px dash / 12 px gap); a dash that would cross a 16:9 line
                                           is left out (two own pieces on one spot make one of them yield) */
        int lw = x1 - x0, seg = (lw / 20) & ~3; if (seg > 72) seg = 72;
        for (int i = 0; i < 72 * 2; i++) spr_gh[i] = c;
        for (int l = 0; l < 2; l++) for (int k = 0; k < 20 && n_guides < NGUIDE; k++) { hud_elem *e = e_guide[n_guides++]; if (!e) continue;
            e->w = seg; e->h = 2; e->spr[0] = e->spr[1] = spr_gh; hud_place(e, x0 + (lw - 20 * seg) / 2 + k * seg, l ? b : a); e->seq++; e->want = 1; }
        int lh = y1 - y0, vs = lh / 40, nd = 20; if (vs > 60) vs = 60;
        for (int i = 0; i < 4 * 60; i++) { spr_gvl[i] = (i & 3) < 2 ? c : 0; spr_gvr[i] = (i & 3) >= 2 ? c : 0; }
        for (int l = 0; l < 2; l++) { int x = l ? cb : ca, xa = x & ~3; u32 *sp = (x - xa) < 2 ? spr_gvl : spr_gvr;
            for (int k = 0; k < nd && n_guides < NGUIDE; k++) { int y = y0 + (lh - 2 * nd * vs) / 2 + 2 * k * vs;
                if ((y <= a + 2 && y + vs >= a - 1) || (y <= b + 2 && y + vs >= b - 1)) continue;
                hud_elem *e = e_guide[n_guides++]; if (!e) continue;
                e->w = 4; e->h = vs; e->spr[0] = e->spr[1] = sp; hud_place(e, xa, y); e->seq++; e->want = 1; } }
    }
#endif
    hud_unlock(irq);
}
/* NOVA task, menu closed, every loop (~30 ms): decide what is visible, redraw what changed, let the HUD write it */
void ovl_tick(u32 now)
{
#ifdef NOVA_G80
#ifdef NOVA_G80
    iso_tick(now);
#endif
    {   /* 22 Dec (owner photos): after about a minute of recording the camera slims its screen; its GUI pass then draws no
         * guides / darkening for NOVA. Every 0.5 s: 3 points on the first guide line; none in the guide colour -> ask for a
         * repaint (at most every 3 s, 3 times); if that repaint did not run the guide pass within 1 s, NOVA draws its own
         * pieces (nat_own) until the camera runs the pass again (it does when the full screen comes back) */
        static u32 wd_t, wd_rep, wd_chk, wd_calls; static int wd_try; u32 hud_peek(int x, int y);
        int n = nat_n;
        if (nat_own) { if (nat_calls != wd_calls) { nat_own = 0; wd_try = 0; g_key = d_key = s_key = -2; } }
        else if (wd_chk && now - wd_chk < 0x80000000u) { wd_chk = 0; if (nat_calls == wd_calls) { nat_own = 1; g_key = d_key = s_key = -2; } }
        else if (nat_hooked == 1 && n > 0 && nat_rgba && p_recording() && !menu_is_open() && !hud_hidden_reason() && now - wd_t >= 500u) { wd_t = now;   /* the slimmed screen is a recording thing: standby never repaints for this */
            int vt = nat_r[0][1] - nat_r[0][0] > nat_r[0][3] - nat_r[0][2], a = nat_r[0][vt ? 2 : 0] * 2, b0 = nat_r[0][vt ? 0 : 2] * 2, w = (nat_r[0][vt ? 1 : 3] - nat_r[0][vt ? 0 : 2]) * 2, seen = 0;
            for (int k = 1; k <= 3; k++) { int p = b0 + w * k / 4; if ((vt ? hud_peek(a, p) : hud_peek(p, a)) == nat_rgba) seen = 1; }
            if (seen) wd_try = 0;
            else if (wd_try < 3 && now - wd_rep >= 3000u) { wd_try++; wd_rep = now; wd_calls = nat_calls; wd_chk = now + 1000u; if (!wd_chk) wd_chk = 1; nat_redraw = 1; } }
        /* 22 Dec, later: NOVA's own darkening is written by the swap hook only (hud_set_fill). Should the camera not swap
         * for 1.5 s on its slimmed screen, one repaint brings a swap (at most 3 in a row) */
        { static u32 fp_t; static int fp_try;
          if (!nat_own || !hud_fill_pending() || menu_is_open() || hud_hidden_reason()) { fp_t = now; fp_try = 0; }
          else if (now - fp_t >= 1500u && fp_try < 3) { fp_try++; fp_t = now; nat_redraw = 1; } }
    }
    if (nat_redraw && !menu_is_open()) { nat_redraw = 0;                 /* the GUI pass draws guides only on a full repaint: ask for one */
        p_ui_call(0x001f67fcu | 1u, 0, 0, 0, 0); }   /* FW_REDRAW (G80), queued on the UI task */
#endif
#ifdef NOVA_G80
    { static int dm = -1; int m = hud_disp_mode(); if (m != dm) { static char t[24]; if (dm >= 0 && m != 0 && m != 1 && m != 3 && m != 10 && m != 11 && m != 12 && m != 13 && m != 14) { { const char *q = "DISP view "; for (int j = 0; j < 10; j++) t[j] = q[j]; } t[10] = (char)('0' + m / 10 % 10); t[11] = (char)('0' + m % 10); t[12] = 0; menu_toast(t, 2000); } dm = m; } }   /* G80: DISP values seen 3, 13 = GX80 enum (18 Dec); an unknown value shows a toast */
#endif
    char t[80]; int k = feat_chip_text(t);
#ifdef NOVA_G80
    /* 19 Dec (agreed): in the camera's clean view the EV readout and the Hz tag show for 2 s after the user acts (wheel
     * click, EC, ISO setting, Synchro Hz; never when Auto ISO follows the light); ISO out of reach = the ISO alone,
     * blinking, in the free bottom row */
    static u32 act_until; int clean = (hud_style() & HUD_ST_INFO_OFF) != 0, act;
    { extern u32 sg_user_key(void); static u32 ukey; static int primed;
      u32 u = sg_user_key() + (u32)cfg.sscan_hz * 7u + (u32)cfg.sscan * 0x3000000u;
      static u32 act_cap; static int last_iso;
      if (!primed) { primed = 1; ukey = u; } else if (u != ukey) { ukey = u; act_until = now + 2000; act_cap = now + 10000; }
      { int iso, ec, lim; if ((int)(act_until - now) > 0 && cfg.hud && sg_hud(&iso, &ec, &lim)) {   /* the glide your click started: */
            if (iso != last_iso && (int)(act_cap - now) > 0 && (int)(now + 700 - act_until) > 0) act_until = now + 700;   /* shown until the ISO */
            last_iso = iso; } } }                                                                                         /* rests 0.7 s (max 10 s) */
    act = (int)(act_until - now) > 0;
    if (clean && (k & 0xff) == 8 && !act) { int iso, ec, lim;
        if (cfg.hud && sg_hud(&iso, &ec, &lim) && lim) { char *p = t; p += fmt_int(p, iso); *p = 0; k = 9 | (int)(((now / 400) % 2) << 8); } }
#endif
    int feat_boot_chip_pending(void);
    int want_any = k || feat_boot_chip_pending() || cfg.guides || cfg.rec_frame2 || cfg.safe;
#ifdef NOVA_G80
    want_any |= (cfg.hud && cfg.sscan) || cfg.open_gate || (look_tag_style == 1 && cfg.hud);
#endif
    if (!ready || !hud_installed()) { if (!want_any || !ovl_init()) return; }
    /* chip */
    int same = k == chip_kind; for (int i = 0; same && (t[i] || chip_txt[i]); i++) if (t[i] != chip_txt[i]) same = 0;
#ifdef NOVA_G80
    /* 20 Dec 2026 (owner): while recording, a readout whose value changes (Smooth ISO's ISO, every frame in a glide) is
     * redrawn at most 10 times a second: each redraw is HUD work with IRQs off. The picture's gain still changes every
     * frame; only the number on screen follows at 10 Hz. A change of kind (message, mode) is shown at once. */
    { static u32 chip_t;
      if (!same && k == chip_kind && p_recording() && (u32)(now - chip_t) < 100u) same = 1;
      if (!same) chip_t = now; }
#endif
    if (!same) { for (int i = 0; i < 80; i++) { chip_txt[i] = t[i]; if (!t[i]) break; } chip_kind = k; hud_invalidate(e_chip); }
#ifdef NOVA_G80
    else if (chip_short) { static u32 cg; u32 g = natfont_gen(); if (g != cg) { cg = g; chip_short = 0; hud_invalidate(e_chip); } }   /* letters arrived: draw again */
#endif
    { int boot = (k & 0xff) == 5 || (k & 0xff) == 6;
#ifdef NOVA_G80
      boot = 0;                       /* port13 G80: the GX80's fixed boot spot (top centre, y 48) is native OSD on the G80
                                         (the chip gave way at once): the boot chip takes the free-spot search too */
#endif
      if (boot != chip_fixed) { u32 irq; hud_lock(&irq);
          if (boot) { e_chip->slot = HUD_SLOT_FIXED; hud_place(e_chip, CHIP_BOOT_X, CHIP_BOOT_Y); }
          else { e_chip->slot = HUD_SLOT_CHIP; e_chip->placed = 0; }
          hud_unlock(irq); chip_fixed = boot; if (!boot) hud_layout(); } }
#ifdef NOVA_G80
    { int m = (k & 0xff) == 7 ? 1 : (k & 0xff) == 8 ? 2 : (k & 0xff) == 9 ? 3 : 0, mw = 0;   /* 0 chip slot, 1 message, 2 EV readout, 3 ISO alone */
      if (m == 1) { mw = (g_text_w(&F_MD, t) + 32 + 3) & ~3; if (mw > MSG_W) mw = MSG_W; if (mw < 96) mw = 96; }
      if (m != chip_mode || mw != chip_mw) { u32 irq; hud_lock(&irq);
          e_chip->force = m == 1;                         /* 21 Dec (agreed): a message draws on top and never gives way (the
                                                             camera's menu / playback still hide it: hidden reason) */
          if (m == 1) { e_chip->slot = HUD_SLOT_FIXED; e_chip->w = mw; e_chip->h = MSG_H; hud_place(e_chip, (SCR_W - mw) / 2, MSG_Y); }
          else if (m == 2) { e_chip->slot = HUD_SLOT_FIXED; e_chip->w = EV_W; e_chip->h = EV_H; hud_place(e_chip, EV_X, EV_Y); }
          else if (m == 3) { e_chip->slot = HUD_SLOT_FIXED; e_chip->w = ISO_W; e_chip->h = ISO_H; hud_place(e_chip, ISO_X, ISO_Y); }
          else { e_chip->slot = HUD_SLOT_CHIP; e_chip->w = CHIP_W; e_chip->h = CHIP_H; e_chip->placed = 0; }
          e_chip->seq++; hud_unlock(irq); hud_invalidate(e_chip); chip_mode = m; chip_mw = mw; if (!m) hud_layout(); }
      e_chip->info = (m == 2 && act) || m == 3 || m == 1 ? 0 : 1; }   /* messages show in clean view too (agreed 21 Dec) */
    { u32 inf = act ? 0 : 1; if (e_ist) e_ist->info = inf; for (int i = 0; i < 2; i++) if (e_isd[i]) e_isd[i]->info = inf; }
    { int s = !(cfg.hud && cfg.sscan) ? 0 : sscan_locked() > 0 ? 2 : sscan_cv() ? 1 : 0;   /* 2 holds the shutter, 1 on but not acting */
      /* 21 Dec (agreed): the Hz is the SYNC row of the tag column in both styles (no tag on the shutter any more). A turn
       * of the shutter wheel while Synchro holds it: why nothing moves, 2 s, at most every 5 s */
      static u32 hn0, held_t; u32 hn = sscan_held();
      if (hn != hn0) { hn0 = hn; extern u32 sscan_held_why(u32 *hz); u32 wz, why = sscan_held_why(&wz);
        if (s == 2 && (why || (u32)(now - held_t) > 5000u)) { held_t = now; char m[48]; m[0] = 0; char *p;   /* flicker-safe limits: every click */
          extern int sh_ang; extern u32 sh_angle10(void); extern char *sh_fmt_angle(char *p, u32 a10);
          if (why >= 4 || (!why && sh_ang)) { p = sh_fmt_angle(s_cat(m, why == 4 ? "Smallest angle: " : why == 5 ? "Largest angle: " : "Shutter held: "), sh_angle10()); }
          else if (!why) { p = s_cat(m, "Shutter held: Synchro "); int hz = cfg.sscan_hz;
              p += fmt_int(p, hz / 100); if (hz % 100) { *p++ = '.'; *p++ = (char)('0' + (hz / 10) % 10); } *p++ = 'H'; *p++ = 'z'; *p = 0; }
          else { p = s_cat(m, why == 2 ? "Fastest flicker-safe: 1/" : "Slowest flicker-safe: 1/"); p += fmt_int(p, (int)(wz / 100));
              if (wz % 100) { *p++ = '.'; *p++ = (char)('0' + (wz / 10) % 10); } *p = 0; }
          feat_note(m, 3000); } }
      ss_on = s; }
#if EVT_DIAG                                         /* 21 Dec diag (hud.c hud_evt), as a message once 20 live-view frames were seen and
                                                        again 2 s after t / d stop counting: "EVT t<n> d<n> s<n>/<n>" */
    { extern volatile u32 hud_evt[4]; static u32 k0 = ~0u, k1, kt; u32 kn = hud_evt[0] + hud_evt[1];
      if (kn != k1) { k1 = kn; kt = now; }
      else if (k1 != k0 && (u32)(now - kt) > 2000u && hud_evt[2] + hud_evt[3] >= 20u) { k0 = k1; char m[56], *q = m; m[0] = 0; q = s_cat(q, "EVT t");
          q += fmt_int(q, (int)hud_evt[0]); *q++ = ' '; *q++ = 'd'; q += fmt_int(q, (int)hud_evt[1]); *q++ = ' '; *q++ = 's';
          q += fmt_int(q, (int)hud_evt[2]); *q++ = '/'; q += fmt_int(q, (int)hud_evt[3]); *q = 0; feat_note(m, 4000); } }
#endif
    int nat = look_tag_style == 1, ss_s = ss_on;
    { int iso, ec, lim, on = cfg.hud && sg_hud(&iso, &ec, &lim) != 0;   /* the camera's ISO is a setting while Smooth ISO runs */
      if (iso_hooked == 1) on = 0;                                       /* the camera's icon shows the real ISO itself: no dim */
      if (on != ist_on) { ist_on = on; hud_show(e_ist, on); hud_show(e_isd[0], on); hud_show(e_isd[1], on); } }
    { og_info_t oi; int amb = 0, gate = 0;              /* 21 Dec (agreed): the GATE row of the tag column, both styles */
      static int okey = -1, pend, was_hid = 1, lastm = -1;
      if (og_tag_mode != lastm && og_tag_mode == 3) og_tag_off = 1;   /* NOVA.CFG og_tag 3 (Off) from before On / Off: migrate */
      og_tag_mode = og_tag_off ? 3 : 2; lastm = og_tag_mode;           /* og_tag still written, so an older NOVA reads it */
      int hid = hud_hidden_reason() || menu_is_open();
      if (cfg.open_gate) { og_info(-1, 0, &oi); int key = 1 + (oi.set + 1) + 8 * oi.why + 64 * oi.area + 256 * oi.asp;
          amb = oi.set < 0 && oi.why != OGW_OFF;
          gate = !og_tag_off && (oi.set >= 0 || amb);
          if (key != okey) { okey = key; pend = 1; } }   /* power-on, Open Gate / Image Area / Rec Quality change, pause end */
      else { okey = -1; pend = 0; }
      if ((pend || was_hid) && !hid) {                    /* paused: why, as a 3 s message, once it can be seen (and again
                                                             each time live view comes back) */
          pend = 0; if (amb) { char h[48]; og_hint(&oi, h); if (h[0]) feat_note(h, 3000); } }
      was_hid = hid;
#if COL_DIAG                                         /* 21 Dec diag: why the tag column gave way (hud.c YDIAG must be 1 too) */
      { extern volatile u32 pdg_n, pdg_x, pdg_y, pdg_lv; static u32 p0;        /* what kept it off the screen edge */
        if (pdg_n != p0) { p0 = pdg_n; char m[48], *q = m; static const char hx[] = "0123456789abcdef";
            *q++ = 'P'; *q++ = ' '; q += fmt_int(q, (int)pdg_x); *q++ = ','; q += fmt_int(q, (int)pdg_y); *q++ = ' ';
            for (int k = 28; k >= 0; k -= 4) *q++ = hx[(pdg_lv >> k) & 15]; *q = 0; feat_note(m, 3000); } }
      { extern volatile u32 ydg_n, ydg_x, ydg_y, ydg_v, ydg_b, ydg_path, ydg_sp; static u32 n0;   /* 21 Dec diag (hud.c YDIAG) */
        if (ydg_n != n0) { n0 = ydg_n; char m[80], *q = m;      /* Y<n> <h|t><buf> <count> x0,y0-x1,y1 o<same> */
            *q++ = 'Y'; q += fmt_int(q, (int)(ydg_n % 100)); *q++ = ' '; *q++ = ydg_path == 1 ? 'h' : 't'; *q++ = (char)('0' + (ydg_b & 1));
            *q++ = ' '; q += fmt_int(q, (int)ydg_v); *q++ = ' ';
            q += fmt_int(q, (int)(ydg_x & 0xffff)); *q++ = ','; q += fmt_int(q, (int)(ydg_y & 0xffff)); *q++ = '-';
            q += fmt_int(q, (int)(ydg_x >> 16)); *q++ = ','; q += fmt_int(q, (int)(ydg_y >> 16));
            *q++ = ' '; *q++ = 'o'; *q++ = (char)('0' + ((ydg_b >> 16) & 1)); *q = 0;
            feat_note(m, 3000); } }
#endif
      /* the tag column: rebuilt each tick, redrawn when its text or hollow tags change */
      if (e_col) { char c[160], *p = c; int hol = 0, rows = 0, cw = 0;
          { if (nat) feat_tag_rows(p); else { p[0] = '\x01'; p[1] = 0; } while (*p) p++;
              *p++ = '\x01'; *p = 0;
              if (gate) { og_ctext(&oi, p); while (*p) p++; if (amb) hol |= 4; }
#if COL_DIAG && COL_CNT                              /* counters in the GATE row: the sprite changes each yield (leaves copies) */
              { u32 v[4] = { e_col->n_yield, col_claims, g80_dg_fail, g80_dg_ret }; static const char L[4] = { 'y', 'c', 'f', 'r' };
                for (int k = 0; k < 4; k++) { *p++ = ' '; *p++ = L[k]; *p++ = (char)('0' + v[k] / 10 % 10); *p++ = (char)('0' + v[k] % 10); } *p = 0; }
#endif
              *p++ = '\x01'; *p = 0;
              if (ss_s) { extern int sh_ang; if (sh_ang) { extern u32 sh_angle10(void); extern char *sh_fmt_angle(char *p, u32 a10); p = sh_fmt_angle(p, sh_angle10()); hol |= 16; }   /* 21 Dec: ANGL row */
                          else { int hz = cfg.sscan_hz; p += fmt_int(p, hz / 100); if (hz % 100) { *p++ = '.'; *p++ = (char)('0' + (hz / 10) % 10); } *p++ = 'H'; *p++ = 'z'; *p = 0; }
                          if (ss_s == 1) hol |= 8; }
              { extern int g9_ae_expo_tag(char *p); char x[24]; int xs = cfg.hud ? g9_ae_expo_tag(x) : 0;   /* 22 Dec (agreed): EXPO row */
                if (xs) { *p++ = '\x01'; for (const char *q = x; *q; ) *p++ = *q++; *p = 0; if (xs == 2) hol |= 32; } }
              for (const char *r = c; ; ) { const char *e0 = r; while (*r && *r != '\x01') r++;   /* rows, and the widest name: the box */
                  if (r > e0) { char nm[64]; int n = (int)(r - e0) < 63 ? (int)(r - e0) : 63; for (int i = 0; i < n; i++) nm[i] = e0[i]; nm[n] = 0;
                                rows++; int a = g_text_w(&F_MD, nm); if (a > cw) cw = a; }                       /* is only as wide as the text */
                  if (!*r) break; r++; }
              { static const char *const tg[6] = { "LOOK", "LUT", "GATE", "SYNC", "ANGL", "EXPO" }; int tw = 0; for (int i = 0; i < 6; i++) { int a = g_text_w(&F_SM, tg[i]); if (a > tw) tw = a; } cw += tw + 12 + 6 + 6; }   /* as feat_draw_tags */ cw = (cw + HUD_ALIGN - 1) & ~(HUD_ALIGN - 1); if (cw > COL_W) cw = COL_W; }
          int same = hol == col_hol; for (int i = 0; same && (c[i] || col_txt[i]); i++) if (c[i] != col_txt[i]) same = 0;
          if (!same || rows != col_rows || cw != col_w) { u32 irq;
              for (int i = 0; i < 160; i++) { col_txt[i] = c[i]; if (!c[i]) break; } col_hol = hol;
              if (rows != col_rows || cw != col_w) { hud_lock(&irq); e_col->h = rows ? rows * 24 : 24; if (cw) e_col->w = cw; e_col->placed = 0; e_col->seq++; hud_unlock(irq); }
              col_rows = rows; col_w = cw; if (rows) hud_invalidate(e_col); if (col_once) hud_show(e_col, rows != 0); if (rows) hud_layout(); col_t = now; }
          /* 22 Dec 2026 (owner videos: the column blinked about four times while the camera started; lending it to the band
           * users did not cure it). At power-on its rows fill in one by one (LOOK, LUT after the scan, GATE) and the band
           * buffer is busy with the .cube cache: every change took it off and placed it again. It now first shows once its
           * text, size and the band buffer have been quiet for 0.8 s; from then on as before. */
          if (!col_once) { static u32 cl0; if (col_claims != cl0) { cl0 = col_claims; col_t = now; }
              if (rows && (u32)(now - col_t) >= 800u) { col_once = 1; hud_invalidate(e_col); hud_show(e_col, 1); hud_layout(); }
              else if (e_col->want) hud_show(e_col, 0); }
          e_col->info = !(gate && amb); } }
#endif
    if ((e_chip->want != 0) != (k != 0)) hud_show(e_chip, k != 0);
    /* recording frame */
    int rf = cfg.rec_frame2 && p_recording();
    for (int i = 0; i < NREC; i++) if (e_rec[i] && (e_rec[i]->want != 0) != rf) e_rec[i]->want = rf;
    /* frame guides, darkening outside them, safe area */
    guides_update(); dim_update(); safe_update();
#ifdef NOVA_G80
    nat_map_build();
#endif
    hud_tick(now);
}
/* menu opens / closes (fw.c): elements hidden by the HUD's menu-frame mode; the band goes back to the menu */
void ovl_menu(int open)
{
    if (open) { ovl_band_claim(); if (!ready) ovl_init(); }
}
