/* NOVA menu content. Items marked FL_RESEARCH are placeholders for features whose firmware side is still being mapped. */
#include "s9menu.h"                                 /* S9: */
#include "menu.h"
#include "feat.h"
#include "lutgroups.h"
#include "g9menu.h"   /* G9P */
#include "i18n.h"
#ifdef NOVA_G80
#include "gx80.h"                                    /* dcache_clean for the Frame rates write */
#endif
#define N(a) (int)(sizeof(a) / sizeof(a[0]))
#ifndef NOVA_VERSION
#define NOVA_VERSION "slim 1"
#endif
static void look_changed(item *it) { (void)it; feat_apply_look(); }
static void limit_changed(item *it) { (void)it; feat_apply_rec_limit(); menu_toast(feat_status(), 1800); }
#if defined(NOVA_TEST) && !defined(NOVA_G80)   /* GX80 test builds only: see fw.c p_screenshot */
static void act_shot(item *it) { (void)it; feat_screenshot(); }   /* slim: developer tool, TEST build only */
#endif
void pages_lang_names(void);
static void theme_changed(item *it);
static void act_reset(item *it) { (void)it; feat_reset_all(); theme_changed(0); menu_toast(tr("NOVA settings reset"), 1600); }
static const char *inf_cfg(item *it) { (void)it; return feat_cfg_state(); }
#ifdef NOVA_G80
static void act_prep(item *it) { (void)it; feat_keeper_prepare_request(); menu_close(); }   /* the work runs in NOVA's task, menu closed */
static const char *inf_prep(item *it) { (void)it; return feat_keeper_state(); }
static void act_kcard(item *it) { (void)it; feat_keeper_card_request(); menu_close(); }
static const char *inf_kcard(item *it) { (void)it; return feat_keeper_card_state(); }
static item ask_copy = {"Copy NOVA to this card", IT_ACTION, FL_DANGER, IC_SD_CARD, 0, 0,0, 0,0,0,0, act_kcard, 0, "From memory: NOVA, your settings and the film and LUT that are on. Other films need Keep NOVA for swap/format", 0};
#ifdef NOVA_G80
#define KC_NEW 0                 /* 23 Dec (owner): no NEW badge on "NOVA on this card" */
#else
#define KC_NEW FL_NEW
#endif
static item ask_upd = {"Update NOVA on this card", IT_ACTION, FL_DANGER, IC_SD_CARD, 0, 0,0, 0,0,0,0, act_kcard, 0, "This card has an older NOVA. Replaces it with this one; the card keeps its settings and films", 0};
void pages_keeper_ask(int older) { extern void nova_request_ask(void *); nova_request_ask(older ? &ask_upd : &ask_copy); }
#endif
/* word-wrapped small text */
static int wrap(const char *s, int x, int y, int w, u32 c)
{
    char line[64]; int n = 0, lines = 0; s = tr(s);
    while (*s) {
        const char *e = s; while (*e && *e != ' ') e++;
        int wl = (int)(e - s); char t[64]; int k = 0; for (int i = 0; i < n; i++) t[k++] = line[i]; if (n) t[k++] = ' '; for (int i = 0; i < wl && k < 62; i++) t[k++] = s[i]; t[k] = 0;
        if (n && g_text_w(&F_SMALL, t) > w) { line[n] = 0; g_text(&F_SMALL, x, y + lines * 19, line, c); lines++; n = 0; continue; }
        for (int i = 0; i < k; i++) line[i] = t[i]; n = k; s = *e ? e + 1 : e;
    }
    if (n) { line[n] = 0; g_text(&F_SMALL, x, y + lines * 19, line, c); lines++; }
    return lines;
}
static int preview_look = -1;            /* look shown in the side panel; -1 = the active one */
static void curve_panel(const page *p, int sel, int x, int y, int w, int h)
{
    (void)p; (void)sel; (void)h; int lk = preview_look >= 0 ? preview_look : cfg.look;
    int gx = x + 16, gy = y + 46, gw = w - 32, gh = 150;
    const char *nm = lk ? look_get(lk)->name : (tone_active() ? "Custom tone" : "Camera default");
    g_text(&F_BOLD, x + 16, y + 12, nm, T.text);
    g_rrect(gx, gy, gw, gh, 8, RGB(20,20,24));
    for (int i = 1; i < 4; i++) { g_fill(gx + gw * i / 4, gy + 4, 1, gh - 8, T.line); g_fill(gx + 4, gy + gh * i / 4, gw - 8, 1, T.line); }
    /* x axis in stops: 10 stops below sensor clip across the width; y linear output */
    static int ys[240], yl[240]; int W = gw - 8, H = gh - 10;
    static u32 ckey; u32 key = 0x811c9dc5u ^ (u32)lk ^ ((u32)gx << 10) ^ ((u32)gy << 20);       /* the curve is recomputed only when something it depends on changed, not for every band of every frame */
    { const u8 *q = (const u8 *)&cfg; for (unsigned i = 0; i < sizeof cfg; i++) key = (key ^ q[i]) * 0x01000193u; key ^= (u32)tone_active() << 1; key |= 1; }
    if (key != ckey) { ckey = key;
    static const u16 P2[17] = {65535,62757,60097,57550,55109,52773,50535,48393,46341,44376,42495,40693,38968,37316,35734,34219,32768};   /* 2^(-k/16) * 65536 */
    for (int i = 0; i < W; i++) {
        u32 st = (u32)(10 * 256) * (u32)(W - 1 - i) / (u32)(W - 1), si = st >> 8, fr = st & 255, k = fr >> 4, f = fr & 15;
        u32 m = (P2[k] * (16 - f) + P2[k + 1] * f) >> 4;                 /* 2^(-frac) in 0.16 */
        u32 xin = (u32)(((unsigned long long)(16384u >> si) * m) >> 16);
        ys[i] = (gy + gh - 5) * 16 - look_curve_y(-1, (int)xin) * H / 1024; yl[i] = (gy + gh - 5) * 16 - look_curve_y(lk, (int)xin) * H / 1024;
    } }
    for (int pass = 0; pass < 2; pass++) { const int *v = pass ? yl : ys; u32 col = pass ? T.accent : T.dim; int th = pass ? 22 : 12;   /* half thickness in 1/16 px */
        for (int i = 0; i < W; i++) { int a = v[i > 0 ? i - 1 : 0], b2 = v[i], lo = a < b2 ? a : b2, hi = a < b2 ? b2 : a;
            for (int py = (lo - th) / 16 - 1; py <= (hi + th) / 16 + 1; py++) { int c16 = py * 16 + 8, d = c16 < lo ? lo - c16 : (c16 > hi ? c16 - hi : 0), cov = (th + 8 - d) * 255 / 16;
                if (cov <= 0) continue; if (cov > 255) cov = 255; g_plot(gx + 4 + i, py, (col & 0xffffff) | ((u32)cov << 24)); } } }
    g_text(&F_SMALL, gx, gy + gh + 4, "shadows", T.dim); g_text_r(&F_SMALL, gx + gw, gy + gh + 4, "highlights", T.dim);
    int yy = gy + gh + 30;
    if (lk) {
        const look *L = look_get(lk); char b[40]; b[0] = 0;
        yy += 19 * wrap(L->desc, x + 16, yy, w - 32, T.dim) + 8;
        g_text(&F_SMALL, x + 16, yy, L->group < N_LOOK_GROUPS ? look_groups[L->group] : "My looks", T.text);
        b[0] = 0; s_cat(b, "Mix "); fmt_int(b + 4, feat_look_strength(lk)); s_cat(b, "%"); g_text_r(&F_SMALL, x + w - 16, yy, b, T.text);
    } else wrap("The camera's own curve for the selected Photo Style.", x + 16, yy, w - 32, T.dim);
}
/* ---- browsers: looks and Live LUTs grouped by category; item.min carries the index ---- */
static item look_items[140 + MAX_USER_LOOKS]; static page look_pages[N_LOOK_GROUPS + 1]; static item look_index[N_LOOK_GROUPS + 2]; static page pg_look_browser;
static item lut_items[MAXLUT + 1]; static page lut_pages[N_LUT_GROUPS]; static item lut_index[N_LUT_GROUPS + 1]; static int n_lut_index;
#ifdef NOVA_G80
#define LOOK_NA(i) (looks[i].lut >= 0 && feat_film_lut_index((i) + 1, 0) == -2 ? FL_NA : 0)   /* 20 Dec: film LUT not in this card's pack */
#else
#define LOOK_NA(i) 0
#endif
static const char *inf_look_on(item *it) { return cfg.look == it->min ? "Active" : (it->flags & FL_NA) ? "Not on card" : ""; }
static const char *inf_lut_on(item *it) { return cfg.lut == it->min ? "Active" : ""; }
static void pick_look(item *it)
{
    if ((it->flags & FL_NA) && cfg.look != it->min) { menu_toast("Not on this card: use Tools > Keep NOVA for swap/format, or copy NOVALUTS.BIN", 3500); return; }   /* 20 Dec: card keeper mini pack */
    cfg.look = cfg.look == it->min ? 0 : it->min; feat_apply_look(); menu_toast(cfg.look ? look_get(cfg.look)->name : "Look off", 1200);
}
static void pick_lut(item *it) {
#ifdef NOVA_G80
    extern int menu_lut_vlog(int idx); if (it->min && cfg.lut != it->min && menu_lut_vlog(it->min - 1)) return;   /* V-Log table: its film */
#endif
    feat_lut_select(cfg.lut == it->min ? 0 : it->min); menu_toast(cfg.lut ? lut_name[cfg.lut - 1] : (it->min ? "Could not load LUT" : "LUT off"), 1200); }
static void look_side(const page *p, int sel, int x, int y, int w, int h) { preview_look = p->items[sel].min; curve_panel(p, sel, x, y, w, h); preview_look = -1; }
static const char *inf_cur_look(item *it) { (void)it; return cfg.look ? look_get(cfg.look)->name : "Off"; }
static const char *inf_cur_lut(item *it) { (void)it; return (cfg.lut > 0 && cfg.lut <= n_luts) ? lut_name[cfg.lut - 1] : (n_luts ? "Off" : "No NOVALUTS.BIN"); }
static page pg_lut_browser = {"Live LUT library", IC_LAYERS, lut_index, 1, 0};
static void look_off(item *it) { (void)it; cfg.look = 0; feat_apply_look(); menu_toast("Look off", 1000); }
static void lut_off(item *it) { (void)it; feat_lut_select(0); menu_toast("LUT off", 1000); }
static const char *inf_count(item *it) { static char b[12]; fmt_int(b, it->max); return b; }
static void browsers_init(void)
{
    int n = 0;
    look_index[0] = (item){"No look", IT_ACTION, 0, IC_RADIO_BUTTON_UNCHECKED, 0,0,0, 0,0,0,0, look_off, 0, "Camera curves and colour", 0};
    for (int g = 0; g < N_LOOK_GROUPS; g++) {
        int first = n;
        for (int i = 0; i < n_looks && n < 140; i++) if (looks[i].group == g)
            look_items[n++] = (item){looks[i].name, IT_ACTION, LOOK_NA(i), looks[i].mono ? IC_FILTER_B_AND_W : IC_FILTER_VINTAGE, 0,0,0, i + 1,0,0,0, pick_look, 0, looks[i].desc, inf_look_on};   /* NA: its LUT is not in this card's pack */
        look_pages[g] = (page){look_groups[g], IC_FILTER_VINTAGE, look_items + first, n - first, look_side};
        look_index[g + 1] = (item){look_groups[g], IT_SUB, 0, IC_FOLDER, 0,0,0, 0, n - first,0,0, 0, &look_pages[g], "Tone curve and colour response, set SET to switch on or off", inf_count};
    }
    { int first = n, k = N_LOOK_GROUPS + 1;
      for (int i = 0; i < n_user_looks; i++) { const look *L = look_get(n_looks + 1 + i); look_items[n++] = (item){L->name, IT_ACTION, 0, IC_STAR, 0,0,0, n_looks + 1 + i,0,0,0, pick_look, 0, L->desc, inf_look_on}; }
      if (n > first) { look_pages[N_LOOK_GROUPS] = (page){"My looks", IC_STAR, look_items + first, n - first, look_side}; look_index[k++] = (item){"My looks", IT_SUB, 0, IC_STAR, 0,0,0, 0, n - first,0,0, 0, &look_pages[N_LOOK_GROUPS], "LOOKnn.GXL files from the card (tools/mklook.py)", inf_count}; }
      pg_look_browser = (page){"Look library", IC_FILTER_VINTAGE, look_index, k, curve_panel}; }
    n = 0; n_lut_index = 0;
    lut_index[n_lut_index++] = (item){"No LUT", IT_ACTION, 0, IC_RADIO_BUTTON_UNCHECKED, 0,0,0, 0,0,0,0, lut_off, 0, "Switch the 3D LUT stage off", 0};
    for (int gi = 0; gi < N_LUT_GROUPS; gi++) {
        int g = gi == 0 ? LUT_GROUP_CARD : gi <= LUT_GROUP_CARD ? gi - 1 : gi;   /* b21 (D.24): card LUTs first, as "Custom" */
        int first = n;
        for (int i = 0; i < n_luts; i++) if (lut_group[i] == g) lut_items[n++] = (item){lut_name[i], IT_ACTION, 0, g == 1 ? IC_GRADIENT : IC_LAYERS, 0,0,0, i + 1,0,0,0, pick_lut, 0, "SET loads it into the camera's 9x9x9 colour table", inf_lut_on};
        if (n == first) continue;
        const char *gname = g == LUT_GROUP_CARD ? "Custom" : LUT_GROUP[g];     /* shown only when the card has LUTs (empty groups are skipped) */
        lut_pages[g] = (page){gname, IC_LAYERS, lut_items + first, n - first, 0};
        lut_index[n_lut_index++] = (item){gname, IT_SUB, 0, IC_FOLDER, 0,0,0, 0, n - first,0,0, 0, &lut_pages[g], "Applied live to the viewfinder, photos and video", inf_count};
    }
    pg_lut_browser.n = n_lut_index;
}
static item it_tone[] = {
 {"Contrast", IT_INT, 0, IC_CONTRAST, &cfg.t_contrast, 0,0, -50,50,5,0, look_changed, 0, "S-curve around middle grey", 0},
 {"Shadows", IT_INT, 0, IC_BRIGHTNESS_6, &cfg.t_shadows, 0,0, -50,50,5,0, look_changed, 0, "Open or deepen the dark tones", 0},
 {"Highlights", IT_INT, 0, IC_WB_SUNNY, &cfg.t_highlights, 0,0, -50,50,5,0, look_changed, 0, "Brighten or hold back the bright tones", 0},
 {"Midtones", IT_INT, 0, IC_EXPOSURE, &cfg.t_mid, 0,0, -50,50,5,0, look_changed, 0, "Overall brightness without moving black or white", 0},
 {"Black level", IT_INT, 0, IC_GRADIENT, &cfg.t_black, 0,0, 0,30,1,"%", look_changed, 0, "Raise the darkest output (matte look, video pedestal)", 0},
 {"White level", IT_INT, 0, IC_GRADIENT, &cfg.t_white, 0,0, 0,30,1,"%", look_changed, 0, "Lower the brightest output", 0},
};
static const page pg_tone = {"Tone tuner", IC_SHOW_CHART, it_tone, N(it_tone), curve_panel};
static const u32 BANDCOL[8] = { RGB(232,52,52), RGB(240,140,60), RGB(240,212,60), RGB(80,190,80), RGB(60,200,200), RGB(70,110,235), RGB(150,90,230), RGB(225,70,190) };
static void mixer_panel(const page *p, int sel, int x, int y, int w, int h)
{
    (void)p; (void)h; const int *ms = &cfg.cm_s0, *mh = &cfg.cm_h0;
    g_text(&F_BOLD, x + 16, y + 12, "Colour mixer", T.text);
    for (int i = 0; i < 8; i++) { int yy = y + 46 + i * 26, bw = (w - 60) * (100 + ms[i]) / 200; if (bw < 2) bw = 2;
        g_rrect(x + 16, yy + 3, 16, 16, 8, BANDCOL[i]); g_rrect(x + 42, yy + 7, w - 60, 8, 4, RGB(20,20,24)); g_rrect(x + 42, yy + 7, bw, 8, 4, (sel % 8) == i ? T.accent : BANDCOL[i]);
        g_fill(x + 42 + (w - 60) / 2, yy + 4, 1, 14, T.dim);
        if (mh[i]) { char b[8]; b[0] = 0; if (mh[i] > 0) s_cat(b, "+"); fmt_int(b + (mh[i] > 0), mh[i]); g_text_r(&F_SMALL, x + w - 6, yy - 1, b, T.dim); } }
    g_text(&F_SMALL, x + 16, y + 262, "bar = saturation, number = hue", T.dim);
}
#define MIX(i, f, lbl, help) {lbl, IT_INT, FL_EXP, IC_PALETTE, &cfg.f, 0,0, -100,100,5,"%", look_changed, 0, help, 0}
#define HUE(i, f, lbl) {lbl, IT_INT, FL_EXP, IC_TUNE, &cfg.f, 0,0, -24,24,1,0, look_changed, 0, "Rotates this colour band (units to be calibrated)", 0}
static void look_changed(item *it);
static item it_mixh[] = { HUE(0, cm_h0, "Reds"), HUE(1, cm_h1, "Oranges / skin"), HUE(2, cm_h2, "Yellows"), HUE(3, cm_h3, "Greens"), HUE(4, cm_h4, "Cyans"), HUE(5, cm_h5, "Blues"), HUE(6, cm_h6, "Violets"), HUE(7, cm_h7, "Magentas") };
static const page pg_mixh = {"Hue per colour", IC_TUNE, it_mixh, N(it_mixh), mixer_panel};
static item it_mix[] = { MIX(0, cm_s0, "Reds", "Saturation of this colour band only"), MIX(1, cm_s1, "Oranges / skin", "Skin tones live here"), MIX(2, cm_s2, "Yellows", 0), MIX(3, cm_s3, "Greens", "Foliage"), MIX(4, cm_s4, "Cyans", 0), MIX(5, cm_s5, "Blues", "Skies"), MIX(6, cm_s6, "Violets", 0), MIX(7, cm_s7, "Magentas", 0),
 {"Hue per colour", IT_SUB, FL_EXP, IC_TUNE, 0, 0,0, 0,0,0,0, 0, &pg_mixh, "Shift each band towards its neighbours", 0} };
static const page pg_mix = {"Colour mixer", IC_PALETTE, it_mix, N(it_mix), mixer_panel};
static void native_changed(item *it) { (void)it; feat_apply_native(); menu_toast(feat_status(), 2200); }
static void engine_changed(item *it) { (void)it; feat_apply_look(); }
static void variant_changed(item *it) { (void)it; int n = feat_film_nvar(cfg.look); if (cfg.film_var > n) cfg.film_var = n; feat_apply_look(); menu_toast(feat_status(), 1400); }
static const char *inf_variant(item *it)
{
    (void)it; static char b[40];
    if (!feat_film_is_lut(cfg.look)) return "No film variants";
    if (!feat_film_nvar(cfg.look)) return "Only one scan";
    b[0] = 0; s_cat(b, cfg.film_var ? feat_film_var_name(cfg.look, cfg.film_var) : "Canonical"); return b;
}
static void grain_changed(item *it) { (void)it; feat_grain_changed(); menu_toast(feat_status(), 1400); }
static const char *const GRAINS[] = {"Film default", "Off", "Low", "Standard", "High"};
#ifdef NOVA_G80
#define GRAIN_HELP "JPEG photos only (RAW untouched), through the camera's Rough Monochrome grain stage, in colour. Try single shots first: long bursts may drop it; Exif may say Rough Monochrome"
#else
#define GRAIN_HELP "JPEG photos only (RAW untouched), through the camera's Rough Monochrome grain stage; type Lumix replaces its output by NOVA's Lumix grain. Try single shots first: long bursts may drop it; Exif may say Rough Monochrome"
#endif
#ifndef NOVA_G80
static const char *const GTYPE[] = {"Lumix", "Rough"};      /* G9G */
#endif
static const char *const TEXT4[] = {"Off", "Low", "Standard", "High"};
#ifdef NOVA_G80
extern int va_lut, va_pb; void va_changed(void);
static const char *inf_va(item *it)                       /* 24 Dec: the LUT's name; the row's range follows the LUT list */
{
    it->max = n_luts; if (va_lut > n_luts) va_lut = 0;
    return va_lut > 0 ? lut_name[va_lut - 1] : "Off";
}
static void va_row_changed(item *it)
{
    (void)it; va_changed();
    menu_toast(va_lut > 0 ? "View Assist: shows when the menu closes" : "View Assist off", 1800);
}
#endif
static item it_looks[] = {
 {"Photo Styles", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},   /* b21 (D.26): the camera-menu styles at the top, clearly visible */
 {"Cinelike D / V in Photo Style", IT_TOGGLE, FL_EXP, IC_LOCK_OPEN, &cfg.cinelike, 0,0, 0,0,0,0, native_changed, 0, "The firmware's hidden styles 8 and 9 in the camera's own menu", 0},
 {"L.Monochrome D in Photo Style", IT_TOGGLE, FL_EXP, IC_FILTER_B_AND_W, &cfg.lmonod, 0,0, 0,0,0,0, look_changed, 0, "The camera's L.Monochrome gets Panasonic's L.Monochrome D curve; its name stays L.Monochrome", 0},
 {"Looks", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Look", IT_SUB, FL_EXP, IC_FILTER_VINTAGE, 0, 0,0, 0,0,0,0, 0, &pg_look_browser, "Film stocks (3D LUT films), cinema and camera looks", inf_cur_look},
 {"Live LUT", IT_SUB, FL_EXP, IC_LAYERS, 0, 0,0, 0,0,0,0, 0, &pg_lut_browser, "3D LUT in the camera's own colour stage: film stocks, false colour", inf_cur_lut},
#ifdef NOVA_G80
 {"View Assist", IT_INT, FL_EXP, IC_MONITOR, &va_lut, 0,0, 0,MAXLUT,1,0, va_row_changed, 0, "Monitor and LVF only: shows a second LUT on top of what you record (e.g. record V-Log with the Live LUT, view a V-Log to 709 LUT). Reduced to tone curves + saturation: hue changes of a look do not show. Not on HDMI, off while night mode is on and while this menu is open", inf_va},
 {"View Assist in playback", IT_TOGGLE, 0, IC_MONITOR, &va_pb, 0,0, 0,0,0,0, 0, 0, "Off: playback shows your clips as recorded. On: the View Assist LUT also colours playback, and a VIEW tag at the top left says so. Your files never change", 0},
#endif
 {"Strength", IT_INT, 0, IC_TUNE, &cfg.look_strength, 0,0, 0,100,10,"%", look_changed, 0, "Film: blends its 3D LUT toward neutral (0) / full film (100). Other looks: camera curve to look", 0},
 {"Film variant", IT_INT, 0, IC_LAYERS, &cfg.film_var, 0,0, 0,4,1,0, variant_changed, 0, "Other scans of the same stock in the film LUT collection", inf_variant},
 {"Film WB", IT_TOGGLE, 0, IC_WB_SUNNY, &film_wb_on, 0,0, 0,0,0,0, engine_changed, 0, "Apply each film's characteristic white balance shift (warmth / tint) before the LUT so Auto WB does not cancel it", 0},
 {"WB warmth", IT_INT, 0, IC_THERMOSTAT, &wb_shift_ab, 0,0, -12,12,1,0, engine_changed, 0, "Amber (+) or blue (-) white balance shift before the film LUT. Peek (DISP.) to tune live", 0},
 {"WB tint", IT_INT, 0, IC_TUNE, &wb_shift_gm, 0,0, -12,12,1,0, engine_changed, 0, "Green (+) or magenta (-) white balance shift before the film LUT", 0},
 {"Tone tuner", IT_SUB, FL_NEW, IC_SHOW_CHART, 0, 0,0, 0,0,0,0, 0, &pg_tone, "Contrast, shadows, highlights and levels on any style", 0},
 {"Colour mixer", IT_SUB, FL_NEW, IC_PALETTE, 0, 0,0, 0,0,0,0, 0, &pg_mix, "Saturation and hue for eight colour bands", 0},
 {"Grain and texture", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Grain (photos)", IT_CHOICE, FL_EXP, IC_TEXTURE, &cfg.grain, GRAINS, N(GRAINS), 0,0,0,0, grain_changed, 0, GRAIN_HELP, 0},
#ifndef NOVA_G80   /* port13 G80: Rough grain only (the G80 grain never passes the blend call Lumix grain replaces) */
 {"Grain type", IT_CHOICE, FL_EXP, IC_TEXTURE, &cfg.grain_type, GTYPE, N(GTYPE), 0,0,0,0, grain_changed, 0, "Lumix: Panasonic's Grain Effect computed by NOVA (fine, mid-tone grain, luma only), adds ~0.7-1.1 s per JPEG (estimate). Bursts and shots under 1.5 s apart get Rough instead. Not yet tried on the camera", 0},   /* G9G */
#endif
 {"Texture (video / live)", IT_CHOICE, FL_EXP, IC_SCIENCE, &cfg.texture, TEXT4, N(TEXT4), 0,0,0,0, engine_changed, 0, "Not film grain: less noise reduction, more detail, so the sensor's own noise shows (stronger at high ISO). Subtle on the LCD: judge it on the file", 0},
 {"Options", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Look colour", IT_TOGGLE, FL_EXP, IC_GRADIENT, &cfg.look_colour, 0,0, 0,0,0,0, look_changed, 0, "Also apply the look's colour response, not only its tone", 0},
 {"Apply instantly", IT_TOGGLE, FL_EXP, IC_BOLT, &cfg.live, 0,0, 0,0,0,0, look_changed, 0, "Write tone and saturation into every frame (image-engine hook)", 0},
};
static const char *const BR4K[] = {"Camera (100)", "125 Mbps", "150 Mbps", "200 Mbps"};
#ifdef NOVA_G80
extern const char *og_area_name[3];                       /* Image Area: Auto / Crop 1.11x (3:2 1.21x) / Full Sensor 2.3K (opengate.c) */
extern int og_area;
#ifdef NOVA_G80
extern int og_tag_off;
static const char *const OGTAG[] = { "On", "Off" };
static const char *const LTAG[] = { "Nova", "Native-like" }; extern int look_tag_style;   /* 21 Dec: live-view film / LUT tag (feat.c) */
#endif
#else
static const char *const GATE[] = {"Off", "4:3 24p"};
#endif   /* [video-fix 6] owner: one option only; 30p and 16:9 removed */
static void assist_changed2(item *it) { (void)it; feat_apply_assist(); }
static void video_changed(item *it) { (void)it; feat_apply_video(); menu_toast(feat_status(), 2000); }
#ifdef NOVA_G80
static const char *const GATE4[] = {"Off", "4:3", "3:2", "16:9 full width"};   /* 24 Dec (owner): 16:9 full width as a gate choice */
extern int k4_full, og_menu; int k4_poll(void); int k4_active(void);
static void og_menu_changed(item *it)
{
    int m = og_menu < 0 || og_menu > 3 ? 0 : og_menu;
    k4_full = m == 3; cfg.open_gate = m == 3 ? 0 : m;
    k4_poll();                                            /* 24 Dec: full width out first, its 25p rows would block open gate's stock check */
    feat_apply_video(); k4_poll();
    if (m == 3) menu_toast(k4_active() ? "16:9 full width on" : "16:9 full width: waits for Rec Quality 4K 24p or 25p MP4 (no 4K Photo, E-Stabilization off)", 2500);
    else menu_toast(feat_status(), 2000);
    (void)it;
}
#endif
#ifdef NOVA_G80
/* port13 G80: real bitrates. The quality records say 200/100/50M, but the rate-control record of each mode caps the frame
 * size (206249 / 103124 / 47999 B, the same at every frame rate): measured 12 Dec 2026 FHD 60p ALL-I 93 Mbps, FHD 30p ALL-I
 * 41..51 Mbps (all frames I). The other values are that cap x fps. */
static const char *const VQN[] = {"Camera menu", "FHD 60p ALL-I ~100M", "FHD 30p ALL-I ~50M", "FHD 24p ALL-I ~40M", "FHD 60p ~100M", "FHD 30p ~95M", "FHD 24p ~90M", "FHD 60p ~50M", "FHD 30p ~50M"};   /* long-GOP: measured on the G80, 12 Dec 2026 (detailed moving scene) */
#else
static const char *const VQN[] = {"Camera menu", "FHD 60p 200M ALL-I", "FHD 30p 200M ALL-I", "FHD 24p 200M ALL-I", "FHD 60p 100M", "FHD 30p 100M", "FHD 24p 100M", "FHD 60p 50M", "FHD 30p 50M"};   /* b28: HD 720 60p removed (AVCHD id) */
#endif
const char *vq_label(u32 id) { int vq_index_of(u32 id); int k = vq_index_of(id); return k > 0 && k < (int)N(VQN) ? VQN[k] : 0; }   /* S9 Rec Quality: the Hidden quality name (measured bitrate on G80) */
static const char *const C24[] = {"Off", "24.00p (crop)", "23.98p full width", "24.00p full width"};
static void sscan_changed(item *it) { (void)it; feat_apply_sscan(); menu_toast(feat_status(), 1800); }
#ifdef NOVA_G80
/* presets: 50 Hz mains (EU) lights flicker at 100 Hz, 60 Hz mains (US) at 120 Hz */
static const char *const SSPRE[] = {"Custom", "100 Hz", "50 Hz", "120 Hz", "60 Hz"};
static const int SSPRE_HZ[] = {0, 10000, 5000, 12000, 6000};
static int ss_preset;
static void ss_preset_sync(void) { ss_preset = 0; for (int i = 1; i < (int)N(SSPRE_HZ); i++) if (cfg.sscan_hz == SSPRE_HZ[i]) ss_preset = i; }
static void ss_preset_changed(item *it) { (void)it; if (ss_preset > 0) { cfg.sscan_hz = SSPRE_HZ[ss_preset]; if (cfg.sscan) feat_apply_sscan(); } }
static void sscan_hz_changed(item *it) { (void)it; ss_preset_sync(); if (cfg.sscan) feat_apply_sscan(); }
static const char *inf_sspre(item *it) { (void)it; ss_preset_sync(); return SSPRE[ss_preset]; }
extern int ss_flk; extern u32 sscan_flk_base(void);
static const char *const SSWHEEL[] = {"Off", "50 Hz mains", "60 Hz mains"};   /* owner 21 Dec: name the mains, not the 100 / 120 Hz flicker */
static void ss_wheel_changed(item *it)       /* on a flicker-safe step: the nearest of f/1..f/4 */
{
    (void)it; u32 f = sscan_flk_base(); if (!f) return;
    int n = (int)((f + (u32)cfg.sscan_hz / 2) / (u32)cfg.sscan_hz); if (n < 1) n = 1; if (n > 4) n = 4;
    extern int sh_ang; if (sh_ang) { if (cfg.sscan) feat_apply_sscan(); return; }   /* Angle: the flicker-safe angle */
    if (cfg.sscan_hz != (int)(f / n)) { cfg.sscan_hz = (int)(f / n); if (cfg.sscan) feat_apply_sscan(); }
}
/* 21 Dec 2026 (agreed with the owner): Shutter section. Shutter mode Camera / Angle / Synchro Scan (cfg.sscan + sh_ang);
 * rows that do nothing in the current mode are greyed (FL_NA, redrawn live in both menus) */
extern int sh_ang, sh_ai; extern u32 sh_a10_of(int i), sh_angle10(void); extern char *sh_fmt_angle(char *p, u32 a10);
static int sh_mode;
static const char *const SHMODE[] = {"Camera", "Angle", "Synchro Scan"};
static const char *const SHANG[] = {"45\xc2\xb0", "90\xc2\xb0", "172.8\xc2\xb0", "180\xc2\xb0", "270\xc2\xb0", "360\xc2\xb0"};
static void sh_rows(void);
static void sh_mode_changed(item *it)
{
    (void)it; sh_ang = sh_mode == 1; cfg.sscan = sh_mode != 0; feat_apply_sscan();
    sh_mode = !cfg.sscan ? 0 : sh_ang ? 1 : 2; sh_rows(); menu_toast(feat_status(), 1800);
}
static void sh_angle_changed(item *it) { (void)it; if (cfg.sscan && sh_ang) feat_apply_sscan(); }
static const char *inf_shang(item *it)       /* the set angle, and what flicker-safe makes of it: "180° (172.8°)" */
{
    (void)it; static char b[32]; char *p = sh_fmt_angle(b, sh_a10_of(sh_ai)); u32 a = sh_angle10();
    if (cfg.sscan && sh_ang && a != sh_a10_of(sh_ai)) { p = s_cat(p, " ("); p = sh_fmt_angle(p, a); s_cat(p, ")"); }
    return b;
}
#define SS_HELP "Creative Video S / M: shutter 1/frequency, so lights and screens do not band; the camera keeps showing its own Tv. " \
    "50 Hz mains (EU): 100 or 50 Hz. 60 Hz mains (US): 120 or 60 Hz. 1080 30p / 60p expose 1/60 at most: use 100 or 120 Hz there"
#else
static void sscan_hz_changed(item *it) { (void)it; if (cfg.sscan) feat_apply_sscan(); }
#define SS_HELP "Creative Video mode: shutter 1/frequency to remove banding from screens and lights; the camera keeps showing its Tv"
#endif
static const char *inf_sshz(item *it) { (void)it; static char b[20]; b[0] = 0; char *p = b + fmt_int(b, cfg.sscan_hz / 100); *p++ = '.'; *p++ = (char)('0' + cfg.sscan_hz / 10 % 10); *p++ = (char)('0' + cfg.sscan_hz % 10); *p = 0; s_cat(p, " Hz"); return b; }
extern int og_uv; void og_uv_changed(void);
#ifdef NOVA_G80
/* Frame rates (G80, 18 Dec 2026): the camera picks its system frequency once at boot (0x178b98 -> word0 of 0x1d9c51c,
 * read by the quality check 0x2e410c). With the saved initial-settings state (0x40426) not 0 and a PAL area, word0 = 1
 * and the camera's own Rec Quality list holds 25p/50p next to 30p/60p (verified: FHD 25/50/29.97p, 4K 25p files).
 * State 0 (regional rules off, the "region unlock") gives 30p/60p only. The camera saves the state at power-off; it
 * applies at the next start. Cost of state 1: the USB service interface (04da:2370) only appears with the
 * DISPLAY + AF/AE LOCK + RIGHT start (dial on P), so NOVA Webcam needs 30p / 60p. Round trip verified on the owner's G80.
 * Do not touch 0x40416: it is the generation token of the two settings copies (0x40000 / slot image 0x44800, chosen
 * at start-up by 0x2daa40), not a USB flag; writing it makes the camera load the other copy. */
#define FR_STATE (((u32)0x40u << 12) | 0x426u)      /* in two parts: kept out of the v1.2 address rewrite */
#define FR_AREA  (((u32)0x40u << 12) | 0x428u)
static int fr_sel, fr_init;
static int fr_pal_area(void)                         /* the areas G80 0xbf3f6 turns into 50 Hz (0x15 -> 0x109, 0x11d -> 0x100) */
{
    static const u16 A[] = { 0x102, 0x105, 0x107, 0x108, 0x109, 0x10a, 0x10b, 0x10e, 0x10f, 0x111, 0x112, 0x113, 0x114, 0x118,
                             0x11b, 0x120, 0x124, 0x128, 0x129, 0x12a, 0x12b, 0x12c, 0x12d, 0x12e };
    u32 a = p_peek16(FR_AREA); if (a == 0x15) a = 0x109;
    for (u32 i = 0; i < sizeof A / sizeof A[0]; i++) if (a == A[i]) return 1;
    return 0;
}
void fr_poll(void) { if (!menu_is_open() || !fr_init) { fr_sel = p_peek16(FR_STATE) != 0; fr_init = 1; } sh_rows(); }
static void fr_changed(item *it)
{
    (void)it;
    if (fr_sel && !fr_pal_area()) { fr_sel = 0; menu_toast(tr("25p / 50p: not offered for this camera's region"), 2200); return; }
    /* A plain store, not p_poke16: p_poke16 notes the old value in the warm-restart journal and the next NOVA start
     * writes it back, which undid every change (owner's G80, 18 Dec). The D-cache clean makes sure the power-off save
     * sees the new value. */
    *(volatile u16 *)FR_STATE = (u16)(fr_sel ? 1 : 0);
    dcache_clean((void *)(FR_STATE & ~0x3fu), 0x40);
    menu_toast(tr("Switch the camera off and on to apply"), 2400);
}
static const char *const FRN[] = {"30p / 60p", "+ 25p / 50p"};
#endif
#ifndef NOVA_G80
static void uv_changed(item *it) { (void)it; og_uv_changed(); }
#endif
static item it_video[] = {
 {"Remove 29:59 limit", IT_TOGGLE, FL_EXP, IC_TIMER, &cfg.rec_limit_off, 0,0, 0,0,0,0, limit_changed, 0, "Patches the limit check in RAM; reverts at power cycle", 0},
 {"Hidden quality", IT_CHOICE, FL_EXP, IC_MOVIE_FILTER, &cfg.vq, VQN, N(VQN), 0,0,0,0, video_changed, 0, "Hidden encoder modes (MP4). Records fine; clips play on a computer, not in the camera. Set back to Camera menu before power-off", 0},
 {"4K bitrate (experimental)", IT_CHOICE, FL_EXP, IC_SPEED, &cfg.br4k, BR4K, N(BR4K), 0,0,0,0, video_changed, 0, "4K modes incl. 4K 24p and open gate: encoder target raised; needs a V60+ card. Experimental: may stop or block recording (then set Camera, or pull the battery). Camera at every start", 0},
#ifdef NOVA_G80
 {"Open Gate", IT_CHOICE, FL_EXP, IC_ASPECT_RATIO, &og_menu, GATE4, N(GATE4), 0,0,0,0, og_menu_changed, 0, "16:9 full width (4K 24p or 25p MP4): the whole sensor width scaled to 3840x2160, about 11 % wider than the camera's 4K (not with 4K Photo or E-Stabilization). Taller 4K video. 4:3 3328x2496 at 24p (Crop or Full Sensor) and 25/30p (Full Sensor). 3:2 3504x2336 at 30p (Crop). Frame rate from Rec Quality 4K (MP4); the camera's Aspect Ratio setting is ignored. New clips also play back in camera", 0},
 {"Image Area", IT_CHOICE, FL_EXP, IC_ASPECT_RATIO, &og_area, og_area_name, 3, 0,0,0,0, video_changed, 0, "Crop: oversampled, 4K detail (4:3 1.11x at 24p, 3:2 1.21x at 30p; 3:2 is always Crop). Full Sensor 2.3K (4:3 only): the whole sensor, every 2nd pixel, a little more detail than FHD, upscaled to 4K. Auto: Crop where possible, else Full Sensor 2.3K. No effect while Open Gate is Off or 16:9", 0},
 {"Open gate tag", IT_CHOICE, 0, IC_ASPECT_RATIO, &og_tag_off, OGTAG, N(OGTAG), 0,0,0,0, 0, 0, "Live-view GATE tag, top left: aspect and 2.3K or crop factor. Paused: outlined tag, and the reason for 3 s in the middle", 0},
#else
 {"Open gate", IT_CHOICE, FL_EXP, IC_ASPECT_RATIO, &cfg.open_gate, GATE, N(GATE), 0,0,0,0, video_changed, 0, "Rec Quality 4K 24p + Aspect Ratio 4:3: 3328x2496 24p from the full sensor height (crop 1.11). Not with 4K Photo", 0},
#endif
#ifdef NOVA_G80
 {"4K 24p full width", IT_CHOICE, FL_EXP, IC_MOVIE_FILTER, &cfg.c24, C24, N(C24), 0,0,0,0, video_changed, 0, "Set Rec Quality 4K 24p first. 24.00p crop, or 23.98/24.00p full width (Aspect Ratio 16:9). Not with Open gate / Hidden quality", 0},
#else
 {"4K 24p", IT_CHOICE, FL_EXP, IC_MOVIE_FILTER, &cfg.c24, C24, N(C24), 0,0,0,0, video_changed, 0, "Set Rec Quality 4K 24p first. 24.00p crop, or 23.98/24.00p full width (Aspect Ratio 16:9). Not with Open gate / Hidden quality", 0},
#endif
#ifdef NOVA_G80
 {"Frame rates", IT_CHOICE, 0, IC_MOVIE_FILTER, &fr_sel, FRN, 2, 0,0,0,0, fr_changed, 0, "+ 25p / 50p adds the PAL modes to Rec Quality after a restart. Then the NOVA Installer needs the DISPLAY + AF/AE LOCK + RIGHT start (dial on P), and NOVA Webcam needs 30p / 60p", 0},
#endif
#ifndef NOVA_G80
 {"Ultraviolet", IT_TOGGLE, FL_EXP, IC_VIGNETTE, &og_uv, 0,0, 0,0,0,0, uv_changed, 0, "Full-sensor open gate only: swaps the sensor's colour phase for a purple dream look", 0},
#endif
#ifdef NOVA_G80
 {"Shutter", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Shutter mode", IT_CHOICE, FL_EXP, IC_SHUTTER_SPEED, &sh_mode, SHMODE, N(SHMODE), 0,0,0,0, sh_mode_changed, 0, "Camera: the camera's own shutter. Angle: NOVA holds a shutter angle in every frame rate (180\xc2\xb0 = open half the frame, the film look; MP4 only). Synchro Scan: an exact shutter frequency, for screens and LED walls. Creative Video S / M; the camera keeps showing its nearest standard speed", 0},
 {"Shutter angle", IT_CHOICE, FL_EXP, IC_SHUTTER_SPEED, &sh_ai, SHANG, N(SHANG), 0,0,0,0, sh_angle_changed, 0, "Angle mode. 180\xc2\xb0: shutter open half the frame (1/50 at 25p, 1/100 at 50p). 172.8\xc2\xb0: 1/50 at 24p. The rear wheel steps through the angles (locked while recording). With Flicker-safe on, the nearest flicker-free angle is used (shown in brackets)", inf_shang},
#else
 {"Synchro Scan", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Synchro Scan", IT_TOGGLE, FL_EXP, IC_SHUTTER_SPEED, &cfg.sscan, 0,0, 0,0,0,0, sscan_changed, 0, SS_HELP, 0},
#endif
#ifdef NOVA_G80
 {"Preset", IT_CHOICE, FL_EXP, IC_SHUTTER_SPEED, &ss_preset, SSPRE, N(SSPRE), 0,0,0,0, ss_preset_changed, 0, "One step to the usual frequencies. 50 Hz mains (EU): 100 Hz, or 50 Hz in 4K 24p / 25p. 60 Hz mains (US): 120 Hz, or 60 Hz. With Smooth ISO the shutter display stays at 1/frequency and the EC wheel sets the exposure", inf_sspre},
#endif
 {"Frequency", IT_INT, FL_EXP, IC_TUNE, &cfg.sscan_hz, 0,0, 2400,100000,10,0, sscan_hz_changed, 0, "0.1 Hz steps. Peek (DISP.) and turn the dial to tune it while watching the picture", inf_sshz},
#ifdef NOVA_G80
 {"Flicker-safe", IT_CHOICE, FL_EXP, IC_SHUTTER_SPEED, &ss_flk, SSWHEEL, N(SSWHEEL), 0,0,0,0, ss_wheel_changed, 0, "Your mains: lights flicker at twice it. Angle: the nearest flicker-free angle. Synchro Scan: Off = the rear wheel stays at 1/frequency; 50 / 60 Hz mains = the rear wheel steps through shutter speeds that never flicker: 50 Hz 1/100, 1/50, 1/33, 1/25; 60 Hz 1/120, 1/60, 1/40, 1/30. 50 Hz: Europe, most of Asia, Africa, Australia, most of South America, east Japan. 60 Hz: North America, Brazil, Korea, Taiwan, Philippines, west Japan. An EC wheel set to Rear moves to the front wheel", 0},
#endif
 {"Audio", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Auto level control off", IT_TOGGLE, FL_EXP, IC_MIC, &cfg.alc_off, 0,0, 0,0,0,0, assist_changed2, 0, "Fixed microphone gain: no pumping, but watch for clipping", 0},
};
#ifdef NOVA_G80
static void sh_rows(void)                    /* grey what the Shutter mode does not use; also keeps the mode row true */
{
    sh_mode = !cfg.sscan ? 0 : sh_ang ? 1 : 2;
    for (int i = 0; i < (int)N(it_video); i++) { item *it = &it_video[i]; int na = -1;
        if (it->val == &sh_ai) na = sh_mode != 1; else if (it->val == &ss_preset || it->val == &cfg.sscan_hz) na = sh_mode != 2; else if (it->val == &ss_flk) na = sh_mode == 0;
        if (na >= 0) it->flags = (u8)(na ? it->flags | FL_NA : it->flags & ~FL_NA); }
}
#endif
static const char *const GUIDES[] = {"Off", "2.39:1", "2:1", "1.85:1", "16:9", "4:3", "1:1", "4:5", "9:16"
#ifdef NOVA_G80
    , "16:9 + 9:16"
#endif
};
#ifdef NOVA_G80
static const char *const DIM[] = {"Off", "20%", "40%", "60%", "80%"};   /* 19 Dec: Black dropped on the G80, NOVA readouts flicker on it */
#else
static const char *const DIM[] = {"Off", "20%", "40%", "60%", "80%", "Black"};
#endif
#ifdef NOVA_G80
static const char *const GCOL[] = {"White", "Amber", "Red", "Green", "Blue", "Grey"};
#endif
static const char *const SAFE[] = {"Off", "90% (action)", "80% (title)"};
static item it_over[] = {
 {"Frame guide", IT_CHOICE, 0, IC_CROP_FREE, &cfg.guides, GUIDES, N(GUIDES), 0,0,0,0, 0, 0, "Cinema and social-format frame lines over live view", 0},
#ifdef NOVA_G80
 {"Guide colour", IT_CHOICE, 0, IC_PALETTE, &cfg.guide_color, GCOL, N(GCOL), 0,0,0,0, 0, 0, "Colour of the frame guide and safe-area lines", 0},
#endif
 {"Outside the frame", IT_CHOICE, 0, IC_VIGNETTE, &cfg.guide_dim, DIM, N(DIM), 0,0,0,0, 0, 0, 
#ifdef NOVA_G80
  "Darkens the area the frame guide crops away, under the camera's icons"
#else
  "Darkens the area the frame guide crops away. Tiles that would cover camera info leave a gap there"
#endif
  , 0},
 {"Safe area", IT_CHOICE, 0, IC_CROP_FREE, &cfg.safe, SAFE, N(SAFE), 0,0,0,0, 0, 0, "Broadcast safe-area frame. With a frame guide on, it sits inside that frame (16:9 + 9:16: inside the 16:9). Thirds and centre mark: use the camera's Guide Line / Center Marker", 0},
};
static void ecm_changed(item *it) { (void)it; feat_apply_ecm(); menu_toast(feat_status(), 1600); }
#ifdef NOVA_G80
extern int sg_menu_on;
static const char *const SGMODE[] = {"Off", "Auto", "Manual"};
static const char *const SGGLIDE[] = {"0.25 s", "0.5 s", "1 s", "2 s", "4 s", "8 s"};
int sg_glide = 2;                                            /* NOVA.CFG smooth_glide */
static const char *const SGASPD[] = {"Slow", "Normal", "Fast", "Very fast"};
int sg_aspeed = 0;                                           /* NOVA.CFG smooth_aspeed */
extern int sg_ec_rev;
static const char *const SGDIR[] = {"Normal", "Reversed"};
extern int sg_ec_wheel;
static const char *const SGWHEEL[] = {"Off", "Rear", "Front"};
static const char *const SGECR[] = {"1 EV", "2 EV", "3 EV", "4 EV", "5 EV"};
int sg_ecrange = 2;                                          /* NOVA.CFG smooth_ecmax */
#endif
static item it_expo[] = {
 {"Exposure comp. in M", IT_TOGGLE, FL_EXP, IC_EXPOSURE, &cfg.ecm, 0,0, 0,0,0,0, ecm_changed, 0, "Lets the camera's own exposure compensation work in M (useful with Auto ISO)", 0},
#ifdef NOVA_G80
 {"Smooth ISO (Creative Video M)", IT_CHOICE, FL_EXP, IC_EXPOSURE, &sg_menu_on, SGMODE, N(SGMODE), 0,0,0,0, 0, 0, "Auto: NOVA moves the gain in tiny steps to hold the exposure (ISO 200 up to ISO Auto max. (video), at most 6400); the NOVA readout shows the real ISO, the camera's ISO stays your setting. Manual: your ISO plus exposure compensation, every click a smooth transition instead of a jump. Exposure comp. in M sets the EC. EC wheel sets the EC (1/3 EV a click); with Synchro Scan on the shutter display stays at 1/hz", 0},
 {"EC wheel", IT_CHOICE, FL_EXP, IC_TUNE, &sg_ec_wheel, SGWHEEL, N(SGWHEEL), 0,0,0,0, 0, 0, "Which wheel is exposure compensation (1/3 EV a click) while Smooth ISO runs. Rear: the shutter stays where it is. Front: the aperture stays (use the lens ring, or set Off to change it). Also with Synchro Scan on. Without Smooth ISO the wheels work as normal", 0},
 {"EC wheel direction", IT_CHOICE, FL_EXP, IC_TUNE, &sg_ec_rev, SGDIR, N(SGDIR), 0,0,0,0, 0, 0, "Normal: turning right darkens, like a faster shutter or a smaller aperture. Reversed: turning right brightens", 0},
 {"EC wheel range", IT_CHOICE, FL_EXP, IC_TUNE, &sg_ecrange, SGECR, N(SGECR), 0,0,0,0, 0, 0, "How far the EC wheel goes either way", 0},
 {"Auto transition speed", IT_CHOICE, FL_EXP, IC_TUNE, &sg_aspeed, SGASPD, N(SGASPD), 0,0,0,0, 0, 0, "Smooth ISO Auto: how fast the ISO follows a change of light. Slow is the gentlest; Very fast follows about 2 EV a second (30p) and may show the change more", 0},
 {"Manual transition time", IT_CHOICE, FL_EXP, IC_TUNE, &sg_glide, SGGLIDE, N(SGGLIDE), 0,0,0,0, 0, 0, "Smooth ISO Manual: how long one exposure change takes (soft start and stop, like AE transition speed on cine cameras). Clicks during a transition join the same curve", 0},
#endif
 G9P_EXPO_ITEMS,   /* G9P */
};
#ifdef NOVA_G80
extern int af_vs; void af_vs_apply(void);
static const char *const AFVS[] = {"Slowest", "Slow", "Stock", "Fast", "Faster", "Fastest"};
static void afvs_changed(item *it) { (void)it; af_vs_apply(); }
extern int rack_time, rack_ease;
static const char *const RKT[] = {"0.5 s", "1 s", "2 s", "3 s", "5 s"};
static const char *const RKE[] = {"Smooth", "Linear"};
#endif
static item it_focus[] = {
#ifdef NOVA_G80
 {"AF speed (video)", IT_CHOICE, FL_EXP, IC_CENTER_FOCUS_STRONG, &af_vs, AFVS, N(AFVS), 0,0,0,0, afvs_changed, 0, "How fast continuous AF moves the focus while recording video. Slowest: quarter speed, Slow: half speed, for gentler focus pulls (small corrections stay at the lens's slowest step). Fast 1.5x, Faster 2x, Fastest 3x. Stock: the camera's own speed", 0},
 {"Rack focus time", IT_CHOICE, FL_EXP, IC_CENTER_FOCUS_STRONG, &rack_time, RKT, N(RKT), 0,0,0,0, 0, 0, "Rack focus (a NOVA Fn function, Interface > NOVA Fn; lens on MF): hold the button about 1 s to set point A, again for B; a short press pulls the focus to the other point in this time. On a touch Fn: double tap sets a point, a tap pulls", 0},
 {"Rack focus movement", IT_CHOICE, FL_EXP, IC_CENTER_FOCUS_STRONG, &rack_ease, RKE, N(RKE), 0,0,0,0, 0, 0, "Smooth: starts and ends gently, like a focus puller. Linear: the same speed all the way", 0},
#endif
 G9P_FOCUS_ITEMS,   /* G9P */
};
static void camui_changed(item *it) { (void)it; feat_apply_camui(); menu_toast(feat_status(), 2000); }
static const char *const CAMACC[] = {"Stock", "S9 colours", "+ flat images", "+ black background", "+ typeface", "Full S9 (rows)"};
static const char *const THEMES[] = {"Lumix yellow", "Leica red", "Teal", "Mono"};
static const char *const COMBO[] = {"Hold MENU", "Hold DISP.", "Hold Fn1"};
static const char *const SPLASH[] = {"Off", "LED", "Screen", "LED + Screen"};   /* phase 3: cfg.splash */
static const char *const MSTYLE[] = {"NOVA", "Lumix S9"};               /* S9: */
static void s9_style_changed(item *it) { (void)it; menu_close(); menu_open(); }   /* S9: reopen in the chosen style */
static const char *const ONOFF2[] = {"OFF", "ON"};                      /* S9: */
static const char *const S9BAR[] = {"Yellow (S9)", "Amber"};            /* S9 (build 3) */
static const char *lang_choices[NOVA_LANG_MAX + 1];
static void lang_changed(item *it) { (void)it; i18n_tick(); pages_lang_names(); }
void pages_lang_names(void) { for (int i = 0; i <= NOVA_LANG_MAX && i < i18n_nlangs(); i++) lang_choices[i] = i18n_lang_name(i); }   /* native names the current fonts can draw */
static item it_disp[] = {
 {"Language", IT_CHOICE, 0, IC_APPS, &cfg.lang, lang_choices, NOVA_LANG_MAX + 1, 0,0,0,0, lang_changed, 0, "Auto follows the camera's language. Translations come from NOVALANG.BIN on the card; without it NOVA stays in English", 0},
#ifndef NOVA_NO_S9                                                          /* S9: */
 {"Menu style", IT_CHOICE, 0, IC_APPS, &s9_enabled, MSTYLE, N(MSTYLE), 0,0,0,0, s9_style_changed, 0, "Lumix S9: a short MENU press opens one S9-style menu for camera settings and NOVA; holding MENU still opens this NOVA menu", 0},   /* S9: */
 {"S9 menu guide line", IT_CHOICE, 0, IC_INFO, &s9_guide, ONOFF2, N(ONOFF2), 0,0,0,0, 0, 0, "Soft keys at the bottom of the S9 menu (off = exact S9 row pitch)", 0},   /* S9: */
 {"S9 selection colour", IT_CHOICE, 0, IC_PALETTE, &s9_bar, S9BAR, N(S9BAR), 0,0,0,0, 0, 0, "Yellow as in the S9 manual art (default) or the amber of the real S9 screen", 0},   /* S9 (build 3) */
#endif
 {"Accent colour", IT_CHOICE, 0, IC_PALETTE, &cfg.theme, THEMES, N(THEMES), 0,0,0,0, theme_changed, 0, 0, 0},
 {"Open NOVA with", IT_CHOICE, 0, IC_SETTINGS, &cfg.open_combo, COMBO, N(COMBO), 0,0,0,0, 0, 0, "A short press keeps its normal camera function", 0},
 {"Status chip in live view", IT_TOGGLE, 0, IC_VISIBILITY, &cfg.hud, 0,0, 0,0,0,0, 0, 0, "Shows the active look while shooting", 0},
#ifdef NOVA_G80
 {"HUD style", IT_CHOICE, 0, IC_VISIBILITY, &look_tag_style, LTAG, 2, 0,0,0,0, 0, 0, "Nova: NOVA's pills and tags. Native-like: one column of white LOOK / LUT / GATE / SYNC tags at the left, like the camera's ISO tag", 0},
#endif
 {"Start-up indicator", IT_CHOICE, 0, IC_AUTO_AWESOME, &cfg.splash, SPLASH, N(SPLASH), 0,0,0,0, 0, 0, "Shows that NOVA is starting and when it is ready, then disappears by itself: a chip on the screen and / or the camera's lamp", 0},
 {"Touch control", IT_TOGGLE, 0, IC_TOUCH_APP, &menu_touch_on, 0,0, 0,0,0,0, 0, 0, "On by default: tap any row, drag to scroll, swipe from the left edge to go back. Off: NOVA's menus ignore taps (the panel still never reaches the camera while a menu is open)", 0},
 G9P_DISP_ITEMS,   /* G9P */
 {"Camera UI", IT_HEADER, 0, -1, 0,0,0,0,0,0,0,0,0,0,0},
 {"Camera menu theme", IT_CHOICE, FL_EXP, IC_PALETTE, &cfg.cam_accent, CAMACC, N(CAMACC), 0,0,0,0, camui_changed, 0, "Restyles the camera's own menus like recent Lumix bodies; each level adds one part", 0},
 {"Red frame while recording", IT_TOGGLE, FL_EXP, IC_VIDEOCAM, &cfg.rec_frame2, 0,0, 0,0,0,0, 0, 0, "As on recent Lumix bodies", 0},
};
extern int ucam_hud_on, ucam_ui_on;   /* usbcam.c: NOVA.CFG webcam_hud; 1 while a stream runs (refreshed by ucam_poll) */
static void act_webcam(item *it)       /* plain On/Off: On starts the basic stream (the PC app starts 1080p itself), Off stops any */
{
    int want = *it->val;
    if (want != feat_webcam_running()) feat_webcam_toggle();
    *it->val = feat_webcam_running();
    if (want && !*it->val) menu_toast(feat_status(), 2200);   /* only a refusal is reported */
}
static item it_tools[] = {
#if defined(NOVA_TEST) && !defined(NOVA_G80)   /* GX80 test builds only: see fw.c p_screenshot */
 {"Screenshot", IT_ACTION, FL_EXP, IC_SCREENSHOT_MONITOR, 0, 0,0, 0,0,0,0, act_shot, 0, "Save the screen overlay to the card as a BMP", 0},
#endif
 {"NOVA settings", IT_INFO, FL_LIVE, IC_SAVE, 0, 0,0, 0,0,0,0, 0, 0, "Saved automatically to NOVA.CFG on the card (shortly after a change, once the menu is closed) and read at start-up", inf_cfg},
 {"Reset NOVA settings", IT_ACTION, FL_DANGER, IC_RESTART_ALT, 0, 0,0, 0,0,0,0, act_reset, 0, "Every NOVA setting back to its default and switched off; deletes NOVA.CFG", 0},
#ifdef NOVA_G80
 {"NOVA on this card", IT_ACTION, KC_NEW | FL_DANGER, IC_SD_CARD, 0, 0,0, 0,0,0,0, act_kcard, 0, "Missing: copies NOVA, its loader, settings and the film and LUT that are on to this card. Older: replaces it with this NOVA, the card keeps its settings and films. A newer NOVA on the card is never touched", inf_kcard},
 {"Keep NOVA for swap/format", IT_ACTION, FL_NEW | FL_DANGER, IC_SD_CARD, 0, 0,0, 0,0,0,0, act_prep, 0, "Does not format. Keeps NOVA's films, languages and themes and your LUTs, looks and camera settings files in memory; after a swap or format they come back", inf_prep},
#endif
 {"USB webcam", IT_TOGGLE, FL_EXP, IC_USB, &ucam_ui_on, 0,0, 0,0,0,0, act_webcam, 0, "Streams the camera picture over USB to the GX80 Webcam app on the PC", 0},
 {"Webcam: camera HUD (experimental)", IT_TOGGLE, FL_EXP, IC_USB, &ucam_hud_on, 0,0, 0,0,0,0, 0, 0, "Adds the camera's HDMI on-screen info to the webcam picture. Experimental: may stop the stream after some seconds. Without HUD is the stable mode", 0},
 G9P_TOOLS_ITEMS,   /* G9P */
};
static const char *inf_shots(item *it) { (void)it; static char b[16]; fmt_int(b, (int)p_peek32(0x41e04)); return b; }
#ifdef NOVA_G80
static const char *inf_fw(item *it) { (void)it; return "G80 port + loader v6"; }
#else
static const char *inf_fw(item *it) { (void)it; return "1.2 + loader v6"; }
#endif
#ifdef NOVA_G80
u32 p_nova_ver(void);                                /* fw.c: NOVA_G80_VER from nova_ver.h, (major << 16) | (minor << 8) | patch */
static const char *inf_ver(item *it)                 /* 23 Dec 2026: the installed release, e.g. "1.0.12-g80 beta" */
{
    (void)it; static char b[24]; u32 v = p_nova_ver(); char *e = b; b[0] = 0;
    e += fmt_int(e, (int)(v >> 16)); e = s_cat(e, "."); e += fmt_int(e, (int)(v >> 8 & 0xff)); e = s_cat(e, ".");
    e += fmt_int(e, (int)(v & 0xff)); s_cat(e, "-g80 beta"); return b;
}
#else
static const char *inf_ver(item *it) { (void)it; return NOVA_VERSION; }
#endif
static item it_about[] = {
 {"NOVA", IT_INFO, 0, IC_AUTO_AWESOME, 0, 0,0, 0,0,0,0, 0, 0, "Runs from the SD card, in RAM only. Battery out = gone.", inf_ver},
 {"Firmware", IT_INFO, 0, IC_MEMORY, 0, 0,0, 0,0,0,0, 0, 0, 0, inf_fw},
 {"Shutter count", IT_INFO, 0, IC_PHOTO_CAMERA, 0, 0,0, 0,0,0,0, 0, 0, "Releases counted by the camera since it was made", inf_shots},
};
static const page pg_looks = {"Looks", IC_PALETTE, it_looks, N(it_looks), curve_panel};
static const page pg_video = {"Video", IC_VIDEOCAM, it_video, N(it_video), 0};
static const page pg_expo = {"Exposure", IC_EXPOSURE, it_expo, N(it_expo), 0};
static const page pg_focus = {"Focus", IC_CENTER_FOCUS_STRONG, it_focus, N(it_focus), 0};
static const page pg_over = {"Overlays", IC_GRID_ON, it_over, N(it_over), 0};
static const page pg_disp = {"Interface", IC_MONITOR, it_disp, N(it_disp), 0};
static const page pg_tools = {"Tools", IC_BUILD, it_tools, N(it_tools), 0};
static const page pg_about = {"About", IC_INFO, it_about, N(it_about), 0};
static const page *const TABS[] = {&pg_looks, &pg_video, &pg_expo, &pg_focus, &pg_over, &pg_disp, &pg_tools, &pg_about};
static void theme_changed(item *it)
{
    (void)it;
    static const u32 acc[] = { RGB(255,196,0), RGB(226,36,44), RGB(40,200,190), RGB(236,236,240) };
    static const u32 acct[] = { RGB(20,16,0), RGB(255,255,255), RGB(0,24,22), RGB(16,16,18) };
    T.accent = acc[cfg.theme]; T.accent_text = acct[cfg.theme];
    T.bg = (T.bg & 0xffffff) | ((u32)(cfg.opacity * 255 / 100) << 24);
}
void pages_luts_changed(void) { browsers_init(); }   /* b21: card LUTs rescanned (feat.c) */
void pages_init(void)
{
    pages_lang_names();
    browsers_init();
    theme_changed(0);
    menu_init(TABS, N(TABS));
    s9_init();                                                              /* S9: */
}
