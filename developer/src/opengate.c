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
#include "opengate.h"
#include "gfx.h"
#define NA(a) (sizeof (a) / sizeof (a)[0])
int fmt_int(char *d, int v);
/* G80 1.6 open gate (18-19 Dec 2026, camera-verified; the test history is in docs/G80-STATUS.md and git, og11 .. og25m4b).
 * Open Gate (cfg.open_gate: 1 = 4:3, 2 = 3:2) x Image Area (og_area: 0 Auto, 1 Crop, 2 Full Sensor) x Rec Quality picks
 * one set (OGS[]). A set is a list of shared parts; a part is a list of RAM patches {address | size << 24, stock, new}.
 * Every site is checked against its stock value before anything is written (stock()), and restored by og_set(0), a
 * Rec Quality change (og_poll, never while recording) or a power cycle.
 *  - Crop 4:3 24p (P1080217): sensor mode 1 (full height), window 4128x3096 -> 3328x2496, crop 1.11, oversampled.
 *  - Full Sensor 4:3 24/25/30p (P1080319, P1080344/345, P1080346/347): sensor mode 4 = the camera's photo live-view
 *    2x2 readout of the whole sensor, window 4592x3444 (2296x1722 delivered) -> 3328x2496, upscaled 1.45x. Needs mode
 *    4's own drive 0x1000000d (the FHD drive tears the bottom), the FHD 24p timing record (mode 4's own records are photo
 *    live-view ones without a movie sub-table), a shorter frame for 25 / 30p, and LVM slot 36: slot 37 crashed every
 *    25p / 30p clip after ~20 s.
 *  - Crop 3:2 30p (og32d, P1080294..): key 0x93 (3504x2336) with the camera's full-width 30p mode 10, window 3792x2528.
 * Raw size picker NOPs, the YUV size and the display ratio are global while applied (FHD 4:3 and 4K 16:9 would be
 * wrong), hence the pause when Rec Quality is not the set's. 4K Photo pauses it (its readout tore with the window). */
#define GA(h, l) (((u32)(h) << 12) | (u32)(l))           /* G80 address in two parts: kept out of the v1.2 address rewrite */
#define P2(h, l) ((2u << 24) | GA(h, l))
#define P4(h, l) ((4u << 24) | GA(h, l))
#define G80_S         0x01f600c8u
#define G80_QUALITY   (G80_S + 0x276u)                    /* Rec Quality: 0x2d 4K 24p, 0x28 4K 30p, 0x29 4K 25p (MP4) */
#define G80_FORMAT    (G80_S + 0x1f8u)                    /* Rec Format: 5 = MP4 */
/* 23 Dec (issue #63, owner-confirmed on the G80): E-Stabilization (Video) ON + open gate freezes live view (NOVA menu
 * alive, power switch dead, battery pull). The warp stage gets the 4:3 frame. Open gate pauses while it is on.
 * Setting found by service-USB diff of the settings working copy 0x40000 (off / on / off, changed live in the menu,
 * the copy followed without a restart): 0x40098 bit 0x08 is CLEAR while E-Stabilization is on (0x1a -> 0x12 -> 0x1a);
 * 0x400f7 moved with it (0x1c -> 0x0f -> 0x1c, meaning unknown, not used). */
#define G80_ESTAB_ON() ((p_peek8(GA(0x40,0x098)) & 0x08u) == 0)
typedef struct { u32 a, o, v; } og_w;                     /* a = address | size << 24 */
enum { V_REC = 0xfffff000u, V_LV, V_MODE, V_FPS, V_F100, V_DRV, V_CLS, V_ASP, V_ENC, V_MK };   /* V_MK + k: marker k */   /* filled from the set at apply */
static const og_w P_K24[] = {                             /* Rec Quality 4K 24p (qid 0x2d) */
    { P2(0x2cf,0x1b6), 0x2079, 0x2096 },                  /* qid 0x2d -> key 0x96 (3328x2496 4:3 24.00p) */
    { P4(0x536,0xdb8), 3, 1 },                            /* key 0x96 class 3 -> 1 (AAC) */
    { P2(0x334,0x61a), 0x284f, 0x282d },                  /* movie aspect 4:3 for qid 0x2d */
};
static const og_w P_K30[] = {                             /* Rec Quality 4K 30p / 25p (qid 0x28 / 0x29, one chooser) */
    { P2(0x2ce,0xffa), 0x2478, 0x2495 },                  /* chooser default key 0x78 -> 0x95 (3328x2496 4:3) */
    { P4(0x536,0xd78), 3, 1 },                            /* key 0x95 class 3 -> 1 (AAC) */
    { P2(0x334,0x61a), 0x284f, V_ASP },                   /* movie aspect 4:3 for the qid */
};
static const og_w P_43[] = {                              /* 4:3 picture path */
    { P2(0x128,0x9d2), 0x2002, 0x2000 },                  /* capture window 16:9 -> 4:3 index */
    { P2(0x127,0x95a), 0xb1e0, 0xbf00 },                  /* raw size picker 0x127846: video takes the aspect branch */
    { P2(0x127,0x96c), 0xd00c, 0xbf00 },                  /*                           16:9 index also -> 4:3 */
    { P4(0x143,0x21e), 0x10a1f240u, 0x0023f240u },        /* sensor window case 5: first row 0x23 */
    { P4(0x143,0x224), 0x4055f640u, 0x50e3f640u },        /*                       last row 0xde3 */
    { P4(0x143,0x22e), 0x21c5f640u, 0x51cdf640u },        /*                       N-1 0xdcd */
    { P4(0x143,0x23a), 0x27c6f640u, 0x57cef640u },        /*                       N 0xdce */
    { P4(0x13d,0x162), 0x21092010u, 0x21032004u },        /* movie display ratio {16,9} -> {4,3} (LCD while recording) */
};
#define OG_RELATCH 0                                      /* see og_relatch_ui */
#define OG_NATIVE_TEST 0                                  /* 19 Dec test: Full Sensor file at its own size, 2304x1728 */
static const og_w P_LVM[] = {                             /* LVM 36 (free slot; 37 crashes after ~20 s) + timing row 22 */
    { P4(0x6f8,0x734), 0xffff, V_MODE },                  /* sensor mode */
    { P2(0x6f8,0x7d4), 0xffff, V_FPS },                   /* nominal fps */
    { P2(0x6f8,0x848), 0xffff, V_F100 },                  /* fps x100: matches only timing row 22 */
    { P4(0x6f8,0x994), 0xffff, 3 },                       /* movie class pair */
    { P4(0x6f8,0x998), 0xffff, 1 },
    { P4(0x6f8,0xad4), 0xffff, V_DRV },                   /* sensor drive */
    { P4(0x6f8,0xe20), 5, V_CLS },                        /* table 0x6f8cfc +4: rate class 3 = 30/60, 4 = 25/50, 5 = 24 */
    { P4(0x6fd,0x560), 0xb, V_MODE },                     /* timing row 22: (mode, */
    { P4(0x6fd,0x564), 0, V_F100 },                       /*                 rate, */
    { P4(0x6fd,0x568), 0x006fc378, V_REC },               /*                 movie record) */
};
static const og_w P_R24[] = { { P4(0x6f8,0x404), 0x18, 0x24 }, { P4(0x6f8,0x378), 0x18, 0x24 } };   /* 4K 24p rows: LVM 24 -> 36 */
static const og_w P_R25[] = { { P4(0x6f8,0x2ec), 0x17, 0x24 }, { P4(0x6f8,0x51c), 0x17, 0x24 }, { P4(0x6f8,0x5f8), 0x23, 0x24 } };
static const og_w P_R30[] = { { P4(0x6f8,0x260), 0x16, 0x24 }, { P4(0x6f8,0x3f0), 0x16, 0x24 }, { P4(0x6f8,0x508), 0x22, 0x24 } };
static const og_w P_CROP[] = {                            /* 1:1 window 4128x3096 */
    { P4(0x127,0x93e), 0x17f0f241u, 0x0720f241u },        /* capture request width 4128 */
    { P4(0x127,0xace), 0x5078f640u, 0x4018f640u },        /* capture request height 3096 */
    { P4(0x127,0x970), 0x2074f640u, 0x4018f640u },        /* readout window height 3096 */
    { P4(0x127,0x976), 0x51f0f640u, 0x0120f241u },        /* readout window width 4128 */
    { P4(0x271,0x386), 0xf8e1f001u, V_LV },               /* standby LV format: bl og_lv_fmt (4:3 while not recording) */
    { P2(0x18d,0x864), 0x043b, 0x143b },                  /* YUV size switch: 3840x2160 -> 3328x2496 code */
};
static const og_w P_FULL[] = {                            /* whole-sensor window (sensor pixels; mode 4 delivers half) */
    { P4(0x127,0x970), 0x2074f640u, 0x5074f640u },        /* height 3444 */
    { P4(0x127,0x976), 0x51f0f640u, 0x11f0f241u },        /* width 4592 */
#if OG_NATIVE_TEST == 3                                   /* diagnostic: 0x24d982 -> og_encsize (stock sizes), logs its callers */
    { P2(0x18d,0x864), 0x043b, 0x143b },
    { P4(0x24d,0x982), 0x4614b5f0u, V_ENC },              /* push {r4-r7,lr}; mov r4,r2 -> b.w og_encsize */
#elif OG_NATIVE_TEST >= 4                                 /* enc3: nat4 with the encoder size from og_encsize (per key / caller) */
    { P2(0x18d,0x864), 0x043b, 0x2b3b },
    { P4(0x18d,0x8b8), 0x2080f240u, 0x1000f640u },
    { P4(0x18d,0x8be), 0x10e0f240u, 0x60c0f240u },
    { P4(0x24d,0x982), 0x4614b5f0u, V_ENC },
    { P4(0xd4f,0x3c0), 0x6f50f5b5u, 0x6f10f5b5u }, { P4(0xd4f,0x3d0), 0x6f1cf5b4u, 0x6fd8f5b4u },
    { P4(0xd4f,0x438), 0x6f50f5b2u, 0x6f10f5b2u }, { P4(0xd4f,0x44c), 0x6f1cf5b1u, 0x6fd8f5b1u },
    { P4(0xd4f,0x49a), 0x6f50f5b5u, 0x6f10f5b5u }, { P4(0xd4f,0x4aa), 0x6f1cf5b4u, 0x6fd8f5b4u },
    { P4(0xd5a,0xe14), 0x6f50f5b2u, 0x6f10f5b2u }, { P4(0xd5a,0xe7c), 0x6f1cf5b0u, 0x6fd8f5b0u },
#if OG_NATIVE_TEST == 5                                   /* mk1: record-start markers (postboot2 call sites -> og_mk stubs) */
    { P4(0xd2f,0x066), 0xfe9ff7ffu, V_MK + 0 },  { P4(0xd2f,0x11a), 0xfcb9f006u, V_MK + 1 },  { P4(0xd2f,0x32a), 0xfa47f009u, V_MK + 2 },
    { P4(0xd2f,0x3ae), 0xfe22f002u, V_MK + 3 },  { P4(0xd2f,0x486), 0xfae2f003u, V_MK + 4 },  { P4(0xd2f,0x48e), 0xebfaf0aau, V_MK + 5 },
    { P4(0xecb,0x396), 0xffb2f683u, V_MK + 6 },  { P4(0xecb,0xff0), 0xf985f683u, V_MK + 7 },  { P4(0xecf,0x172), 0xf8c4f680u, V_MK + 8 },
    { P4(0xecf,0x9de), 0xfc8ef67fu, V_MK + 9 },  { P4(0xd5a,0x26c), 0xfdb2f000u, V_MK + 10 }, { P4(0xd31,0x012), 0xfd40f012u, V_MK + 11 },
    { P4(0xd31,0x998), 0xfae9f7fdu, V_MK + 12 }, { P4(0xd38,0x504), 0xfd33f7f6u, V_MK + 13 },
#endif
#elif OG_NATIVE_TEST == 2                                   /* diagnostic: encoder size only, resizer stays 3328x2496 */
    { P2(0x18d,0x864), 0x043b, 0x143b },
    { P4(0x24d,0x9a4), 0x5000f640u, 0x1000f640u },
    { P4(0x24d,0x9aa), 0x10c0f640u, 0x60c0f240u },
#elif OG_NATIVE_TEST                                      /* YUV size index 3 -> the 640x480 case, made 2304x1728 (aspect pair 4:3) */
    { P2(0x18d,0x864), 0x043b, 0x2b3b },
    { P4(0x18d,0x8b8), 0x2080f240u, 0x1000f640u },        /* movw r0, #2304 */
    { P4(0x18d,0x8be), 0x10e0f240u, 0x60c0f240u },        /* movw r0, #1728 */
    { P4(0x24d,0x9a4), 0x5000f640u, 0x1000f640u },        /* encoder frame size 0x24d982, 3328x2496 branch: w 2304 */
    { P4(0x24d,0x9aa), 0x10c0f640u, 0x60c0f240u },        /*                                              h 1728 */
    { P4(0xd4f,0x3c0), 0x6f50f5b5u, 0x6f10f5b5u },        /* postboot2 encoder size whitelist 0xd4f370 (else 640x480): */
    { P4(0xd4f,0x3d0), 0x6f1cf5b4u, 0x6fd8f5b4u },        /*   its 3328 / 2496 compares become 2304 / 1728 */
    { P4(0xd4f,0x438), 0x6f50f5b2u, 0x6f10f5b2u },
    { P4(0xd4f,0x44c), 0x6f1cf5b1u, 0x6fd8f5b1u },
    { P4(0xd4f,0x49a), 0x6f50f5b5u, 0x6f10f5b5u },
    { P4(0xd4f,0x4aa), 0x6f1cf5b4u, 0x6fd8f5b4u },
    { P4(0xd5a,0xe14), 0x6f50f5b2u, 0x6f10f5b2u },        /* second whitelist 0xd5adf0 (size code) */
    { P4(0xd5a,0xe7c), 0x6f1cf5b0u, 0x6fd8f5b0u },
#else
    { P2(0x18d,0x864), 0x043b, 0x143b },
#endif
};
static const og_w P_32[] = {                              /* 3:2 30p: key 0x93 + mode 10 (LVM 34), window 3792x2528 */
    { P2(0x2ce,0xffa), 0x2478, 0x2493 },                  /* chooser default key 0x78 -> 0x93 */
    { P4(0x536,0xcf8), 3, 1 },                            /* key 0x93 class 3 -> 1 (AAC) */
    { P2(0x334,0x61a), 0x284f, 0x2828 },                  /* movie aspect "r6" for qid 0x28 */
    { P4(0x334,0x5de), 0x1600f240u, 0x2600f240u },        /* r6 = 0x100 (4:3) -> 0x200 (3:2) */
    { P2(0x128,0x9d2), 0x2002, 0x2001 },                  /* capture window 16:9 -> 3:2 index */
    { P2(0x127,0x95a), 0xb1e0, 0xbf00 },
    { P4(0x127,0x97c), 0x60caf640u, 0x60d0f640u },        /* 3:2 window width 3786 -> 3792 */
    { P4(0x127,0x982), 0x10dcf640u, 0x10e0f640u },        /*            height 2524 -> 2528 */
    { P2(0x18d,0x864), 0x043b, 0x0b3b },                  /* YUV 3840x2160 -> 3504x2336 */
    { P4(0x13d,0x162), 0x21092010u, 0x21022003u },        /* display ratio {3,2} */
    { P4(0x6f8,0x260), 0x16, 0x22 },                      /* 4K 30p rows LVM 22 -> 34 (mode 10, full width) */
    { P4(0x6f8,0x3f0), 0x16, 0x22 },
    { P4(0x127,0x93e), 0x17f0f241u, 0x67d0f640u },        /* capture request width 3792 */
    { P4(0x127,0xb06), 0x30f8f640u, 0x10e0f640u },        /*                 3:2 height 2528 */
};
#define PART(p) { p, NA(p) }
typedef struct { const og_w *w; u32 n; } og_part;
static const og_part PK24 = PART(P_K24), PK30 = PART(P_K30), P43 = PART(P_43), PLVM = PART(P_LVM), PR24 = PART(P_R24),
                     PR25 = PART(P_R25), PR30 = PART(P_R30), PCROP = PART(P_CROP), PFULL = PART(P_FULL), P32 = PART(P_32);
static u32 rec_c24[0x3c / 4], sub_c24[0x154 / 4], rec_f24[0x3c / 4], sub_f24[0x154 / 4], rec_f25[0x3c / 4],
           rec_f30[0x3c / 4], sub_f30[0x154 / 4];
/* the numbers the tag, toast and menu diagram are built from */
typedef struct {
    const og_part *p[5]; u8 q, fps, asp, area, mode, cls; u16 f100; u32 drv; u32 *rec;
    u16 sw, sh, fw, fh;                                   /* sensor area used, file */
} og_set_t;
#if OG_NATIVE_TEST == 1 || OG_NATIVE_TEST == 2
#define OGFW 2304
#define OGFH 1728
#else
#define OGFW 3328
#define OGFH 2496
#endif
static const og_set_t OGS[] = {
    { { &PK24, &P43, &PLVM, &PR24, &PCROP }, 0x2d, 24, 1, 1, 1, 5, 2398, 0x40000024, rec_c24, 4128, 3096, 3328, 2496 },
    { { &PK24, &P43, &PLVM, &PR24, &PFULL }, 0x2d, 24, 1, 2, 4, 5, 2398, 0x1000000d, rec_f24, 4592, 3444, OGFW, OGFH },
    { { &PK30, &P43, &PLVM, &PR25, &PFULL }, 0x29, 25, 1, 2, 4, 4, 2500, 0x1000000d, rec_f25, 4592, 3444, OGFW, OGFH },
    { { &PK30, &P43, &PLVM, &PR30, &PFULL }, 0x28, 30, 1, 2, 4, 3, 2996, 0x1000000d, rec_f30, 4592, 3444, OGFW, OGFH },
    { { &P32 },                              0x28, 30, 2, 1, 0, 0, 0,    0,          0,       3792, 2528, 3504, 2336 },
};
#define NS NA(OGS)
static int armed, applied, cur = -1, why;                 /* cur: the set in place; why: og_pick's reason (OGW_*) */
int og_area;                                              /* Image Area: 0 Auto, 1 Crop, 2 Full Sensor (NOVA.CFG) */
static int og_asp;                                        /* Open Gate: 1 4:3, 2 3:2 */
volatile u32 og24_allow = 6;
int og_uv;
static void set16(u32 *base, u32 off, u16 v) { u16 *h = (u16 *)((u8 *)base + off); *h = v; }
static u32 rd(const og_w *w) { return (w->a >> 24) == 2 ? p_peek16(w->a & 0xffffff) : p_peek32(w->a & 0xffffff); }
static void wr(const og_w *w, u32 v) { u8 b[4] = { (u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24) }; if (rd(w) != v) p_code_patch(w->a & 0xffffff, b, w->a >> 24); }
#define EACH(s, w) for (u32 k_ = 0; k_ < 5 && (s)->p[k_]; k_++) for (const og_w *w = (s)->p[k_]->w, *e_ = w + (s)->p[k_]->n; w < e_; w++)
static int stock(void)
{
    for (u32 r = 0; r < NS; r++) EACH(&OGS[r], w) if (rd(w) != w->o) return 0;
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
#if OG_NATIVE_TEST >= 3
/* 0x24d982(key, *w, *h) = the encoder frame size for a Rec Quality key, from the key record's size enum (+0x24, via
 * 0x24d7f8). Called (19 Dec, enc1) from postboot2 only, at record start: 0xd2f082 (encoder setup) and 0xd43aee
 * (recording setup, stores w / h at +0x2c / +0x2e). enc2 bisect: 2304x1728 to the encoder setup at 24p (key 0x96),
 * to the recording setup at 30p (key 0x95); the other caller gets the stock size. */
volatile u32 og_enc_lr[4], og_enc_n, og_enc_key;
static void og_encsize(u32 key, u32 *w, u32 *h)
{
    u32 lr = (u32)__builtin_return_address(0) & ~1u, i;
    for (i = 0; i < 4 && og_enc_lr[i] && og_enc_lr[i] != lr; i++) { }
    if (i < 4 && !og_enc_lr[i]) og_enc_lr[i] = lr;
    og_enc_n++; og_enc_key = key;
    u32 e = ((u32 (*)(u32))(GA(0x24d,0x7f8) | 1u))(key);
    static const u16 sz[][3] = { { 0xb, 640, 480 }, { 6, 3328, 2496 }, { 9, 1920, 1080 }, { 8, 3840, 2160 }, { 7, 3504, 2336 },
                                 { 5, 2880, 2880 }, { 4, 4096, 2160 } };
    u32 ww = 1280, hh = 720;
    for (i = 0; i < NA(sz); i++) if (sz[i][0] == e) { ww = sz[i][1]; hh = sz[i][2]; break; }
#if OG_NATIVE_TEST >= 4                                   /* enc3: 24p encoder setup 1920x1080 (stock size, wrong mode); 30p all 2304x1728 */
    if (key == 0x96 && lr == GA(0xd2f,0x086)) { ww = 1920; hh = 1080; }
    if (key == 0x95 && !(cur >= 0 && OGS[cur].fps == 25)) { ww = 2304; hh = 1728; }   /* mk1: 25p = stock reference */
#else
    if ((key == 0x96 && lr == GA(0xd2f,0x086)) || (key == 0x95 && lr == GA(0xd43,0xaf2))) { ww = 2304; hh = 1728; }
#endif
    *w = ww; *h = hh;
}
#endif
#if OG_NATIVE_TEST == 5
/* mk1: each marked call site becomes bl og_mkK: log K (mask + first-hit order), then go on to the original target with
 * the caller's registers and lr. Targets are the original bl / blx targets (0xd2f48e's is ARM code). */
static const u32 mk_t[14] = { GA(0xd2e,0xda9), GA(0xd35,0xa91), GA(0xd38,0x7bd), GA(0xd31,0xff7), GA(0xd32,0xa4f), GA(0xdd9,0xc84),
                              GA(0xd4f,0x2ff), GA(0xd4f,0x2ff), GA(0xd4f,0x2ff), GA(0xd4f,0x2ff), GA(0xd5a,0xdd5), GA(0xd43,0xa97),
                              GA(0xd2e,0xf6f), GA(0xd2e,0xf6f) };
volatile u32 og_mk_mask, og_mk_n; volatile u8 og_mk_ord[10];
u32 og_mark(u32 k)
{
    if (!(og_mk_mask & (1u << k)) && og_mk_n < sizeof og_mk_ord) og_mk_ord[og_mk_n++] = (u8)k;
    og_mk_mask |= 1u << k; return mk_t[k];
}
#define MK(k) __attribute__((naked)) static void og_mk##k(void) { __asm__ volatile("push {r0-r4, lr}\n movs r0, #" #k "\n bl og_mark\n mov r12, r0\n pop {r0-r4, lr}\n bx r12\n"); }
MK(0) MK(1) MK(2) MK(3) MK(4) MK(5) MK(6) MK(7) MK(8) MK(9) MK(10) MK(11) MK(12) MK(13)
static void (*const og_mk[14])(void) = { og_mk0, og_mk1, og_mk2, og_mk3, og_mk4, og_mk5, og_mk6, og_mk7, og_mk8, og_mk9,
                                          og_mk10, og_mk11, og_mk12, og_mk13 };
#endif
static u32 val(const og_set_t *s, const og_w *w)
{
    switch (w->v) {
    case V_REC: return (u32)s->rec;      case V_LV: return bl_word(w->a & 0xffffff, (u32)og_lv_fmt);
    case V_MODE: return s->mode;         case V_FPS: return s->fps;   case V_F100: return s->f100;
    case V_DRV: return s->drv;           case V_CLS: return s->cls;   case V_ASP: return 0x2800u | s->q;
#if OG_NATIVE_TEST >= 3
    case V_ENC: return bl_word(w->a & 0xffffff, (u32)og_encsize) & ~(0x4000u << 16);   /* b.w */
#endif
#if OG_NATIVE_TEST == 5
    case V_MK + 0: case V_MK + 1: case V_MK + 2: case V_MK + 3: case V_MK + 4: case V_MK + 5: case V_MK + 6:
    case V_MK + 7: case V_MK + 8: case V_MK + 9: case V_MK + 10: case V_MK + 11: case V_MK + 12: case V_MK + 13:
        return bl_word(w->a & 0xffffff, (u32)og_mk[w->v - V_MK]);
#endif
    default: return w->v;
    }
}
static void copy(u32 *d, u32 n, u32 src) { for (u32 i = 0; i < n; i++) d[i] = p_peek32(src + 4 * i); }
/* movie records for timing row 22 (built at apply from the camera's own tables) */
static void build_recs(void)
{
    /* Crop 24p: the mode-10 29.97 record + sub-table with the 24p rate fields (mode 9 23.98) and the GX80 full_height values */
    static const u16 ro[] = { 0x10, 0x1a, 0x1c, 0x1e, 0x2a, 0x34, 0x46, 0x4a, 0xea, 0xf4, 0x100, 0x108 };
    copy(sub_c24, NA(sub_c24), GA(0x6fd,0x138));
    for (u32 i = 0; i < NA(ro); i++) set16(sub_c24, ro[i], p_peek16(GA(0x6fc,0xf44) + ro[i]));
    set16(sub_c24, 0x46, 892); set16(sub_c24, 0x108, 892);
    set16(sub_c24, 0x06, 18); set16(sub_c24, 0x0c, 3488); set16(sub_c24, 0x24, 244);
    set16(sub_c24, 0x106, 872); set16(sub_c24, 0x13c, 872); set16(sub_c24, 0x10e, 2);
    set16(sub_c24, 0x110, 878); set16(sub_c24, 0x112, 3166);
    copy(rec_c24, NA(rec_c24), GA(0x6fd,0x3e0));
    set16(rec_c24, 0x08, 770); set16(rec_c24, 0x0a, 1100); set16(rec_c24, 0x0c, 3571);
    rec_c24[0x1c / 4] = (u32)sub_c24;
    /* Full Sensor: the FHD 24p record 0x6fbedc and its sub-table 0x6fbd10 (rows 1316 -> 1716); 25 / 30p: shorter frame
     * (VMAX 3735 x 23.976 / rate), 30p with mode 8's 29.97 rate fields */
    copy(rec_f24, NA(rec_f24), GA(0x6fb,0xedc)); copy(sub_f24, NA(sub_f24), GA(0x6fb,0xd10));
    set16(sub_f24, 0x0c, 1716); rec_f24[0x1c / 4] = (u32)sub_f24;
    for (u32 i = 0; i < NA(rec_f25); i++) rec_f25[i] = rec_f30[i] = rec_f24[i];
    set16(rec_f25, 0x0c, 3582);
    set16(rec_f30, 0x0c, 2988); set16(rec_f30, 0x0a, 781);
    for (u32 i = 0; i < NA(sub_f30); i++) sub_f30[i] = sub_f24[i];
    static const u16 f30[] = { 0x2a, 0x34, 0xea, 0xf4, 0x100 };
    for (u32 i = 0; i < NA(f30); i++) set16(sub_f30, f30[i], p_peek16(GA(0x6fc,0xbc0) + f30[i]));
    set16(sub_f30, 0x46, 818); set16(sub_f30, 0x108, 1494); set16(sub_f30, 0x4a, 0x4b);
    rec_f30[0x1c / 4] = (u32)sub_f30;
}
static int og_apply(int r)
{
    if (applied) return 0;
    if (!stock()) return -1;
    build_recs();
    EACH(&OGS[r], w) wr(w, val(&OGS[r], w));
    applied = 1; cur = r;
#if OG_RELATCH
    { extern void og_relatch_arm(void); og_relatch_arm(); }
#endif
    return 0;
}
static void og_restore(void)
{
    if (cur >= 0) EACH(&OGS[cur], w) wr(w, w->o);
    applied = 0; cur = -1;
}
/* the set for this Rec Quality, Open Gate and Image Area, or -1 with the reason in why */
static int og_pick_q(int asp, int area, u32 q, int *w);
static int og_pick(int asp, int area, int *w) { return og_pick_q(asp, area, p_peek8(G80_QUALITY), w); }
static int og_pick_q(int asp, int area, u32 q, int *w)
{
    *w = OGW_REC;
    if (p_peek8(G80_FORMAT) != 5) return -1;
    if (p_peek8(GA(0x20bd,0x43c)) != 0) { *w = OGW_4KPHOTO; return -1; }
    if (G80_ESTAB_ON()) { *w = OGW_ESTAB; return -1; }
    int c = -1, f = -1;
    for (u32 i = 0; i < NS; i++) if (OGS[i].q == q) { *w = OGW_COMBO; if (OGS[i].asp == asp) { if (OGS[i].area == 1) c = (int)i; else f = (int)i; } }
    int r = area == 1 ? c : area == 2 ? f : c >= 0 ? c : f;
    if (r >= 0) *w = OGW_OK;
    return r;
}
static int og_ready(void) { return og_pick(og_asp, og_area, &why); }

int og_fps(void) { return cur >= 0 ? OGS[cur].fps : 0; }
int og_mode4(void) { return cur >= 0 && OGS[cur].mode == 4; }
int og_state(void) { return armed ? og_asp : OG_OFF; }
int og_is24(void) { return applied; }
int og_is24c(void) { return 0; }                          /* the GX80 24.00p playback mark (expo.c) is not ported */
int og_is24c23(void) { return 0; }
int og_fh_active(void) { return applied; }
int og_paused(void) { return armed && !applied; }
/* mode: 0 off (restores), 1 4:3, 2 3:2: arms; the set goes in when Rec Quality matches (og_poll). 0 ok, <0 refused */
const char *og_area_name[3] = { "Auto", "Crop 1.11x", "Full Sensor 2.3K" };   /* the Image Area choices: Crop names its factor */
int og_set(int mode)
{
    if (p_recording()) return -2;
    if (mode) og_area_name[1] = mode == 2 ? "Crop 1.21x" : "Crop 1.11x";   /* 4592/3792, 4592/4128 */
    if (mode == OG_OFF) { armed = 0; if (applied) og_restore(); return 0; }
    if (!applied && !stock()) return -1;
    armed = 1; og_asp = mode;
    if (applied) og_restore();
    { int r = og_ready(); if (r >= 0 && og_apply(r) < 0) { armed = 0; return -1; } }
    return 0;
}
/* slow loop: the right set in place for Rec Quality / Image Area, paused otherwise; never while recording.
 * Returns +1 applied, -1 paused, 0 no change. */
/* 19 Dec test ogr3: at boot with HDMI the camera keeps the stock readout in standby until Rec Quality changes. NOVA
 * does the user's fix itself, as two separate changes on the UI task (setter 0x334ad8 + the menu-close change request
 * 0x1f694a(1) / 0x1f66ec(1)): 4K 25p, then 2 s later back. Gated on live view being up for 1 s. Diagnostics in the tag. */
#if OG_RELATCH
static volatile u32 rl_runs, rl_ret, rl_tfire, rl_tapply, rl_tlive;
static void og_relatch_ui(u32 q)
{
    ((void (*)(u32))(GA(0x334,0xad8) | 1))(q);
    ((void (*)(u32))(GA(0x1f6,0x94a) | 1))(1);
    ((void (*)(u32))(GA(0x1f6,0x6ec) | 1))(1);
    rl_runs++;
}
/* ogr5: the set for Rec Quality q goes in BEFORE the camera is switched to q: the setter rebuilds live view at once
 * (ogr4: 25p came up wide, the step back to 30p rebuilt before og_poll had put the 30p set back: crop again) */
static int og_pick_q(int asp, int area, u32 q, int *w);
static void og_preset(u32 q)
{
    int w, r = og_pick_q(og_asp, og_area, q, &w);
    if (r < 0 || r == cur) return;
    if (applied) og_restore();
    og_apply(r);
}
static int rl_state; static u32 rl_t, rl_q;                 /* 0 waiting, 1 armed, 3 first change sent, 2 done */
void og_relatch_arm(void) { if (!rl_state) { rl_state = 1; rl_tapply = p_ticks(); } }
static void og_relatch_tick(void)
{
    extern int hud_style(void); static u32 live_since; u32 now = p_ticks();
    if (!hud_style()) { live_since = 0; return; }
    if (!rl_tlive) rl_tlive = now;
    if (!live_since) { live_since = now | 1; return; }
    if ((int)(now - live_since) < 8000 || p_recording()) return;   /* ogr4: 8 s (with HDMI the notice lasts ~5 s and still counts as live view) */
    if (rl_state == 1 && applied) { rl_q = p_peek8(G80_QUALITY); rl_state = 3; rl_t = now; rl_tfire = now;
        u32 o = rl_q == 0x29 ? 0x28 : 0x29; og_preset(o); rl_ret = (u32)p_ui_call((u32)og_relatch_ui | 1, o, 0, 0, 0); }
    else if (rl_state == 3 && (int)(now - rl_t) >= 3000) { rl_state = 2; og_preset(rl_q); p_ui_call((u32)og_relatch_ui | 1, rl_q, 0, 0, 0); }
}
#endif
int og_poll(void)
{
#if OG_RELATCH
    og_relatch_tick();
#endif
    if (!armed || p_recording()) return 0;
    int want = og_ready();
    if (want == cur) return 0;
    if (applied) og_restore();
    if (want >= 0) return og_apply(want) == 0 ? 1 : 0;   /* a refused apply retries quietly */
    return -1;
}
void og_uv_changed(void) { }
#if OG_NATIVE_TEST >= 3
u32 og_diag_seq(void) { return og_enc_n + og_enc_lr[0] + og_enc_lr[1] + og_enc_lr[2] + og_enc_lr[3]
#if OG_NATIVE_TEST == 5
    + og_mk_mask * 3 + og_mk_n
#endif
    ; }
#else
u32 og_diag_seq(void) { return 0; }
#endif
int og_fh_poll(void) { return 0; }
#define OG_DIAG 0                                         /* 19 Dec test ogd1: HDMI-at-boot standby crop (cached LV format) */
#if OG_DIAG
int fmt_hex(char *d, u32 v, int digits); static char *put(char *p, const char *s); static char *num(char *p, int v);
void og_dtext(char *b)                                    /* F cached LV format 0x1d9dc7a, D5 / D16 output-device tests 0x2703f6 */
{
    extern int hud_style(void); char *p = b;               /* R state, P ui_call ret, N runs, A apply / L live / F fire (0.1 s), S live now, Q */
    p = put(p, "R"); p = num(p, rl_state); p = put(p, " P"); p = num(p, (int)rl_ret); p = put(p, " N"); p = num(p, (int)rl_runs);
    p = put(p, " A"); p = num(p, (int)(rl_tapply / 100)); p = put(p, " L"); p = num(p, (int)(rl_tlive / 100));
    p = put(p, " F"); p = num(p, (int)(rl_tfire / 100)); p = put(p, " S"); p = num(p, hud_style() != 0);
    p = put(p, " Q"); p += fmt_hex(p, p_peek8(G80_QUALITY), 2); *p = 0;
}
u32 og_dhash(void) { extern int hud_style(void); return rl_state * 3u + rl_runs * 5u + rl_ret * 7u + p_peek8(G80_QUALITY) * 11u + (u32)(hud_style() != 0) + (rl_tlive ? 13u : 0) + (rl_tfire ? 17u : 0); }
#else
void og_dtext(char *b) { b[0] = 0; }
u32 og_dhash(void) { return 0; }
#endif

/* ---- what the tag, toast and menu show: built from the numbers (agreed 19 Dec) ---- */
static char *put(char *p, const char *s) { while (*s) *p++ = *s++; *p = 0; return p; }
static char *num(char *p, int v) { p += fmt_int(p, v); *p = 0; return p; }
static char *wxh(char *p, int w, int h, int u) { p = num(p, w); p = put(p, u ? "×" : "x"); return num(p, h); }
/* for asp / area (the menu's values, or the live ones with asp < 0): fills o; returns the set or -1 (o->why) */
int og_info(int asp, int area, og_info_t *o)
{
    if (asp < 0) { asp = armed ? og_asp : 0; area = og_area; }
    int w = OGW_OFF, r = asp ? og_pick(asp, area, &w) : -1; o->why = w; o->asp = asp; o->area = area; o->set = r;
    if (r < 0) { o->sw = o->sh = o->fw = o->fh = 0; o->fps = 0; o->x2 = 0; o->used = 0; return -1; }
    const og_set_t *s = &OGS[r];
    o->sw = s->sw; o->sh = s->sh; o->fw = s->fw; o->fh = s->fh; o->fps = s->fps; o->x2 = s->mode == 4; o->used = s->area;
    return r;
}
/* two lines; u = the menu / tag font (× › ·), else plain ASCII for toasts. Returns 1 amber (paused / not possible) */
int og_text(const og_info_t *o, char *l1, char *l2, int u)
{
    const char *dot = u ? "  ·  " : " - ", *gt = u ? " › " : " > ";
    if (o->why == OGW_OFF) { put(l1, "OPEN GATE OFF"); put(l2, "4K 16:9 = dashed box"); return 2; }
    char *p = put(l1, "OPEN GATE "); p = put(p, o->asp == 2 ? "3:2" : "4:3");
    if (o->set < 0) {
        p = put(p, dot); put(p, "PAUSED");
        if (o->why == OGW_4KPHOTO) { p = put(l2, "4K Photo on"); p = put(p, dot); put(p, "open gate paused"); }
        else if (o->why == OGW_ESTAB) put(l2, "set E-Stabilization (Video) off");
        else if (o->why == OGW_REC) put(l2, o->asp == 2 ? "set Rec Quality 4K 30p (MP4)" : "set Rec Quality 4K 24p / 25p / 30p (MP4)");
        else if (o->asp == 2) { p = put(l2, "3:2: Crop 30p only"); p = put(p, dot);   /* 30p with Full Sensor: Image Area; 24p / 25p: Rec Quality */
            put(p, p_peek8(G80_QUALITY) == 0x28 ? "set Image Area Crop or Auto" : "set Rec Quality 4K 30p"); }
        else { p = put(l2, "Crop: 24p only"); p = put(p, dot); put(p, "use Full Sensor 2.3K or Auto"); }
        return 1;
    }
    p = put(p, dot);
    if (!o->area) { p = put(p, "AUTO"); p = put(p, gt); }
    if (o->used == 2) { p = put(p, "FULL SENSOR 2.3K"); if (o->area) { p = put(p, gt); p = put(p, "4K"); } }   /* 19 Dec: the real detail */
    else p = put(p, "CROP ");
    if (o->used == 1) { int c = 4592 * 100 / o->sw; p = num(p, c / 100); p = put(p, c % 100 < 10 ? ".0" : "."); p = num(p, c % 100); p = put(p, u ? "×" : "x"); }
    p = put(p, dot); p = num(p, o->fps); put(p, "p");
#if OG_NATIVE_TEST >= 3
    if (applied) { static const char hx[] = "0123456789abcdef"; p = l2; *p++ = 'K';
        for (int b = 4; b >= 0; b -= 4) *p++ = hx[(og_enc_key >> b) & 15];
#if OG_NATIVE_TEST == 5
        *p++ = ' '; for (u32 i = 0; i < og_mk_n; i++) *p++ = hx[og_mk_ord[i] & 15];   /* markers, first-hit order (a = 10 .. d = 13) */
#else
        for (int i = 0; i < 4 && og_enc_lr[i]; i++) { *p++ = ' '; for (int b = 20; b >= 0; b -= 4) *p++ = hx[(og_enc_lr[i] >> b) & 15]; }
#endif
        *p++ = ' '; *p++ = 'n'; p = num(p, (int)(og_enc_n > 999 ? 999 : og_enc_n)); return 0; }
#endif
    p = l2; if (o->x2) { p = wxh(p, 2, 2, u); p = put(p, " READ "); p = wxh(p, o->sw / 2, o->sh / 2, u); }   /* the real pixels */
    else p = wxh(p, o->sw, o->sh, u); p = put(p, gt); p = wxh(p, o->fw, o->fh, u); p = put(p, dot);
    put(p, o->fw == o->sw / 2 + 8 ? "NATIVE" : o->x2 ? "UPSCALED" : "OVERSAMPLED");
    return 0;
}
/* 19 Dec (agreed): the compact tag, one line: "OG 4:3 · 2.3K" / "OG 4:3 · CROP"; "" when there is nothing to record */
int og_tag_mode = 2;                                      /* NOVA.CFG og_tag: 3 Off, else On; kept in step with og_tag_off (ovl.c) */
int og_tag_off;                                           /* 21 Dec (agreed): Open gate tag On / Off (NOVA.CFG og_tags) */
/* 21 Dec (agreed): the GATE row of the tag column, both HUD styles: "4:3  ·  2.3K", "4:3  ·  CROP 1.1×", "4:3  ·  PAUSED" */
void og_ctext(const og_info_t *o, char *b)
{
#ifdef NOVA_G80
    char *p = put(b, o->asp == 2 ? "3:2 " : "4:3 ");       /* 22 Dec (owner): no dot, the column stays narrower */
#else
    char *p = put(b, o->asp == 2 ? "3:2" : "4:3"); p = put(p, "  ·  ");
#endif
    if (o->set < 0) { put(p, "PAUSED"); return; }
    if (o->used == 2) { put(p, "2.3K"); return; }
    int c = o->sw ? (45920 + o->sw / 2) / o->sw : 10; p = put(p, "CROP "); p = num(p, c / 10); *p++ = '.'; p = num(p, c % 10); put(p, "×");
}
/* 21 Dec (agreed): why a paused open gate is paused, short enough for the 3 s live-view message; "" = not paused */
void og_hint(const og_info_t *o, char *b)
{
    b[0] = 0; if (o->set >= 0 || o->why == OGW_OFF) return;
    if (o->why == OGW_4KPHOTO) put(b, "Open gate: 4K Photo is on");
    else if (o->why == OGW_ESTAB) put(b, "Open gate: set E-Stab. off");
    else if (o->why == OGW_REC) put(b, o->asp == 2 ? "Open gate: set 4K 30p" : "Open gate: set 4K 24/25/30p");
    else if (o->asp == 2) put(b, p_peek8(G80_QUALITY) == 0x28 ? "Open gate 3:2: set Crop/Auto" : "Open gate 3:2: set 4K 30p");
    else put(b, "Open gate Crop: 24p only");
}
/* sensor diagram (menu preview card / S9 help): outer = the 4592x3448 sensor, filled = recorded area (checker = 2x2),
 * dashed = native 4K (4128x2322); amber outline when paused / not possible. Drawn from the numbers: no images. */
void og_diagram(int x, int y, int w, int h, const og_info_t *o)
{
    int sw = w * 3448 / 4592 <= h ? w : h * 4592 / 3448, sh = sw * 3448 / 4592;
    x += (w - sw) / 2; y += (h - sh) / 2;
    u32 amber = RGB(255, 176, 32), line = o->set < 0 && o->why != OGW_OFF ? amber : RGB(150, 150, 150);
    g_fill(x, y, sw, sh, RGB(28, 28, 28));
    if (o->set >= 0) {
        int rw = sw * o->sw / 4592, rh = sh * o->sh / 3448, rx = x + (sw - rw) / 2, ry = y + (sh - rh) / 2;
        u32 a = RGB(64, 160, 100), b = RGB(40, 112, 70);
        if (!o->x2) g_fill(rx, ry, rw, rh, a);
        else for (int j = 0; j < rh; j += 8) for (int i = 0; i < rw; i += 8)
            g_fill(rx + i, ry + j, i + 8 > rw ? rw - i : 8, j + 8 > rh ? rh - j : 8, ((i ^ j) & 8) ? b : a);
    }
    g_fill(x, y, sw, 2, line); g_fill(x, y + sh - 2, sw, 2, line); g_fill(x, y, 2, sh, line); g_fill(x + sw - 2, y, 2, sh, line);
    int kw = sw * 4128 / 4592, kh = sh * 2322 / 3448, kx = x + (sw - kw) / 2, ky = y + (sh - kh) / 2;
    u32 d = RGB(240, 240, 240);
    for (int i = 0; i < kw; i += 10) { int n = i + 6 > kw ? kw - i : 6; g_fill(kx + i, ky, n, 1, d); g_fill(kx + i, ky + kh - 1, n, 1, d); }
    for (int j = 0; j < kh; j += 10) { int n = j + 6 > kh ? kh - j : 6; g_fill(kx, ky + j, 1, n, d); g_fill(kx + kw - 1, ky + j, 1, n, d); }
}
#endif /* NOVA_G80 */
#ifdef NOVA_G80
int og_qcode(void) { return p_peek8(G80_QUALITY); }   /* Rec Quality code (expo.c shutter angle: code -> frame rate, owner 21 Dec) */
#endif
