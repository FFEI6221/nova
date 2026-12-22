/* g9_ae.c -- nightG9F-AE: Min. Shutter Speed for Auto ISO + Auto-ISO lower/upper limits (photo) + upper (video).
 * Data/limit patches consumed by the firmware itself (no AE-loop fighting). GX80 v1.2 program. */
#include "g9_ae.h"
#include "g9ports.h"

#ifdef NOVA_G80
/* port13 G80: the same Auto-ISO table block (0x90 bytes from v1.2 0x467340, byte-identical apart from its own pointers)
 * sits at 0x485ef0; the movie ceiling is movw r9 (not r8) at the relocated C_MOVHI. Written in parts: kept out of the
 * v1.2 address rewrite. */
#define T_ENTRY   ((0x485f0u << 4) | 0x8u)
#define T_FLASH1  ((0x485f1u << 4) | 0x8u)
#define T_FLASH2  ((0x485f6u << 4) | 0xcu)
#define MOVHI_RD  9u
#else
#define T_ENTRY   0x467358u      /* default P/A Auto-ISO table entry {s16 Tv_thr, Sv_lo, Sv_hi}: 00 06 00 01 00 05 */
#define T_FLASH1  0x467368u      /* flash table entry: 00 06 00 01 00 01 */
#define T_FLASH2  0x4673bcu      /* flash table entry: 00 06 00 01 00 03 */
#define MOVHI_RD  8u
#endif
#define C_OFS76   0x12f9f2u      /* ldrh.w r5,[ip,#0x76] (focal offset) : bc f8 76 50 */
#define C_MOVHI   0x145876u      /* movw r8,#0x500 (movie Auto-ISO ceiling) : 40 f2 00 58 */
#define C_ECAPP   0x130904u      /* EC application entry: push {r4,r5,r6,lr}; mov r5,r0 : 70 b5 05 46 */

static const u8 o_entry[6]  = {0x00,0x06,0x00,0x01,0x00,0x05};
static const u8 o_flash1[6] = {0x00,0x06,0x00,0x01,0x00,0x01};
static const u8 o_flash2[6] = {0x00,0x06,0x00,0x01,0x00,0x03};
static const u8 o_ofs76[4]  = {0xbc,0xf8,0x76,0x50};
static const u8 o_movhi[4]  = {0x40,0xf2,0x00,0x58};
static const u8 n_ofs76[4]  = {0x00,0x25,0x00,0xbf};   /* movs r5,#0 ; nop */
static const u8 o_ecapp[4]  = {0x70,0xb5,0x05,0x46};

static int g_ok, g_on, g_hook;
static i16 g_bias[3];                      /* indexed by firmware metering code out+0: 0 spot, 1 centre, 2 multi; EV*256 */
static u16 g_tramp[4];                     /* displaced push/mov + b.w 0x130908 (executed from NOVA RAM) */
#ifdef NOVA_G80
/* 22 Dec 2026, G80 check rows (menu: Exposure offset adjust). The EC routine is byte-identical to the GX80's and has the
 * same five callers; the live-view AE pass (0x2987e0, when block+0x1b is 1 = an auto-exposure mode) calls it from
 * 0x155e80. The block (out) is refilled before every pass by 0x1bf3fc: out+0 is 0 / 1 / 2 for the camera's Metering
 * Mode Spot / Centre weighted / Multiple (setting cfg+0x1e = 0 / 2 / 1), or 3..5 in special states (no offset then).
 * Written in parts: kept out of the v1.2 address rewrite. */
#define LV_RET    ((0x155e8u << 4) | 0x5u)       /* return address of the live-view call (thumb bit set) */
static g9_ae_diag g_diag;
/* 22 Dec 2026 (agreed with the owner: the live view shows the offset, and it applies to video). The hook above shifts only
 * the stills Bv (0x1e0c60c): the live-view solver 0x29c5e2 takes the smoothed metered Bv 0x1e0c60a and never passes
 * 0x154eec. The camera's own EC reaches the live view and movie exposure through 0x29a89c (EC index -> EV*256), called
 * from four places in the per-frame AE task (block+8 = sl, 3 in movie modes; 1 / 2 = no EC, e.g. M):
 *   0x29b22c  sl 0:  negative part, -3..0 EV, metering target 0x1e0c6cc (taken back out of the stills Bv at 0x29b37a)
 *   0x29b23e  sl 3:  movie, capped at block+0x8e (+3 EV): the real movie exposure
 *   0x29e866  r4 0:  positive part, 0..+3 EV, display gain 0x1e0c698 (live view only)
 *   0x29e8a0  r4 3:  movie, what exceeds the cap as gain
 * Each BL is pointed at ev_stub, which adds the offset of the camera's Metering Mode to the firmware's answer. Static
 * analysis (fable, 22 Dec); camera test pending. */
#include "gx80_state.h"
#define EC_EV     ((0x29a89u << 4) | 0xcu)       /* s32 ec_ev(u32 idx): EV*256 */
static const u32 ev_site[4] = { ((0x29b22u << 4) | 0xcu), ((0x29b23u << 4) | 0xeu), ((0x29e86u << 4) | 0x6u), ((0x29e8au << 4) | 0x0u) };
static u8 ev_orig[4][4];
static int g_ev;                                  /* the four BLs point at ev_stub */
static volatile u32 g_ev_t, g_ev_seen;              /* last time the firmware asked for the EC of the exposure target */
static i32 ev_stub(u32 idx)
{
    i32 v = ((i32 (*)(u32))(EC_EV | 1u))(idx);
    int s = st_metering_raw();                    /* 1 multi, 2 centre, 0 spot */
    int m = s == 1 ? 2 : s == 2 ? 1 : s == 0 ? 0 : 3;
    return m < 3 ? v + g_bias[m] : v;
}
/* the two exposure-target sites (0x29b22c stills / live view, 0x29b23e movie): the firmware reaches them only when the
 * mode takes EC (sl 1 / 2 = no EC, e.g. M): that is when the offset acts (owner 22 Dec: a mode word reads 0x12 in every
 * Creative Video mode, so the mode could not tell) */
static i32 ev_stub_t(u32 idx) { g_ev_t = p_ticks(); g_ev_seen = 1; return ev_stub(idx); }
/* the EXPO row of the tag column (agreed 22 Dec): the offset of the camera's Metering Mode as "+1/3 EV" into p.
 * 0 = no row (offset 0 or the hook not in), 1 = acting, 2 = hollow: set but M / Creative Video M (no auto exposure;
 * Smooth ISO runs only there and meters itself) */
int g9_ae_expo_tag(char *p)
{
    static const char *const fr[7] = { "", "1/6", "1/3", "1/2", "2/3", "5/6", "1" };
    int s = st_metering_raw(), m = s == 1 ? 2 : s == 2 ? 1 : s == 0 ? 0 : 3, q;
    p[0] = 0;
    if (!g_hook || m > 2 || !g_bias[m]) return 0;
    q = g_bias[m] * 3 / 128; if (q > 6) q = 6; if (q < -6) q = -6;
    if (!q) return 0;
    *p++ = q > 0 ? '+' : '-';
    { const char *f = fr[q < 0 ? -q : q]; while (*f) *p++ = *f++; }
    *p++ = ' '; *p++ = 'E'; *p++ = 'V'; *p = 0;
    if (g_ev) return g_ev_seen && (u32)(p_ticks() - g_ev_t) < 500u ? 1 : 2;
    return st_mode() == ST_MODE_M ? 2 : 1;
}
void g9_ae_get_diag(g9_ae_diag *d) { *d = g_diag; d->on = (u8)(g_hook != 0); }
#endif

/* Thumb-2 B.W / BL encoder (same as native.c enc_branch) */
static int enc_b(u32 at, u32 to, int link, u8 *out)
{
    i32 off = (i32)((to & ~1u) - (at + 4));
    u32 o, s, i1, i2; u16 h1, h2;
    if (off < -0x1000000 || off > 0xfffffe) return -1;
    o = (u32)off; s = (o >> 24) & 1; i1 = (o >> 23) & 1; i2 = (o >> 22) & 1;
    h1 = (u16)(0xf000u | (s << 10) | ((o >> 12) & 0x3ffu));
    h2 = (u16)((link ? 0xd000u : 0x9000u) | (((~(i1 ^ s)) & 1u) << 13) | (((~(i2 ^ s)) & 1u) << 11) | ((o >> 1) & 0x7ffu));
    out[0] = (u8)h1; out[1] = (u8)(h1 >> 8); out[2] = (u8)h2; out[3] = (u8)(h2 >> 8);
    return 0;
}

typedef void (*ecapp_fn)(u8 *out, i16 *bv, u32 ec, u32 cfg);
/* replaces 0x130904: Bv -= bias(metering) [smaller Bv = brighter], then the original routine via the trampoline */
static void g9_ae_ec_hook(u8 *out, i16 *bv, u32 ec, u32 cfg)
{
    u8 m = out[0];
#ifdef NOVA_G80
    int lv = (u32)__builtin_return_address(0) == LV_RET;
    i16 in = *bv;
#endif
#ifdef NOVA_G80
    /* 22 Dec (camera check rows): in P with Multi the live-view pass reports code 5, not 2 (c5 s1 e15), so the offset was
     * never taken. Above 2 the camera's own Metering Mode setting (cfg+0x1e: 0 spot, 1 multi, 2 centre) picks the row. */
    if (m >= 3) { u8 st = ((const u8 *)cfg)[30]; m = st == 0 ? 0 : st == 1 ? 2 : st == 2 ? 1 : 3; }
#endif
    if (m < 3 && g_bias[m]) *bv = (i16)(*bv - g_bias[m]);
    ((ecapp_fn)((u32)g_tramp | 1u))(out, bv, ec, cfg);
#ifdef NOVA_G80
    g_diag.calls++;
    if (lv) {
        g_diag.lv++; g_diag.code = m;   /* metering row used (after the setting map) */ g_diag.set = ((const u8 *)cfg)[30]; g_diag.ec = (u8)ec;   /* cfg+0x1e: Metering Mode */
        g_diag.bias = m < 3 ? g_bias[m] : 0; g_diag.bv_in = in; g_diag.bv_out = *bv;
    }
#endif
}

static int same(u32 a, const u8 *b, u32 n) { u32 i; for (i = 0; i < n; i++) if (p_peek8(a + i) != b[i]) return 0; return 1; }
static void put16(u32 a, u16 v) { p_poke8(a, (u8)v); p_poke8(a + 1, (u8)(v >> 8)); }   /* byte writes: no alignment issue */

i16 g9_ae_minss_tv(u8 n)
{
    if (n == 0 || n > 43) return 0x600;
    /* 3584 = 1/16000 (firmware value), step 1/3 EV = 256/3; integer math: 3584 - (256*(n-1)+1)/3 */
    return (i16)(3584 - (i32)((256u * (u32)(n - 1) + 1u) / 3u));
}

/* ISO -> Sv APEX*256 (0 = ISO 100), 1/3-EV grid: find k with 100*2^(k/3) closest */
static i16 iso_sv(u16 iso)
{
    static const u16 t[] = {100,125,160,200,250,320,400,500,640,800,1000,1250,1600,2000,2500,3200,
                            4000,5000,6400,8000,10000,12800,16000,20000,25600};
    u32 k, best = 0; i32 bd = 0x7fffffff;
    for (k = 0; k < sizeof t / sizeof t[0]; k++) { i32 d = (i32)t[k] - (i32)iso; if (d < 0) d = -d; if (d < bd) { bd = d; best = k; } }
    return (i16)((256u * best + 1u) / 3u);
}

/* Thumb-2 T3 MOVW Rd,#imm16 */
static void enc_movw(u8 *o, u32 rd, u32 imm)
{
    u16 h1 = (u16)(0xf240u | ((imm >> 1) & 0x400u) | ((imm >> 12) & 0xfu));
    u16 h2 = (u16)(((imm << 4) & 0x7000u) | (rd << 8) | (imm & 0xffu));
    o[0] = (u8)h1; o[1] = (u8)(h1 >> 8); o[2] = (u8)h2; o[3] = (u8)(h2 >> 8);
}

int g9_ae_init(void)
{
    g_ok = 0;
    if (!same(T_ENTRY, o_entry, 6) || !same(T_FLASH1, o_flash1, 6) || !same(T_FLASH2, o_flash2, 6)) return G9P_ERR_VERSION;
    if (!same(C_OFS76, o_ofs76, 4) || !same(C_MOVHI, o_movhi, 4) || !same(C_ECAPP, o_ecapp, 4)) return G9P_ERR_VERSION;
    {   /* trampoline: 70 b5 05 46 ; b.w 0x130908 */
        u8 t[8]; u32 i;
        t[0] = 0x70; t[1] = 0xb5; t[2] = 0x05; t[3] = 0x46;
        if (enc_b((u32)&g_tramp[2], C_ECAPP + 4, 0, t + 4)) return G9P_ERR_VERSION;
        p_code_patch((u32)g_tramp, t, 8);                 /* writes + cache maintenance */
        for (i = 0; i < 8; i++) if (p_peek8((u32)g_tramp + i) != t[i]) return G9P_ERR_VERSION;
    }
    g_ok = 1;
    return 0;
}

void g9_ae_remove(void)
{
#ifdef NOVA_G80
    if (g_ev) { u32 i; for (i = 0; i < 4; i++) p_code_patch(ev_site[i], ev_orig[i], 4); g_ev = 0; }
#endif
    if (g_hook) { p_code_patch(C_ECAPP, o_ecapp, 4); g_hook = 0; }   /* unhook first; tramp stays valid for a racing caller */
    g_bias[0] = g_bias[1] = g_bias[2] = 0;
    if (!g_on) return;
    p_code_patch(T_ENTRY, o_entry, 6);
    p_code_patch(T_FLASH1, o_flash1, 6);
    p_code_patch(T_FLASH2, o_flash2, 6);
    p_code_patch(C_OFS76, o_ofs76, 4);
    p_code_patch(C_MOVHI, o_movhi, 4);
    g_on = 0;
}

int g9_ae_apply(const g9_ae_cfg *c)
{
    i16 lo, hi, vhi, tv;
    u8 b[4];
    u32 i;
    if (!g_ok) return G9P_ERR_VERSION;
    if (!c) return G9P_ERR_ARG;
    if (c->minss_photo > 43 || c->iso_lo_video) return G9P_ERR_ARG;
    for (i = 0; i < 3; i++) if (c->expo_ofs[i] < -6 || c->expo_ofs[i] > 6) return G9P_ERR_ARG;
    lo  = c->iso_lo_photo ? iso_sv(c->iso_lo_photo) : 0x100;
    hi  = c->iso_hi_photo ? iso_sv(c->iso_hi_photo) : 0x500;
    vhi = c->iso_hi_video ? iso_sv(c->iso_hi_video) : 0x500;
    if (lo > 0x500 || hi < 0x100 || hi > 0x800 || vhi < 0x100 || vhi > 0x800 || lo > hi) return G9P_ERR_ARG;
    g9_ae_remove();
    if (c->expo_ofs[0] || c->expo_ofs[1] || c->expo_ofs[2]) {
        /* cfg order multi, centre, spot -> firmware metering code 2, 1, 0; 1/6 EV = 256/6 */
        g_bias[2] = (i16)(((i32)c->expo_ofs[0] * 128) / 3);
        g_bias[1] = (i16)(((i32)c->expo_ofs[1] * 128) / 3);
        g_bias[0] = (i16)(((i32)c->expo_ofs[2] * 128) / 3);
        if (enc_b(C_ECAPP, (u32)&g9_ae_ec_hook, 0, b)) { g_bias[0] = g_bias[1] = g_bias[2] = 0; return G9P_ERR_STATE; }
        p_code_patch(C_ECAPP, b, 4);
        g_hook = 1;
#ifdef NOVA_G80
        {   /* live view + movie: only when all four sites still hold BL 0x29a89c */
            u32 k; int ok = 1;
            for (k = 0; k < 4 && ok; k++) { if (enc_b(ev_site[k], EC_EV, 1, ev_orig[k]) || !same(ev_site[k], ev_orig[k], 4)) ok = 0; }
            if (ok) { for (k = 0; k < 4; k++) { if (enc_b(ev_site[k], k < 2 ? (u32)&ev_stub_t : (u32)&ev_stub, 1, b)) break; p_code_patch(ev_site[k], b, 4); }
                      if (k < 4) { while (k--) p_code_patch(ev_site[k], ev_orig[k], 4); } else g_ev = 1; }
        }
#endif
    }
    if (!c->minss_photo && !c->iso_lo_photo && !c->iso_hi_photo && !c->iso_hi_video) return 0;
    tv = c->minss_photo ? g9_ae_minss_tv(c->minss_photo) : 0x600;
    put16(T_ENTRY, (u16)tv); put16(T_ENTRY + 2, (u16)lo); put16(T_ENTRY + 4, (u16)hi);   /* data: no cache flush needed */
    if (c->minss_photo && c->minss_flash) { put16(T_FLASH1, (u16)tv); put16(T_FLASH2, (u16)tv); }
    if (c->minss_photo) p_code_patch(C_OFS76, n_ofs76, 4);              /* fixed user value: ignore 1/f offset */
    if (vhi != 0x500) { enc_movw(b, MOVHI_RD, (u32)(u16)vhi); p_code_patch(C_MOVHI, b, 4); }
    g_on = 1;
    return 0;
}
