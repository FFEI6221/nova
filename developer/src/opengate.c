/* opengate.c — NOVA open gate (GX80 firmware v1.2): 4:3 24p movie from the full-height sensor readout.
 * Findings: map/video-fix.md (§§23–30), map/sensor-readout-handoff.md. RAM-only; every site is checked against its
 * v1.2 bytes before anything is written; everything is restored by og_set(OG_OFF) or a power cycle.
 *
 * Chain (all proven on the camera, build 15/21):
 *  - qid 0x28 (Rec Quality 4K 24p) -> key 0x94 (0x32b508): the firmware's own 3328x2496 4:3 24.00p key, engine mode 41,
 *    encoder entry 21; not a 4K-Photo key (key 0x7c stayed 29.97-labelled and stopped after ~4 s). 23.976: key 0x94's
 *    key-table row (postboot2 0x1037c44/48) 41 -> 46 = entry 26.
 *  - "pro" range of 0x2d7340 cut (0x2d734a) so key 0x94 gets AAC like a normal movie key.
 *  - 0x36bc7a: movie aspect 0x100 for qid 0x28; 0xfa7fa: capture-window 16:9 request -> 4:3 index.
 *  - sensor: the 24p full-width set of expo.c (camera id 0x0d -> row 14 -> LVM 35, sensor drive id 0x40000024, timing
 *    row 21 at 24.000 / 23.976) with sensor mode 1 (full-height descriptor) = c24_full, and the sensor's own window in
 *    driver case 5 (0x1090f8): movw first row / last row / N-1 / N at 0x1091fa / 0x109200 / 0x10920a / 0x109216.
 *  - capture request 4128x3096 (0xf97a4 width movw, 0xf98dc 4:3 height movw): 307 Mpx/s at 24p; the full 4592x3448
 *    (380 Mpx/s) loses the bottom of many frames (pipeline throughput), 4128x3096 is clean (owner).
 * og24_allow: 6 = 24.00 (default), 7 = 23.976, 4 / 5 = internal fallback without the sensor/window part (3650x2740,
 * 24.00 / 23.976), 0 = refused. og_win_w / og_win_h, og_fh_start / og_fh_end / og_fh_n: tunable over USB (write through
 * the CPU, then switch the open gate off/on). og_uv ("Ultraviolet"): even start row = swapped Bayer phase. */
#include "plat.h"

enum { OG_OFF = 0, OG_43 = 1 };
int c24_fw_raw(int on, int exact24); extern int c24_full;
int c24_state_get(void);

#ifndef NOVA_G80
typedef struct { u32 addr; u8 n; u8 orig[4]; u8 val[4]; } og_w;
static int og_match(u32 a, const u8 *b, u32 n) { for (u32 i = 0; i < n; i++) if (p_peek8(a + i) != b[i]) return 0; return 1; }
static void og_put(u32 a, const u8 *b, u32 n) { if (!og_match(a, b, n)) p_code_patch(a, b, n); }

static const og_w GC[] = {
    { 0x0032b508, 2, {0x79,0x20}, {0x94,0x20} },   /* qid 0x28 -> key 0x94 */
    { 0x0036bc7a, 2, {0x4a,0x28}, {0x28,0x28} },   /* movie aspect 0x100 for qid 0x28 */
    { 0x000fa7fa, 2, {0x02,0x20}, {0x00,0x20} },   /* capture window: 16:9 request -> 4:3 index */
    { 0x002d734a, 2, {0x11,0x28}, {0x09,0x28} },   /* "pro" range 0x89..0x92: key 0x94 -> AAC */
};
static const og_w G23[] = {                         /* 23.976: key 0x94 -> engine mode 46 (entry 26) */
    { 0x01037c44, 4, {41,0,0,0}, {46,0,0,0} },
    { 0x01037c48, 4, {41,0,0,0}, {46,0,0,0} },
};
/* sensor window (case 5) and capture request: movw sites, register, original bytes */
static const u32 FH_ADDR[6] = { 0x001091fa, 0x00109200, 0x0010920a, 0x00109216, 0x000f97a4, 0x000f98dc };
static const u8 FH_RD[6] = { 0, 0, 1, 7, 7, 0 };
static const u8 FH_ORIG[6][4] = { {0x40,0xf2,0xa1,0x10}, {0x40,0xf6,0x55,0x40}, {0x40,0xf6,0xc5,0x21}, {0x40,0xf6,0xc6,0x27},
                                  {0x41,0xf2,0xf0,0x17}, {0x40,0xf6,0x78,0x50} };
#define NA(a) (sizeof (a) / sizeof (a)[0])

volatile u32 og24_allow = 6;
volatile u32 og_fh_start = 0x23, og_fh_end = 0xde3, og_fh_n = 0xdce, og_win_w = 4128, og_win_h = 3096;
int og_uv;
static int applied, kind;

static void enc_movw(u8 *o, u32 rd, u32 imm)
{
    u32 h1 = 0xf240u | (((imm >> 11) & 1u) << 10) | ((imm >> 12) & 0xfu), h2 = (((imm >> 8) & 7u) << 12) | (rd << 8) | (imm & 0xffu);
    o[0] = (u8)h1; o[1] = (u8)(h1 >> 8); o[2] = (u8)h2; o[3] = (u8)(h2 >> 8);
}
static int fh_ok(void)
{
    return (og_fh_start & 1u) && og_fh_end > og_fh_start && og_fh_n < 0xfff0u
        && og_win_w >= 2000u && og_win_w <= 4592u && og_win_h >= 1500u && og_win_h <= 3448u && !(og_win_w & 1u) && !(og_win_h & 1u);
}
static void fh_write(void)                          /* write the six movw from the current variables */
{
    u32 v[6] = { og_uv ? og_fh_start - 1u : og_fh_start, og_fh_end, og_fh_n - 1u, og_fh_n, og_win_w, og_win_h }; u8 b[4];
    for (u32 i = 0; i < 6; i++) {
        if (i >= 4 && og_win_w == 4592u && og_win_h == 3448u) { og_put(FH_ADDR[i], FH_ORIG[i], 4); continue; }   /* stock full request */
        enc_movw(b, FH_RD[i], v[i]); og_put(FH_ADDR[i], b, 4);
    }
}
static void restore_all(void)
{
    for (u32 i = 0; i < NA(GC); i++) og_put(GC[i].addr, GC[i].orig, GC[i].n);
    for (u32 i = 0; i < NA(G23); i++) og_put(G23[i].addr, G23[i].orig, G23[i].n);
    for (u32 i = 0; i < 6; i++) og_put(FH_ADDR[i], FH_ORIG[i], 4);
    c24_fw_raw(0, 0);
    applied = 0; kind = 0;
}
static int drive_4kphoto(void) { return (p_peek32(0x01f600c8 + 0x170) & (1u << 25)) || p_call(0x002b19bcu | 1, 0, 0, 0, 0) == 1; }

int og_state(void) { return applied ? OG_43 : OG_OFF; }
int og_is24(void) { return applied; }
int og_is24c(void) { return applied && (kind == 4 || kind == 6); }      /* 24.00p files (need the playback fix) */
int og_is24c23(void) { return applied && (kind == 5 || kind == 7); }
int og_fh_active(void) { return applied && kind >= 6; }

/* mode: OG_OFF restores. Returns 0 ok, <0 refused (nothing written). */
int og_set(int mode)
{
    if (mode == OG_OFF) { if (!applied) return 0; if (p_recording()) return -2; restore_all(); return 0; }
    if (applied) return 0;
    if (p_recording()) return -2;
    if (p_peek8(0x01f600c8 + 0x15c) != 5) return -3;                       /* Rec Format MP4 */
    if (drive_4kphoto()) return -4;                                          /* case 5 belongs to 4K Photo then */
    if ((p_peek16(0x01f5d0c8 + 0x34e) & 0xf00) != 0x100u) return -6;        /* still Aspect Ratio 4:3 */
    if (p_peek8(0x01f600c8 + 0x1db) != 0x28) return -7;                     /* Rec Quality 4K 24p */
    if (c24_state_get()) return -9;
    u32 k = og24_allow;
    if (k < 4 || k > 7) return -10;
    if (k >= 6 && !fh_ok()) return -11;
    for (u32 i = 0; i < NA(GC); i++) if (!og_match(GC[i].addr, GC[i].orig, GC[i].n)) return -1;
    for (u32 i = 0; i < NA(G23); i++) if (!og_match(G23[i].addr, G23[i].orig, G23[i].n)) return -1;
    for (u32 i = 0; i < 6; i++) if (!og_match(FH_ADDR[i], FH_ORIG[i], 4)) return -1;
    c24_full = k >= 6;
    int r = c24_fw_raw(1, k == 4 || k == 6);
    c24_full = 0;
    if (r < 0) return r == -9 ? -9 : -1;
    if (k == 5 || k == 7) for (u32 i = 0; i < NA(G23); i++) og_put(G23[i].addr, G23[i].val, G23[i].n);
    for (u32 i = 0; i < NA(GC); i++) og_put(GC[i].addr, GC[i].val, GC[i].n);
    if (k >= 6) fh_write();
    applied = 1; kind = (int)k;
    return 0;
}
/* re-write the sensor/window instructions from the variables (Ultraviolet toggle, USB tuning); not while recording */
void og_uv_changed(void) { if (applied && kind >= 6 && !p_recording() && fh_ok()) fh_write(); }
/* slow loop: never leave case 5 patched in stock 4K Photo */
int og_fh_poll(void) { if (applied && !p_recording() && drive_4kphoto()) { restore_all(); return 1; } return 0; }
#else /* NOVA_G80 */
/* G80 1.6 open gate 4:3 24p (18 Dec 2026, camera-verified: clip P1080217 3328x2496 24p AAC, 132/132 frames clean).
 * Same sensor as the GX80 (timing sub-tables byte-identical; G80 mode 10 = GX80 mode 9), so the GX80 full-height chain
 * ports 1:1; the G80 needs three extra sites because its movie pipeline sizes its buffers itself:
 *  - qid 0x2d (Rec Quality 4K 24p) -> key 0x96 (3328x2496 4:3 24.00p, size class 6, twin of GX80 0x94); class 3 -> 1 (AAC)
 *  - movie aspect 4:3 for qid 0x2d (0x33461a); capture window 16:9 -> 4:3 index (0x1289d2)
 *  - sensor: rows {2,18,24,24} and {0xb,18,24,24} LVM 24 -> 36; LVM 36 = sensor mode 1 (full height), 24p, drive 0x40000024;
 *    timing row 22 = (mode 1, 2398, NREC) with NREC/NSUB built from the mode-10 29.97 record + GX80 full_height values;
 *    sensor window movw block 0x14321e.. (rows 0x23..0xde3, N 0xdce, = GX80 0x1091fa..)
 *  - capture request 4128x3096 (0x12793e / 0x127ace)
 *  - raw size picker 0x127846: video takes the aspect branch (NOPs 0x12795a, 0x12796c), 4:3 = 4128x3096 (0x127970/76)
 *  - YUV size switch 0x18d838: 3840x2160 (index 3) -> 3328x2496 code (index 5): tbb byte 0x18d865
 * The last two are global while applied (they would make FHD 4:3 and 4K 16:9 wrong), so the patches are only in place
 * while Rec Quality is 4K 24p: og_poll() applies / pauses them (never while recording). 4592x3448 (full sensor) tears
 * the bottom of most frames at 24p (pipeline throughput, as on the GX80): 4128x3096 is the clean maximum. */
#define GA(h, l) (((u32)(h) << 12) | (u32)(l))           /* G80 address in two parts: kept out of the v1.2 address rewrite */
#define G80_S         0x01f600c8u
#define G80_QUALITY   (G80_S + 0x276u)                    /* Rec Quality: 0x2d = 4K 24p */
#define G80_FORMAT    (G80_S + 0x1f8u)                    /* Rec Format: 5 = MP4 */
typedef struct { u32 a; u8 n; u32 o, v; } og_w;
static og_w W[] = {
    { GA(0x2cf,0x1b6), 2, 0x2079, 0x2096 },               /* qid 0x2d -> key 0x96 */
    { GA(0x536,0xdb8), 4, 3, 1 },                         /* key 0x96 class 3 -> 1 (AAC, as GX80 0x2d734a) */
    { GA(0x334,0x61a), 2, 0x284f, 0x282d },               /* movie aspect 4:3 for qid 0x2d */
    { GA(0x128,0x9d2), 2, 0x2002, 0x2000 },               /* capture window 16:9 -> 4:3 */
    { GA(0x6f8,0x734), 4, 0xffff, 1 },                    /* LVM 36: sensor mode 1 */
    { GA(0x6f8,0x7d4), 2, 0xffff, 24 },                   /*         nominal fps */
    { GA(0x6f8,0x848), 2, 0xffff, 0x95e },                /*         fps x100 */
    { GA(0x6f8,0x994), 4, 0xffff, 3 },
    { GA(0x6f8,0x998), 4, 0xffff, 1 },
    { GA(0x6f8,0xad4), 4, 0xffff, 0x40000024 },           /*         sensor drive id */
    { GA(0x6fd,0x560), 4, 0xb, 1 },                       /* timing row 22: mode 1 */
    { GA(0x6fd,0x564), 4, 0, 0x95e },                     /*                2398 */
    { GA(0x6fd,0x568), 4, 0x006fc378, 0 },                /*                -> nrec (filled in og_apply) */
    { GA(0x6f8,0x404), 4, 0x18, 0x24 },                   /* row {0xb,18,24,24}: LVM 24 -> 36 */
    { GA(0x6f8,0x378), 4, 0x18, 0x24 },                   /* row {2,18,24,24}: LVM 24 -> 36 */
    { GA(0x143,0x21e), 4, 0x10a1f240u, 0x0023f240u },     /* sensor window: first row 0x23 */
    { GA(0x143,0x224), 4, 0x4055f640u, 0x50e3f640u },     /*                last row 0xde3 */
    { GA(0x143,0x22e), 4, 0x21c5f640u, 0x51cdf640u },     /*                N-1 0xdcd */
    { GA(0x143,0x23a), 4, 0x27c6f640u, 0x57cef640u },     /*                N 0xdce */
    { GA(0x127,0x93e), 4, 0x17f0f241u, 0x0720f241u },     /* capture request width 4128 (movw r7) */
    { GA(0x127,0xace), 4, 0x5078f640u, 0x4018f640u },     /* capture request height 3096 (movw r0) */
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },               /* raw size picker: video takes the aspect branch */
    { GA(0x127,0x96c), 2, 0xd00c, 0xbf00 },               /*                  16:9 index also -> 4:3 sizes */
    { GA(0x127,0x970), 4, 0x2074f640u, 0x4018f640u },     /*                  4:3 raw height 3096 */
    { GA(0x127,0x976), 4, 0x51f0f640u, 0x0120f241u },     /*                  4:3 raw width 4128 */
    { GA(0x18d,0x864), 2, 0x043b, 0x143b },               /* YUV size switch: 3840x2160 -> 3328x2496 */
    { GA(0x13d,0x162), 4, 0x21092010u, 0x21032004u },     /* movie display ratio {16,9} -> {4,3}: the LCD frame while recording
                                                            is fitted to it (720x404 -> 640x480); format stays 0x315 */
    { GA(0x271,0x386), 4, 0xf8e1f001u, 0 /* bl og_lv_fmt */ },   /* LV format: the standby chooser's bl 0x27254c (upstream PR #18 on
                                                            the GX85). A plain movw 0x123 here froze the picture at record start
                                                            (hardware 18 Dec, lcd1): 4:3 only while not recording */
};
/* 19 Dec: 25p / 30p were tried (key 0x95 = the 4K Photo 4:3 readout 3568x2676, files clean) and removed: that readout is
 * narrower than native 4K 30p (about 80 % of its width, clips P1080276/P1080277), so it is a 4:3 crop, not open gate.
 * At full detail only 24p has the throughput for native width plus more height (docs/G80-STATUS.md). */
/* 19 Dec (test): 3:2 29.97p (Rec Quality 4K 30p, qid 0x28) at near-full width. Key 0x93 (3504x2336 29.97p, engine modes
 * 0x1d/0x1e = the 4K Photo 3:2 30p chain, stock raw 3786x2524) keeps its own sensor set; only its 3:2 raw size grows to
 * 4056x2704 (329 Mpx/s, untested between 307 clean and 380 torn). The sensor line time is fixed (VMAX x rate = 85.7k
 * lines/s), so 30p allows about 2780 rows; the camera's full-width 30p mode 10 reads 2720. Aspect index 1 = 3:2. */
static og_w W32[] __attribute__((unused)) = {
    { GA(0x2ce,0xffa), 2, 0x2478, 0x2493 },               /* 4K 30p/25p chooser default key 0x78 -> 0x93 */
    { GA(0x536,0xcf8), 4, 3, 1 },                         /* key 0x93 class 3 -> 1 (AAC) */
    { GA(0x334,0x61a), 2, 0x284f, 0x2828 },               /* movie aspect "r6" for qid 0x28 */
    { GA(0x334,0x5de), 4, 0x1600f240u, 0x2600f240u },     /* r6 = 0x100 (4:3) -> 0x200 (3:2) */
    { GA(0x128,0x9d2), 2, 0x2002, 0x2001 },               /* capture window 16:9 -> 3:2 index */
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },               /* raw size picker: video takes the aspect branch */
    { GA(0x127,0x97c), 4, 0x60caf640u, 0x60d0f640u },     /*                  3:2 raw width 3786 -> 3792 */
    { GA(0x127,0x982), 4, 0x10dcf640u, 0x10e0f640u },     /*                  3:2 raw height 2524 -> 2528 */
    { GA(0x18d,0x864), 2, 0x043b, 0x0b3b },               /* YUV size switch: 3840x2160 -> 3504x2336 (index 4) */
    { GA(0x13d,0x162), 4, 0x21092010u, 0x21022003u },     /* movie display ratio {16,9} -> {3,2} */
    /* og32a (above only) recorded clean but as a 1:1 crop (84 % width, P1080286): key 0x93 keeps the 4K 30p sensor mode 8
     * (2366 rows). og32b: the 4K 30p rows -> LVM 34 = the camera's own full-width 30p mode 10 (2720 rows, timing row 20,
     * drive 0x40000024, used natively by camera id 0xd), and the capture request 4056 x 2704: 98.3 % width, +16.5 % height
     * (P1080288, SIFT), no tearing, but 35 of 315 frames purple (white balance) in bursts. og32c: 3920 x 2614 = 307 Mpx/s:
     * 95.0 % / +12.6 % (P1080290/P1080294), no purple, but stale tiles from ~13 s of recording on (the pipeline falls behind
     * at 30 frames/s; 24p at 306 Mpx/s stays clean, P1080293). og32d: 3792 x 2528 = 287 Mpx/s, the native 4K 30p rate. */
    { GA(0x6f8,0x260), 4, 0x16, 0x22 },                   /* row {2,18,22,30}: LVM 22 -> 34 */
    { GA(0x6f8,0x3f0), 4, 0x16, 0x22 },                   /* row {0xa,18,22,30}: LVM 22 -> 34 */
    { GA(0x127,0x93e), 4, 0x17f0f241u, 0x67d0f640u },     /* capture request width 4592 -> 3792 (movw r7) */
    { GA(0x127,0xb06), 4, 0x30f8f640u, 0x10e0f640u },     /* capture request 3:2 height 3064 -> 2528 */
};
/* 19 Dec (test og34a): Open Gate 4:3 30p from the whole sensor at 2x2 (sensor mode 4 = LVM 18: 2320x1750 delivered,
 * 29.97, drive 0x1000000d, the photo live-view family; its timing row (4, 2997) is stock). Key 0x95 (3328x2496 29.97p);
 * all 4K 30p rows (camera ids 2 / 0xa at LVM 22, 0xd at LVM 34) -> LVM 18; raw and capture 2304x1728 (in delivered
 * pixels), upscaled 1.44x to 3328x2496. Result (P1080296): mode 4 did not engage. The file was a 1:1 crop of about
 * 56 % x 74 % of native 4K, with a garbage first frame and the crop position jumping per frame: LVM 18 is a photo
 * live-view entry (drive family 1, a994 {2,0}) and the movie path does not take it. og34b (in progress): a new LVM 37
 * built like the 24p LVM 36 = sensor mode 4, 29.97, a994 {3,1}, the movie drive 0x40000024 of mode 10. Result: the
 * live LVM readout showed 37(4) at record start (mode 4 engaged), but purple flashes, noise and a crash after ~20 s, and
 * recording could not be stopped: mode 4's timing records (rows 4 / 12) are photo live-view ones with no movie sub-table
 * (record +0x1c = 0). og34c (test): a movie record for mode 4 at 29.97 (build_nrec4): the stock row-12 record with the
 * FHD mode-2 2x2 movie fields and sub-table, rows 1316 -> 1716 (descriptor 1768 - 52 as mode 2), the row-linked fields
 * moved as between modes 8 and 10 (0x112 / 0x24 by 0.7235 per row, 0x106 / 0x110 / 0x13c by 1/4), 29.97 rate fields as
 * mode 8; raw and capture 2272x1704 (4:3). */
#define OG34_SPLIT 1                                      /* og34s: does the 4K path take 2x2 data at all (stock FHD mode 2)? */
static og_w W34[] __attribute__((unused)) = {
    { GA(0x2ce,0xffa), 2, 0x2478, 0x2495 },               /* 4K 30p/25p chooser default key 0x78 -> 0x95 */
    { GA(0x536,0xd78), 4, 3, 1 },                         /* key 0x95 class 3 -> 1 (AAC) */
    { GA(0x334,0x61a), 2, 0x284f, 0x2828 },               /* movie aspect 4:3 for qid 0x28 */
    { GA(0x128,0x9d2), 2, 0x2002, 0x2000 },               /* capture window 16:9 -> 4:3 */
#ifndef OG34_SPLIT
    { GA(0x6f8,0x738), 4, 0xffff, 4 },                    /* LVM 37: sensor mode 4 (whole sensor 2x2) */
    { GA(0x6f8,0x7d6), 2, 0xffff, 30 },                   /*         nominal fps */
    { GA(0x6f8,0x84a), 2, 0xffff, 0xbb5 },                /*         fps x100 (2997) */
#else                                                     /* og34s split test: LVM 37 = a copy of FHD LVM 26 */
    { GA(0x6f8,0x738), 4, 0xffff, 2 },                    /* LVM 37: sensor mode 2 (FHD 2x2 strip) */
    { GA(0x6f8,0x7d6), 2, 0xffff, 60 },
    { GA(0x6f8,0x84a), 2, 0xffff, 5994 },
#endif
    { GA(0x6f8,0x99c), 4, 0xffff, 3 },                    /*         movie class, as LVM 22 / 34 */
    { GA(0x6f8,0x9a0), 4, 0xffff, 1 },
#ifndef OG34_SPLIT
    { GA(0x6f8,0xad8), 4, 0xffff, 0x40000024 },           /*         movie drive id (mode 10's) */
#else
    { GA(0x6f8,0xad8), 4, 0xffff, 0x40000005 },           /*         FHD 60p drive (LVM 26's) */
#endif
    { GA(0x6f8,0x260), 4, 0x16, 0x25 },                   /* row {2,18,22,30}: LVM 22 -> 37 */
    { GA(0x6f8,0x3f0), 4, 0x16, 0x25 },                   /* row {0xa,18,22,30}: LVM 22 -> 37 */
    { GA(0x6f8,0x508), 4, 0x22, 0x25 },                   /* row {0xd,18,34,30}: LVM 34 -> 37 */
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },               /* raw size picker: video takes the aspect branch */
    { GA(0x127,0x96c), 2, 0xd00c, 0xbf00 },               /*                  16:9 index also -> 4:3 sizes */
#ifndef OG34_SPLIT
    { GA(0x127,0x970), 4, 0x2074f640u, 0x60a8f240u },     /*                  4:3 raw height 2676 -> 1704 */
#else
    { GA(0x127,0x970), 4, 0x2074f640u, 0x5000f240u },     /*                  4:3 raw height 2676 -> 1280 (mode 2 rows) */
#endif
    { GA(0x127,0x976), 4, 0x51f0f640u, 0x01e0f640u },     /*                  4:3 raw width 3568 -> 2272 */
    { GA(0x127,0x93e), 4, 0x17f0f241u, 0x07e0f640u },     /* capture request width 4592 -> 2272 */
#ifndef OG34_SPLIT
    { GA(0x127,0xace), 4, 0x5078f640u, 0x60a8f240u },     /* capture request 4:3 height 3448 -> 1704 */
#else
    { GA(0x127,0xace), 4, 0x5078f640u, 0x5000f240u },     /* capture request 4:3 height 3448 -> 1280 */
#endif
    { GA(0x18d,0x864), 2, 0x043b, 0x143b },               /* YUV size switch: 3840x2160 -> 3328x2496 */
    { GA(0x13d,0x162), 4, 0x21092010u, 0x21032004u },     /* movie display ratio {16,9} -> {4,3} */
    { GA(0x6fd,0x4f0), 4, 0x006fc4ccu, 0 },               /* timing row 12 (mode 4, 2997) -> nrec4 (filled in og_apply) */
};
#define W34_NREC (NA(W34) - 1)
/* 19 Dec (test og24s): split test at matched rate. og34s (stock FHD mode 2 at 59.94 through the 4K 30p path) also
 * crashed at ~35 s, but fed 60 frames/s into a 30p path. Here the working 24p path gets the stock FHD 24p readout
 * (LVM 28 copy: mode 2, 23.98, drive 0x40000008, stock timing row 18 with its movie sub-table): clean = the 4K record
 * path takes 2x2 data (mode 4 only lacks timing); crash = it does not (whole-sensor 30p must use the FHD path). */
/* og24s result (P1080306): 45 s clean, stopped normally, tag 36(2): the 4K record path takes 2x2 data at a matched
 * rate. og24m4: the same with sensor mode 4 and a new timing row (4, 2398): the stock mode 4 29.97 record with VMAX
 * 2988 -> 3735 (x 2997/2398, = FHD 24p's), 0x0a 792 (FHD 24p) and FHD 24p's movie fields and stock sub-table 0x6fbd10
 * (1316 rows; mode 4 delivers more, the capture 2304x1296 stays inside). Result (P1080307): records and stops, tag 36(4),
 * but green all through: blue exactly 0 (R 72 G 117 B 0), and a narrow view (capture request = sensor 1:1 pixels).
 * og24m4b: the FHD 24p record 0x6fbedc as is (its 0x02 / 0x04 / 0x06 / 0x18 instead of mode 4's photo live-view ones).
 * Result (P1080309): normal colour (RGB 130/85/56 vs native 106/85/61), stops normally, still 55.6 % x 74 % of native
 * (2304 sensor pixels; out of focus). og24m4c: capture request 4592 x 2584 sensor pixels, raw 2296 x 1292 (binned).
 * Result (P1080311 vs P1080308, 69 inliers): 55.8 % x 55.7 % of native = 2296 x 1292 sensor pixels. 0x127846 returns one
 * size, the readout window in sensor pixels (FHD 16:9: 4128 x 2322 at 0x127988); r7 / sb there are only scale references
 * for types 7 / 8. og24m4d: window 4592 x 2584 (285 Mpx/s even at 1:1). Result (P1080312): 111.6 % of native width,
 * normal colour, stops normally; the bottom 12 % repeats its last line (valid ~2270 of 2584 window rows). og24m4e: only
 * sub-table 0x0c (rows) 1316 -> 1716. Result (P1080313 + full-sensor photo P1080314): no change. Against the photo:
 * window 99.9 % of sensor width, placed at sensor rows ~806..3390; readable only to 3157 = the last row of the sensor
 * window case at 0x14321e (0x1a1..0xc55). og24m4f: that case widened to 0x23..0xde3, as W does. Result (P1080316): tear
 * unchanged (sensor row ~3179): mode 4 does not use that case (mode -> case table 0x6ff3e0 is filled at run time; case 2
 * = the 1324-row Extra Tele strip). Likely the FHD drive's 16:9 row window. og24m4g: mode 4's own drive 0x1000000d.
 * Result (P1080317 vs full-sensor photo P1080318, 107/157 inliers): no tear, 100 % of sensor width, 75 % height centred,
 * normal colour, 36 s, stops normally. og24m4h: window 4592 x 3444 (whole sensor 4:3; 380 Mpx/s if it were 1:1). */
#define OG24_M4 1
static og_w W24S[] __attribute__((unused)) = {
    { GA(0x2cf,0x1b6), 2, 0x2079, 0x2096 },               /* qid 0x2d -> key 0x96 */
    { GA(0x536,0xdb8), 4, 3, 1 },                         /* key 0x96 class 3 -> 1 */
    { GA(0x334,0x61a), 2, 0x284f, 0x282d },               /* movie aspect 4:3 for qid 0x2d */
    { GA(0x128,0x9d2), 2, 0x2002, 0x2000 },               /* capture window 16:9 -> 4:3 */
#ifndef OG24_M4
    { GA(0x6f8,0x734), 4, 0xffff, 2 },                    /* LVM 36: sensor mode 2 (FHD 2x2) */
#else                                                     /* og24m4: whole sensor 2x2 at 23.98 */
    { GA(0x6f8,0x734), 4, 0xffff, 4 },                    /* LVM 36: sensor mode 4 */
    { GA(0x6fd,0x560), 4, 0xb, 4 },                       /* timing row 22: mode 4 */
    { GA(0x6fd,0x564), 4, 0, 0x95e },                     /*                2398 */
    { GA(0x6fd,0x568), 4, 0x006fc378, 0 },                /*                -> nrec24m4 (filled in og_apply) */
#endif
    { GA(0x6f8,0x7d4), 2, 0xffff, 24 },
    { GA(0x6f8,0x848), 2, 0xffff, 0x95e },
    { GA(0x6f8,0x994), 4, 0xffff, 3 },
    { GA(0x6f8,0x998), 4, 0xffff, 1 },
#ifndef OG24_M4
    { GA(0x6f8,0xad4), 4, 0xffff, 0x40000008 },           /*         FHD 24p drive (LVM 28's) */
#else
    { GA(0x6f8,0xad4), 4, 0xffff, 0x1000000d },           /*         og24m4g: mode 4's own drive (photo live view 30p, LVM 18) */
#endif
    { GA(0x6f8,0x404), 4, 0x18, 0x24 },                   /* row {0xb,18,24,24}: LVM 24 -> 36 */
#ifdef OG24_M4
    { GA(0x143,0x21e), 4, 0x10a1f240u, 0x0023f240u },     /* og24m4f: sensor window first row 0x1a1 -> 0x23 (as W) */
    { GA(0x143,0x224), 4, 0x4055f640u, 0x50e3f640u },     /*          last row 0xc55 -> 0xde3: the tear sat at 3157 */
    { GA(0x143,0x22e), 4, 0x21c5f640u, 0x51cdf640u },
    { GA(0x143,0x23a), 4, 0x27c6f640u, 0x57cef640u },
#endif
    { GA(0x6f8,0x378), 4, 0x18, 0x24 },                   /* row {2,18,24,24}: LVM 24 -> 36 */
#ifndef OG24_M4
    { GA(0x127,0x93e), 4, 0x17f0f241u, 0x1700f640u },     /* capture request width 2304 */
#endif                                                    /* og24m4c: stock 4592 (sensor pixels) */
#ifndef OG24_M4
    { GA(0x127,0xace), 4, 0x5078f640u, 0x5010f240u },     /* capture request height 1296 */
#else
    { GA(0x127,0xace), 4, 0x5078f640u, 0x2018f640u },     /* capture request height 2584 (sensor rows) */
#endif
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },
    { GA(0x127,0x96c), 2, 0xd00c, 0xbf00 },
#ifndef OG24_M4
    { GA(0x127,0x970), 4, 0x2074f640u, 0x5010f240u },     /* raw height 1296 */
    { GA(0x127,0x976), 4, 0x51f0f640u, 0x1100f640u },     /* raw width 2304 */
#else
    { GA(0x127,0x970), 4, 0x2074f640u, 0x5074f640u },     /* readout window height 3444 (sensor pixels, 4:3) */
    { GA(0x127,0x976), 4, 0x51f0f640u, 0x11f0f241u },     /* readout window width 4592 (sensor pixels) */
#endif
    { GA(0x18d,0x864), 2, 0x043b, 0x143b },               /* YUV 3328x2496 */
    { GA(0x13d,0x162), 4, 0x21092010u, 0x21032004u },     /* display ratio {4,3} */
};
#define W24S_NREC 7
#define OG24_SET W24S                                     /* og24m4h: whole-sensor 24p (W = the 4128x3096 1:1 24p open gate) */
/* 19 Dec (test og30m4a): whole-sensor open gate at 29.97 = og24m4h's recipe in the 4K 30p path (qid 0x28 -> key 0x95,
 * 3328x2496 29.97p): LVM 37 = mode 4, 29.97, drive 0x1000000d (mode 4's own 30p drive); all 4K 30p rows -> 37; timing
 * row 12 (4, 2997) -> a copy of the FHD 24p record with VMAX 2988 and 0x0a 781 (mode 4's own 29.97 values; the 2x2
 * line rate 89.55k lines/s gives 2988), its sub-table copy with rows 1716 as og24m4h and the 29.97 fields of mode 8
 * (0x2a 0x34 0xea 0xf4 0x100) and 0x46 / 0x108 x 2398/2997. Window 4592x3444: 2296x1722 x 30 = 119 Mpx/s. */
static og_w W30M[] __attribute__((unused)) = {
    { GA(0x2ce,0xffa), 2, 0x2478, 0x2495 },               /* 4K 30p/25p chooser default key 0x78 -> 0x95 */
    { GA(0x536,0xd78), 4, 3, 1 },                         /* key 0x95 class 3 -> 1 (AAC) */
    { GA(0x334,0x61a), 2, 0x284f, 0x2828 },               /* movie aspect 4:3 for qid 0x28 */
    { GA(0x128,0x9d2), 2, 0x2002, 0x2000 },               /* capture window 16:9 -> 4:3 */
    { GA(0x6f8,0x734), 4, 0xffff, 4 },                    /* og25m4b: LVM 36 (24p's slot): sensor mode 4 (whole sensor 2x2) */
    { GA(0x6f8,0x7d4), 2, 0xffff, 30 },
    { GA(0x6f8,0x848), 2, 0xffff, 0xbb4 },                /*         2996: og30m4f, matches only timing row 22 */
    { GA(0x6f8,0x994), 4, 0xffff, 3 },
    { GA(0x6f8,0x998), 4, 0xffff, 1 },
    { GA(0x6f8,0xad4), 4, 0xffff, 0x1000000d },           /*         mode 4's 30p drive (LVM 18's) */
    { GA(0x6f8,0xe20), 4, 5, 3 },                         /* og30m4g: LVM table 0x6f8cfc (8 B/LVM) +4 = rate class
                                                           * (3 = 30/60, 4 = 25/50, 5 = 24); slot 37 ships 5 */
    { GA(0x6f8,0x260), 4, 0x16, 0x24 },                   /* row {2,18,22,30}: LVM 22 -> 37 */
    { GA(0x6f8,0x3f0), 4, 0x16, 0x24 },                   /* row {0xa,18,22,30}: LVM 22 -> 37 */
    { GA(0x6f8,0x508), 4, 0x22, 0x24 },                   /* row {0xd,18,34,30}: LVM 34 -> 37 */
    { GA(0x6f8,0x2ec), 4, 0x17, 0x24 },                   /* og25m4a: 4K 25p rows {2,18,23,25} / {10,18,23,25}: */
    { GA(0x6f8,0x51c), 4, 0x17, 0x24 },                   /*   LVM 23 -> 37 */
    { GA(0x6f8,0x5f8), 4, 0x23, 0x24 },                   /*   {13,18,35,25}: LVM 35 -> 37 */
    { GA(0x143,0x21e), 4, 0x10a1f240u, 0x0023f240u },     /* sensor window case 5 widened, as og24m4h */
    { GA(0x143,0x224), 4, 0x4055f640u, 0x50e3f640u },
    { GA(0x143,0x22e), 4, 0x21c5f640u, 0x51cdf640u },
    { GA(0x143,0x23a), 4, 0x27c6f640u, 0x57cef640u },
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },               /* raw size picker: video takes the aspect branch */
    { GA(0x127,0x96c), 2, 0xd00c, 0xbf00 },               /*                  16:9 index also -> 4:3 */
    { GA(0x127,0x970), 4, 0x2074f640u, 0x5074f640u },     /* readout window height 3444 (sensor pixels) */
    { GA(0x127,0x976), 4, 0x51f0f640u, 0x11f0f241u },     /* readout window width 4592 */
    { GA(0x18d,0x864), 2, 0x043b, 0x143b },               /* YUV 3840x2160 -> 3328x2496 */
    { GA(0x13d,0x162), 4, 0x21092010u, 0x21032004u },     /* display ratio {4,3} */
    { GA(0x6fd,0x560), 4, 0xb, 4 },                       /* og30m4f: own timing row 22 (4, 2996); row 12 (4, 2997) stays */
    { GA(0x6fd,0x564), 4, 0, 0xbb4 },                     /*          stock for photo live view (LVM 18) */
    { GA(0x6fd,0x568), 4, 0x006fc378, 0 },                /*          -> nrec30 (filled in og_apply) */
};
#define W30M_NREC (NA(W30M) - 1)
/* og30m4c split test: W30M's readout and timing in the 3:2 path of W32 (key 0x93, 55 s clean with mode 10): a crash
 * here = the 29.97 timing; none = the key 0x95 (4K Photo 4:3) chain. Window 4592x3060 (3:2, whole width). */
static og_w W30T[] __attribute__((unused)) = {
    { GA(0x2ce,0xffa), 2, 0x2478, 0x2493 },               /* chooser key 0x78 -> 0x93 */
    { GA(0x536,0xcf8), 4, 3, 1 },                         /* key 0x93 class 3 -> 1 */
    { GA(0x334,0x61a), 2, 0x284f, 0x2828 },               /* movie aspect r6 for qid 0x28 */
    { GA(0x334,0x5de), 4, 0x1600f240u, 0x2600f240u },     /* r6 0x100 -> 0x200 (3:2) */
    { GA(0x128,0x9d2), 2, 0x2002, 0x2001 },               /* capture window -> 3:2 index */
    { GA(0x6f8,0x738), 4, 0xffff, 4 },                    /* LVM 37 as W30M */
    { GA(0x6f8,0x7d6), 2, 0xffff, 30 },
    { GA(0x6f8,0x84a), 2, 0xffff, 0xbb5 },
    { GA(0x6f8,0x99c), 4, 0xffff, 3 },
    { GA(0x6f8,0x9a0), 4, 0xffff, 1 },
    { GA(0x6f8,0xad8), 4, 0xffff, 0x1000000d },
    { GA(0x6f8,0x260), 4, 0x16, 0x25 },
    { GA(0x6f8,0x3f0), 4, 0x16, 0x25 },
    { GA(0x6f8,0x508), 4, 0x22, 0x25 },
    { GA(0x143,0x21e), 4, 0x10a1f240u, 0x0023f240u },
    { GA(0x143,0x224), 4, 0x4055f640u, 0x50e3f640u },
    { GA(0x143,0x22e), 4, 0x21c5f640u, 0x51cdf640u },
    { GA(0x143,0x23a), 4, 0x27c6f640u, 0x57cef640u },
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },               /* raw size picker: video takes the aspect branch */
    { GA(0x127,0x97c), 4, 0x60caf640u, 0x10f0f241u },     /* 3:2 window width 4592 */
    { GA(0x127,0x982), 4, 0x10dcf640u, 0x30f4f640u },     /* 3:2 window height 3060 */
    { GA(0x18d,0x864), 2, 0x043b, 0x0b3b },               /* YUV 3504x2336 */
    { GA(0x13d,0x162), 4, 0x21092010u, 0x21022003u },     /* display ratio {3,2} */
    { GA(0x6fd,0x4f0), 4, 0x006fc4ccu, 0 },               /* timing row 12 -> nrec30 */
};
#define W30T_NREC (NA(W30T) - 1)
/* og30m4j split test: W30M's whole-sensor mode 4 29.97 readout in the FHD 30p path (qid 0x14, rows LVM 26 -> 37), so
 * the 2296x1722 2x2 frame is DOWNscaled into 1920x1080 (4:3 squeezed, test only) instead of upscaled to 3328x2496.
 * Clean twice from cold boot = the 4K-size upscale at 30p is the limit; crash = mode 4 at 29.97 itself. */
static og_w W30F[] __attribute__((unused)) = {
    { GA(0x128,0x9d2), 2, 0x2002, 0x2000 },               /* capture window 16:9 -> 4:3 */
    { GA(0x6f8,0x738), 4, 0xffff, 4 },                    /* LVM 37: sensor mode 4 (whole sensor 2x2) */
    { GA(0x6f8,0x7d6), 2, 0xffff, 30 },
    { GA(0x6f8,0x84a), 2, 0xffff, 0xbb4 },                /*         2996, matches only timing row 22 */
    { GA(0x6f8,0x99c), 4, 0xffff, 3 },
    { GA(0x6f8,0x9a0), 4, 0xffff, 1 },
    { GA(0x6f8,0xad8), 4, 0xffff, 0x1000000d },           /*         mode 4's 30p drive (LVM 18's) */
    { GA(0x6f8,0xe28), 4, 5, 3 },                         /*         rate class 30/60 */
    { GA(0x6f8,0x42c), 4, 0x1a, 0x25 },                   /* row {7,14,26,30}: LVM 26 -> 37 */
    { GA(0x6f8,0x468), 4, 0x1a, 0x25 },                   /* row {3,14,26,30}: LVM 26 -> 37 */
    { GA(0x143,0x21e), 4, 0x10a1f240u, 0x0023f240u },     /* sensor window case 5 widened, as og24m4h */
    { GA(0x143,0x224), 4, 0x4055f640u, 0x50e3f640u },
    { GA(0x143,0x22e), 4, 0x21c5f640u, 0x51cdf640u },
    { GA(0x143,0x23a), 4, 0x27c6f640u, 0x57cef640u },
    { GA(0x127,0x95a), 2, 0xb1e0, 0xbf00 },               /* raw size picker: video takes the aspect branch */
    { GA(0x127,0x96c), 2, 0xd00c, 0xbf00 },               /*                  16:9 index also -> 4:3 */
    { GA(0x127,0x970), 4, 0x2074f640u, 0x5074f640u },     /* readout window height 3444 (sensor pixels) */
    { GA(0x127,0x976), 4, 0x51f0f640u, 0x11f0f241u },     /* readout window width 4592 */
    { GA(0x6fd,0x560), 4, 0xb, 4 },                       /* own timing row 22 (4, 2996) */
    { GA(0x6fd,0x564), 4, 0, 0xbb4 },
    { GA(0x6fd,0x568), 4, 0x006fc378, 0 },                /* -> nrec30 (filled in og_apply) */
};
#define W30F_NREC (NA(W30F) - 1)
/* og25m4a: whole-sensor 4:3 at 25p (Rec Quality 4K 25p, qid 0x29, PAL frame rates): og24m4h's recipe with a 25p frame
 * (VMAX 3735 x 23.976 / 25 = 3582). og30m4j showed mode 4 at 29.97 crashes at ~19 s whatever the output; 24p never. */
/* (shares W30M: og_rate_fix switches its rate values; the 25p rows ride along, unused in NTSC) */
#define OG30_SET W30M
#define OG30_Q 0x28                                       /* 4K 30p (og30m4j used W30F / 0x14) */
#ifndef OG30_SET
#define OG30_SET W30M                                     /* W32 = 3:2 tall (og32d); W30M = whole-sensor 30p test og30m4a */
#endif
int og_mode4(void);
#define NA(a) (sizeof (a) / sizeof (a)[0])
#define W_NREC 12
#define W_LV (NA(W) - 1)
typedef struct { og_w *w; u32 n; u8 q; u8 fps; } og_rate_t;
static const og_rate_t RATES[] = { { OG24_SET, NA(OG24_SET), 0x2d, 24 }, { OG30_SET, NA(OG30_SET), OG30_Q, 30 }, { W30M, NA(W30M), 0x29, 25 } };
#define NR (sizeof RATES / sizeof RATES[0])
static u32 nrec[0x3c / 4], nsub[0x154 / 4], nrec4[0x3c / 4], nsub4[0x154 / 4];
static int armed, applied, cur = -1;                      /* cur: the RATES entry in place */
volatile u32 og24_allow = 6;
int og_uv;
static void set16(u32 *base, u32 off, u16 v) { u16 *h = (u16 *)((u8 *)base + off); *h = v; }
static u32 rd(const og_w *w) { return w->n == 2 ? p_peek16(w->a) : p_peek32(w->a); }
static void wr(const og_w *w, u32 v) { u8 b[4] = { (u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24) }; if (rd(w) != v) p_code_patch(w->a, b, w->n); }
static int stock(void)
{
    for (u32 r = 0; r < NR; r++) for (u32 i = 0; i < RATES[r].n; i++) if (rd(&RATES[r].w[i]) != RATES[r].w[i].o) return 0;
    return p_peek32(GA(0x6fd,0x56c)) == 0xb;              /* timing row 23 is still the terminator */
}
/* the camera's live-view format chooser calls this instead of 0x27254c (0x123 = 4:3 family, 0x315 = 16:9): the 4:3
 * picture in standby, the camera's own answer while recording or in 4K Photo (flag 0x20bd43c), as on the GX85 */
static u32 og_lv_fmt(void)
{
    if (!p_recording() && p_peek8(GA(0x20bd,0x43c)) == 0) return 0x123;
    return ((u32 (*)(void))(GA(0x272,0x54c) | 1u))();
}
static u32 bl_word(u32 from, u32 to)
{
    i32 off = (i32)((to & ~1u) - (from + 4));
    u32 s = ((u32)off >> 24) & 1, i1 = ((u32)off >> 23) & 1, i2 = ((u32)off >> 22) & 1;
    u32 j1 = (~(i1 ^ s)) & 1, j2 = (~(i2 ^ s)) & 1;
    u32 hi = 0xf000 | (s << 10) | (((u32)off >> 12) & 0x3ff), lo = 0xd000 | (j1 << 13) | (j2 << 11) | (((u32)off >> 1) & 0x7ff);
    return hi | lo << 16;
}
static void build_nrec(void)
{
    static const u16 ro[] = { 0x10, 0x1a, 0x1c, 0x1e, 0x2a, 0x34, 0x46, 0x4a, 0xea, 0xf4, 0x100, 0x108 };
    for (u32 i = 0; i < NA(nsub); i++) nsub[i] = p_peek32(GA(0x6fd,0x138) + 4 * i);       /* mode-10 29.97 sub-table */
    for (u32 i = 0; i < NA(ro); i++) set16(nsub, ro[i], p_peek16(GA(0x6fc,0xf44) + ro[i]));  /* 24p rate fields (mode 9 23.98) */
    set16(nsub, 0x46, 892); set16(nsub, 0x108, 892);
    set16(nsub, 0x06, 18); set16(nsub, 0x0c, 3488); set16(nsub, 0x24, 244);               /* GX80 full_height_patch */
    set16(nsub, 0x106, 872); set16(nsub, 0x13c, 872); set16(nsub, 0x10e, 2);
    set16(nsub, 0x110, 878); set16(nsub, 0x112, 3166);
    for (u32 i = 0; i < NA(nrec); i++) nrec[i] = p_peek32(GA(0x6fd,0x3e0) + 4 * i);
    set16(nrec, 0x08, 770); set16(nrec, 0x0a, 1100); set16(nrec, 0x0c, 3571);
    nrec[0x1c / 4] = (u32)nsub;
    W[W_NREC].v = (u32)nrec;
    W[W_LV].v = bl_word(W[W_LV].a, (u32)og_lv_fmt);
    /* og34c: mode 4 movie record at 29.97 (see W34) */
    for (u32 i = 0; i < NA(nsub4); i++) nsub4[i] = p_peek32(GA(0x6fb,0xd10) + 4 * i);      /* FHD mode 2 23.98 sub-table */
    static const u16 r30[] = { 0x2a, 0x34, 0xea, 0xf4, 0x100 };
    for (u32 i = 0; i < NA(r30); i++) set16(nsub4, r30[i], p_peek16(GA(0x6fc,0xbc0) + r30[i]));  /* 29.97 fields (mode 8) */
    set16(nsub4, 0x46, 818); set16(nsub4, 0x108, 1494);                                  /* x 2398/2997 */
    set16(nsub4, 0x0c, 1716);                                                            /* rows 1316 -> 1716 */
    set16(nsub4, 0x112, 2883); set16(nsub4, 0x24, 1535);                                 /* +-289 (0.7235 x 400) */
    set16(nsub4, 0x106, 758); set16(nsub4, 0x13c, 758); set16(nsub4, 0x110, 773);       /* +100 */
    set16(nsub4, 0x06, 23); set16(nsub4, 0x10e, 13);
    for (u32 i = 0; i < NA(nrec4); i++) nrec4[i] = p_peek32(GA(0x6fc,0x4cc) + 4 * i);     /* stock mode 4 29.97 record */
    nrec4[0x1c / 4] = (u32)nsub4;
    set16(nrec4, 0x24, 1); set16(nrec4, 0x28, 1); set16(nrec4, 0x36, 2);                 /* mode 2's movie fields */
#ifdef OG24_M4
    { static u32 r24[0x3c / 4];
      for (u32 i = 0; i < NA(r24); i++) r24[i] = p_peek32(GA(0x6fc,0x4cc) + 4 * i);    /* stock mode 4 29.97 record */
      set16(r24, 0x0c, 3735); set16(r24, 0x0a, 792);
      r24[0x1c / 4] = GA(0x6fb,0xd10);                                                   /* FHD 24p sub-table */
      set16(r24, 0x24, 1); set16(r24, 0x28, 1); set16(r24, 0x36, 2);
      W24S[W24S_NREC].v = (u32)r24;
      static u32 rf[0x3c / 4], sf[0x154 / 4];                                           /* og24m4b: FHD 24p record as is, */
      for (u32 i = 0; i < NA(rf); i++) rf[i] = p_peek32(GA(0x6fb,0xedc) + 4 * i);       /* copied so its sub-table can change */
      for (u32 i = 0; i < NA(sf); i++) sf[i] = p_peek32(GA(0x6fb,0xd10) + 4 * i);
      set16(sf, 0x0c, 1716);                                                             /* og24m4e: sub rows 1316 -> 1716 only */
      rf[0x1c / 4] = (u32)sf;
      W24S[W24S_NREC].v = (u32)rf; }
    { static u32 r30[0x3c / 4], s30[0x154 / 4];                                         /* og30m4a */
      for (u32 i = 0; i < NA(r30); i++) r30[i] = p_peek32(GA(0x6fb,0xedc) + 4 * i);      /* FHD 24p record */
      set16(r30, 0x0c, 2988); set16(r30, 0x0a, 781);                                    /* mode 4's 29.97 VMAX / 0x0a */
      for (u32 i = 0; i < NA(s30); i++) s30[i] = p_peek32(GA(0x6fb,0xd10) + 4 * i);      /* FHD 24p sub-table */
      set16(s30, 0x0c, 1716);
      static const u16 f30[] = { 0x2a, 0x34, 0xea, 0xf4, 0x100 };
      for (u32 i = 0; i < NA(f30); i++) set16(s30, f30[i], p_peek16(GA(0x6fc,0xbc0) + f30[i]));   /* mode 8 29.97 */
      set16(s30, 0x46, 818); set16(s30, 0x108, 1494);
      set16(s30, 0x4a, 0x4b);                             /* og30m4b: doubles at the 29.97 / 59.94 family (1:1 0x12 -> 0x24,
                                                             2x2 0x25 -> 0x4b at 59.94); og30m4a kept 0x25 and crashed after 20-45 s */
      r30[0x1c / 4] = (u32)s30;                                                         /* og30m4h: own 29.97 sub-table again */
      W30M[W30M_NREC].v = (u32)r30; }   /* W30T / W30F (og30m4c / og30m4j) dropped: .data slot */
    { static u32 r25[0x3c / 4]; extern u32 *og_r25, *og_r30;                            /* og25m4a: og24m4h's record, */
      const u32 *r24 = (const u32 *)W24S[W24S_NREC].v;                                 /* 25p frame (sub-table shared) */
      for (u32 i = 0; i < NA(r25); i++) r25[i] = r24[i];
      set16(r25, 0x0c, 3582);
      og_r25 = r25; og_r30 = (u32 *)W30M[W30M_NREC].v; }
#endif
#ifdef OG34_TEST                                          /* W34 (og34b/c/s) out of the build: .data slot */
#ifndef OG34_SPLIT
    W34[W34_NREC].v = (u32)nrec4;
#else
    W34[W34_NREC].v = W34[W34_NREC].o;                    /* og34s: mode 2 keeps its stock timing */
#endif
#endif
}
/* 19 Dec diagnostic: the LVM -> sensor mode accessor 0x297e72 (cbz r0; ldr r0,[r0,#0x24]; ldr r1,=0x6f86a4;
 * ldr r0,[r1,r0,lsl #2]; bx lr), used by every sensor setup (0x1119c4..0x111a44), becomes a b.w to og_lvm_hook, which
 * gives the same answer and remembers the LVM: shown on the Open gate tag, so live view tells which LVM the camera took. */
const int og_diag = 0;                                   /* og30m4i: 0 = hook off, tag shows its normal text (load test) */
volatile u32 og_lvm = 0xff, og_lvm_n, og_lvm_seen[2];   /* last LVM other than 0, its call count, every LVM seen (bit set) */
static u32 og_lvm_hook(const u32 *lv)
{
    u32 i = lv ? lv[0x24 / 4] : 0;                        /* 19 Dec: LVM 0 is asked constantly (n999 in a second), so 0 is skipped */
    if (i && i < 64) { og_lvm = i; og_lvm_n++; og_lvm_seen[i >> 5] |= 1u << (i & 31); }
    return p_peek32(GA(0x6f8,0x6a4) + 4 * i);
}
u32 *og_r25, *og_r30;
static void og_setv(og_w *w, u32 n, u32 a, u32 v) { for (u32 i = 0; i < n; i++) if (w[i].a == a) w[i].v = v; }
static void og_rate_fix(int r)                            /* og25m4a: W30M at 25p (Rec Quality 4K 25p, qid 0x29) */
{
    if (RATES[r].w != W30M) return;
    int p = RATES[r].fps == 25; og_w *w = W30M; u32 n = NA(W30M);
    og_setv(w, n, GA(0x334,0x61a), p ? 0x2829 : 0x2828);  /* movie aspect 4:3 for the qid */
    og_setv(w, n, GA(0x6f8,0x7d4), p ? 25 : 30);          /* LVM 36 fps (og25m4b) */
    og_setv(w, n, GA(0x6f8,0x848), p ? 0x9c4 : 0xbb4);    /*        fps x100 */
    og_setv(w, n, GA(0x6f8,0xe20), p ? 4 : 3);            /*        rate class */
    og_setv(w, n, GA(0x6fd,0x564), p ? 0x9c4 : 0xbb4);    /* timing row 22 rate */
    W30M[W30M_NREC].v = (u32)(p ? og_r25 : og_r30);
}
static og_w HK = { GA(0x297,0xe72), 4, 0x6a40b100u, 0 };
static u32 bw_word(u32 from, u32 to) { return bl_word(from, to) & ~(0x4000u << 16); }   /* b.w: bl with bit 14 clear */
static int og_apply(int r)
{
    if (applied) return 0;
    if (!stock() || rd(&HK) != HK.o) return -1;
    build_nrec(); og_rate_fix(r);
    for (u32 i = 0; i < RATES[r].n; i++) wr(&RATES[r].w[i], RATES[r].w[i].v);
    HK.v = bw_word(HK.a, (u32)og_lvm_hook); og_lvm = 0xff; og_lvm_n = 0; og_lvm_seen[0] = og_lvm_seen[1] = 0; if (og_diag) wr(&HK, HK.v);
    applied = 1; cur = r; return 0;
}
static void og_restore(void) { if (cur >= 0) { if (og_diag) wr(&HK, HK.o); for (u32 i = RATES[cur].n; i-- > 0;) wr(&RATES[cur].w[i], RATES[cur].w[i].o); } applied = 0; cur = -1; }
static int og_ready(void)                                 /* the RATES entry for the current Rec Quality, or -1. 4K Photo pauses it */
{                                                         /* (hardware 18 Dec: its 4:3 readout became 4128x3096 = torn) */
    if (p_peek8(G80_FORMAT) != 5 || p_peek8(GA(0x20bd,0x43c)) != 0) return -1;
    u32 q = p_peek8(G80_QUALITY);
    for (u32 r = 0; r < NR; r++) if (RATES[r].q == q) return (int)r;
    return -1;
}
int og_fps(void) { return cur >= 0 ? RATES[cur].fps : 0; }
int og_mode4(void) { return cur >= 0 && (RATES[cur].w == W30M); }

int og_state(void) { return armed ? OG_43 : OG_OFF; }
int og_is24(void) { return applied; }
int og_is24c(void) { return 0; }                          /* the GX80 24.00p playback mark (expo.c) is not ported */
int og_is24c23(void) { return 0; }
int og_fh_active(void) { return applied; }
int og_paused(void) { return armed && !applied; }

/* mode: OG_OFF disarms and restores. On: arms; the patches go in when Rec Quality is 4K 24p (og_poll).
 * Returns 0 ok, <0 refused (nothing written). */
int og_set(int mode)
{
    if (p_recording()) return -2;
    if (mode == OG_OFF) { armed = 0; if (applied) og_restore(); return 0; }
    if (!applied && !stock()) return -1;
    armed = 1;
    { int r = og_ready(); if (r >= 0 && og_apply(r) < 0) { armed = 0; return -1; } }
    return 0;
}
/* slow loop: patches in while Rec Quality is 4K 24p, out (paused) otherwise; never while recording.
 * Returns +1 applied, -1 paused, 0 no change. */
int og_poll(void)
{
    if (!armed || p_recording()) return 0;
    int want = og_ready();
    if (want == cur) return 0;
    if (applied) og_restore();
    if (want >= 0) return og_apply(want) == 0 ? 1 : 0;                  /* a refused apply retries quietly */
    return -1;
}
void og_uv_changed(void) { }
int og_fh_poll(void) { return 0; }
#endif /* NOVA_G80 */
