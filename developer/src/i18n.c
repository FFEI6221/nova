/* i18n.c -- NOVA's languages (phase 4).
 *
 * Strings: NOVA keeps its English text in the code (the fallback: no file = English). The id of a string is the 32-bit
 * FNV-1a hash of its English UTF-8 bytes (gen/mkstrings.py computes the same). tr(english) hashes the text it is about to
 * draw and looks the id up in the current language's table; gfx.c and s9menu.c call it in every text primitive, so item
 * tables, choices, titles, toasts and help lines need no changes. A string that is not in the table (numbers, film names,
 * file names, a text changed since it was translated) is drawn as it is.
 * Card file a:\NOVALANG.BIN (gen/mklang.py from lang/<code>.txt): a directory and one block per language; only the block of
 * the current language is read, into the free RAM between NOVA's image and 0x90f800 (no fixed buffer: the payload build
 * has ~48 KiB more there than NOVA.BIN). A block = the sorted id table + UTF-8 texts + glyph packs for the letters the
 * language needs that the built-in fonts do not have (Cyrillic, Greek), one pack per text font (FONTS[] order).
 * Language: cfg.lang 0 = follow the camera (its language byte 0x3c64e70, mapped in CAM[]), else LANGS[cfg.lang]. */
#include "i18n.h"
#include "feat.h"
#include "gfx.h"
#include "natmenu.h"
typedef struct { const char *code, *name, *ename; } lang_t;
/* fixed list: cfg.lang indexes it (stable in NOVA.CFG whatever the card file holds); 0 = Auto */
static const lang_t LANGS[] = { {"", "Auto (camera)", "Auto (camera)"}, {"en", "English", "English"}, {"it", "Italiano", "Italian"}, {"de", "Deutsch", "German"},
    {"fr", "Fran\xc3\xa7" "ais", "French"}, {"es", "Espa\xc3\xb1ol", "Spanish"}, {"pt", "Portugu\xc3\xaas", "Portuguese"}, {"nl", "Nederlands", "Dutch"},
    {"sv", "Svenska", "Swedish"}, {"da", "Dansk", "Danish"}, {"nb", "Norsk", "Norwegian"}, {"fi", "Suomi", "Finnish"}, {"pl", "Polski", "Polish"},
    {"cs", "\xc4\x8c" "e\xc5\xa1tina", "Czech"}, {"hu", "Magyar", "Hungarian"}, {"ro", "Rom\xc3\xa2n\xc4\x83", "Romanian"}, {"tr", "T\xc3\xbcrk\xc3\xa7" "e", "Turkish"},
    {"ru", "\xd0\xa0\xd1\x83\xd1\x81\xd1\x81\xd0\xba\xd0\xb8\xd0\xb9", "Russian"}, {"uk", "\xd0\xa3\xd0\xba\xd1\x80\xd0\xb0\xd1\x97\xd0\xbd\xd1\x81\xd1\x8c\xd0\xba\xd0\xb0", "Ukrainian"},
    {"el", "\xce\x95\xce\xbb\xce\xbb\xce\xb7\xce\xbd\xce\xb9\xce\xba\xce\xac", "Greek"}
#ifdef NOVA_G80
    /* 22 Dec: only through Auto (past NOVA_LANG_MAX: the Language row never offers them by hand). Japanese, Chinese and
     * Korean only while the camera's own font for it is loaded (natfont.c draws with it); Vietnamese is in the main font */
    , {"ja", "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e", "Japanese"}, {"zhs", "\xe7\xae\x80\xe4\xbd\x93\xe4\xb8\xad\xe6\x96\x87", "Chinese (Simplified)"}, {"zht", "\xe7\xb9\x81\xe9\xab\x94\xe4\xb8\xad\xe6\x96\x87", "Chinese (Traditional)"},
    {"ko", "\xed\x95\x9c\xea\xb5\xad\xec\x96\xb4", "Korean"}, {"vi", "Ti\xe1\xba\xbfng Vi\xe1\xbb\x87t", "Vietnamese"}
#define LANG_JA 20                                     /* + 1 zhs, 2 zht, 3 ko, 4 vi */
#endif
    };
#define NL (int)(sizeof LANGS / sizeof LANGS[0])
/* camera language index (Setup > Language, 28 values; read from the firmware's string tables, see README) -> LANGS[] */
static const signed char CAM[28] = { 1, 1, 3, 4, 5, 2, 1, 1, 17, 12, 13, 14, 7, 1, 1, 16, 6, 6, 1, 1, 4, 11, 9, 8, 19, 1, 1, 15 };
/* 0 ja 1 en 2 de 3 fr 4 es 5 it 6/7 zh 8 ru 9 pl 10 cs 11 hu 12 nl 13 th 14 ko 15 tr 16 pt 17 pt-BR 18 ar 19 fa 20 fr-CA 21 fi
 * 22 da 23 sv 24 el 25 vi 26 hi 27 ro; no firmware language for Norwegian and Ukrainian (choose them by hand) */
static u32 fnv(const char *s) { u32 h = 0x811c9dc5u; while (*s) h = (h ^ (u8)*s++) * 0x01000193u; return h; }
typedef struct { u32 id, off; } ent_t;
typedef struct { u32 n, blob; const u16 *cp; const glyph *g; const u8 *data; } pack_t;
static const ent_t *ents; static u32 nents; static const char *pool; static pack_t packs[I18N_NFONTS];
static int loaded = 1;                                  /* LANGS index of what is in RAM: 1 = English (nothing loaded) */
static int want_last = -1; static u32 gen_no = 1;
volatile u32 i18n_stats[6];                             /* loads, load failures (no file / no block / too big), strings, arena bytes, block bytes, lookups */
int i18n_lang(void) { return loaded; }
u32 i18n_generation(void) { return gen_no; }
const char *tr(const char *en)
{
    if (!nents || !en || !*en) return en;
    u32 h = fnv(en), lo = 0, hi = nents;
    while (lo < hi) { u32 m = (lo + hi) >> 1; u32 v = ents[m].id; if (v == h) return pool + ents[m].off; if (v < h) lo = m + 1; else hi = m; }
    return en;
}
/* glyph packs: FONTS[i] is the font whose letters pack i extends (identified by its glyph table: the F_SMALL-style aliases share it) */
extern const font F_XS, F_SM, F_MD, F_MDB, F_LG, F_ROW, F_XL, F_S9L;
static const glyph *font_key(int i) { static const font *const F[I18N_NFONTS] = { &F_XS, &F_SM, &F_MD, &F_MDB, &F_LG, &F_ROW, &F_XL, &F_S9L }; return F[i]->g; }
const glyph *i18n_glyph(const font *f, unsigned cp, const u8 **blob)
{
    if (cp < 0x100) return 0;
    if (f->g == F_XL.g && !packs[6].n) f = &F_LG;                     /* b25: no F_XL pack (mklang): the F_LG letter instead */
    if (f->g == F_MDB.g && !packs[3].n) f = &F_MD;                    /* rc1: no F_MDB pack (mklang): the F_MD letter (same 20 px) */
    for (int i = 0; i < I18N_NFONTS; i++) {
        const pack_t *p = &packs[i]; if (!p->n || font_key(i) != f->g) continue;
        u32 lo = 0, hi = p->n;
        while (lo < hi) { u32 m = (lo + hi) >> 1; if (p->cp[m] == cp) { *blob = p->data; return &p->g[m]; } if (p->cp[m] < cp) lo = m + 1; else hi = m; }
        return 0;
    }
    return 0;
}
/* ---- loading ---- */
static const char LANG_PATH[] = "a:\\NOVALANG.BIN";
#if defined(__arm__) && defined(NOVA_G80)
/* port13 G80 (21 Dec 2026): NOVA's image runs to ~0x917c00, past GX80's 0x90a800 arena end, so there was no arena and no
 * language ever loaded. The block goes into the 0xFF tail of the postboot1 window instead: the G80 1.6 image ends at
 * 0xcec398, the window at 0xd20000 (postboot2), ~207 KiB (ru, the largest block, is 74 KB). 0xFF in the file image and in
 * two live service-mode captures (G80 1.6, G85 1.61); normal use: KP probe (fw.c). Used only while every word NOVA did not
 * write itself is still 0xFFFFFFFF, else English. The last 8 bytes say how much NOVA wrote ('NLAR', size): a warm restart
 * (postboot1 not reloaded) finds its own block there. Addresses as shifts: mkg80 leaves them alone. */
#define G80_LANG_LO  (0xcec4u << 8)
#define G80_LANG_HI  (0xd1u << 16)                     /* 22 Dec: 0xd10000.. is g80_payload.ld .g80hi (ovl.c sprites) */
/* 22 Dec camera-font builds kept a glyph cache at the top (0xd04000 or 0xd00000, tag 'NFC1') with the arena below it (tag
 * at 0xd03ff8 / 0xcffff8). The cache lives in NOVA's .bss now; on a warm restart from one of them the arena is wiped. */
#define G80_LANG_OLD1 ((0xd040u << 8) - 8)
#define G80_LANG_OLD2 ((0xd0u << 16) - 8)
#define G80_LANG_TAG 0x52414c4eu                       /* "NLAR" */
static u8 *arena(u32 *len)
{
    volatile u32 *t = (volatile u32 *)(G80_LANG_HI - 8);
#ifdef G80_LANG_OLD1
    if (*(volatile u32 *)G80_LANG_OLD1 == G80_LANG_TAG || *(volatile u32 *)G80_LANG_OLD2 == G80_LANG_TAG ||
        *(volatile u32 *)(G80_LANG_OLD1 + 8) == 0x3143464eu || *(volatile u32 *)(G80_LANG_OLD2 + 8) == 0x3143464eu)
        for (u32 a = G80_LANG_LO; a < G80_LANG_HI; a += 4) *(volatile u32 *)a = 0xffffffffu;
#endif
    u32 cap = G80_LANG_HI - 8 - G80_LANG_LO, ours = t[0] == G80_LANG_TAG && t[1] <= cap, used = ours ? t[1] : 0;
    if (!ours && (t[0] != 0xffffffffu || t[1] != 0xffffffffu)) { *len = 0; return 0; }
    for (u32 a = G80_LANG_LO + ((used + 3) & ~3u); a < G80_LANG_HI - 8; a += 4)
        if (*(volatile u32 *)a != 0xffffffffu) { *len = 0; return 0; }   /* the camera uses it: no languages */
    t[0] = G80_LANG_TAG; t[1] = cap;                   /* claimed whole until load() says how much it wrote */
    *len = cap; return (u8 *)G80_LANG_LO;
}
static void arena_done(u32 size)                       /* what load() wrote; the rest back to 0xFF (a smaller block than before) */
{
    volatile u32 *t = (volatile u32 *)(G80_LANG_HI - 8);
    for (u32 a = G80_LANG_LO + ((size + 3) & ~3u); a < G80_LANG_HI - 8; a += 4) *(volatile u32 *)a = 0xffffffffu;
    t[1] = size;
}
#elif defined(__arm__)
extern char _end[];
#define I18N_ARENA_END 0x0090a800u   /* b25: up to the warm-restart journal (unhook.h NJ_AT). Until b24 it ran to 0x90f800 and a
                                        large block (ru, 74 KB) overwrote the journal at 0x90a000 */
static u8 *arena(u32 *len) { u32 a = ((u32)_end + 63) & ~63u; *len = I18N_ARENA_END > a ? I18N_ARENA_END - a : 0; return (u8 *)a; }
#else
static u8 sim_arena[160 * 1024] __attribute__((aligned(64)));      /* PC simulator: the payload's free RAM, roughly */
static u8 *arena(u32 *len) { *len = sizeof sim_arena; return sim_arena; }
#endif
#if !(defined(__arm__) && defined(NOVA_G80))
static void arena_done(u32 size) { (void)size; }
#endif
static u32 rd32(const u8 *p) { return (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
#if defined(__arm__) && defined(NOVA_G80)
static u32 blk_n, blk_h;                                /* the loaded block's size and FNV-1a (i18n_block: still intact?) */
static u32 blk_fnv(const u8 *p, u32 n) { u32 h = 0x811c9dc5u; while (n--) h = (h ^ *p++) * 0x01000193u; return h; }
/* card keeper (22 Dec 2026): the language in RAM as a one-language NOVALANG.BIN for a card NOVA fills by itself. Header =
 * 'NLNG' v1, 1 entry (code, offset 52, size, native name); body = the block exactly as read. 0 = English or not intact. */
int i18n_block(u8 *hdr52, const void **blk, u32 *len)
{
    volatile u32 *t = (volatile u32 *)(G80_LANG_HI - 8); const u8 *A = (const u8 *)G80_LANG_LO;
    if (loaded <= 1 || !blk_n || t[0] != G80_LANG_TAG || t[1] != blk_n || blk_fnv(A, blk_n) != blk_h) return 0;
    for (int i = 0; i < 52; i++) hdr52[i] = 0;
    hdr52[0] = 'N'; hdr52[1] = 'L'; hdr52[2] = 'N'; hdr52[3] = 'G'; hdr52[4] = 1; hdr52[6] = 1;
    const char *c = LANGS[loaded].code, *nm = LANGS[loaded].name; hdr52[8] = (u8)c[0]; hdr52[9] = (u8)c[1];
    hdr52[12] = 52; for (int k = 0; k < 4; k++) hdr52[16 + k] = (u8)(blk_n >> (8 * k));
    for (int k = 0; k < 31 && nm[k]; k++) hdr52[20 + k] = (u8)nm[k];
    *blk = A; *len = blk_n; return 1;
}
#define BLK_NOTE(n) (blk_n = (n), blk_h = (n) ? blk_fnv((const u8 *)G80_LANG_LO, (n)) : 0)
#else
#define BLK_NOTE(n) ((void)0)
int i18n_block(u8 *hdr52, const void **blk, u32 *len) { (void)hdr52; (void)blk; (void)len; return 0; }
#endif
static void unload(void) { BLK_NOTE(0); nents = 0; ents = 0; pool = 0; for (int i = 0; i < I18N_NFONTS; i++) packs[i].n = 0; loaded = 1; gen_no++; }
static int load(int li)                                 /* 0 = ok; English needs nothing */
{
    unload(); if (li <= 1) return 0;
    u8 hd[8]; if (p_fopen(LANG_PATH)) { i18n_stats[1]++; return -1; }
    int r = -2; u32 al, wrote = 0; u8 *A = arena(&al);
    if (p_fread(hd, 8) == 8 && hd[0] == 'N' && hd[1] == 'L' && hd[2] == 'N' && hd[3] == 'G') {
        u32 n = hd[6] | hd[7] << 8, off = 0, size = 0; u8 d[I18N_DIRENT];
        for (u32 i = 0; i < n && i < 64; i++) { if (p_fread(d, I18N_DIRENT) != I18N_DIRENT) break;
#ifdef NOVA_G80
            const char *c = LANGS[li].code; int k = 0; while (k < 4 && c[k] && d[k] == (u8)c[k]) k++;      /* 22 Dec: 3-letter codes (zhs, zht) */
            if (k >= 2 && (k == 4 || (!c[k] && d[k] == 0))) { off = rd32(d + 4); size = rd32(d + 8); } }
#else
            const char *c = LANGS[li].code; if (d[0] == (u8)c[0] && d[1] == (u8)c[1] && d[2] == 0) { off = rd32(d + 4); size = rd32(d + 8); } }
#endif
        if (!off) r = -3;
        else if (size > al || size < 16) r = -4;            /* does not fit the free RAM (NOVA.BIN builds have less than the payload) */
        else if (p_fseek(off) == 0 && p_fread(A, size) == (int)size && A[0] == 'L' && A[1] == 'B' && A[2] == 'L' && A[3] == 'K') {
            u32 ns = rd32(A + 4), np = rd32(A + 8), sb = rd32(A + 12); const u8 *q = A + 16;
            ents = (const ent_t *)q; q += ns * 8; pool = (const char *)q; q += (sb + 3) & ~3u;
            for (u32 i = 0; i < np && i < I18N_NFONTS; i++) {
                pack_t *p = &packs[i]; p->n = rd32(q); p->blob = rd32(q + 4); q += 8;
                p->cp = (const u16 *)q; q += (p->n * 2 + 3) & ~3u; p->g = (const glyph *)q; q += p->n * sizeof(glyph); p->data = q; q += (p->blob + 3) & ~3u;
            }
            if ((u32)(q - A) <= size) { nents = ns; loaded = li; i18n_stats[2] = ns; i18n_stats[4] = size; wrote = size; r = 0; }
            else { for (int i = 0; i < I18N_NFONTS; i++) packs[i].n = 0; ents = 0; r = -5; }
        }
    }
    if (A && al) arena_done(wrote);          /* G80: the arena's tail back to 0xFF */
    if (!r) BLK_NOTE(wrote);
    p_fclose(); i18n_stats[3] = al;
    if (r) i18n_stats[1]++; else i18n_stats[0]++;
    gen_no++; return r;
}
int i18n_wanted(void)
{
    int l = cfg.lang; if (l > 0 && l <= NOVA_LANG_MAX && l < NL) return l;
    int cam = nm_language();
#ifdef LANG_JA
    extern int natfont_lfont(void);
    { int lf = cam == 0 ? 1 : cam == 6 ? 2 : cam == 7 ? 3 : cam == 13 || cam == 14 ? 4 : 0;   /* camera language -> its font (font_load); Korean is byte 13 (owner's G80, 22 Dec: 14 stayed English), the string tables have it at 14: the loaded font decides (Thai loads font 6) */
      if (lf) return natfont_lfont() == lf ? LANG_JA + lf - 1 : 1; }
    if (cam == 25) return LANG_JA + 4;
#endif
    return cam >= 0 && cam < 28 ? CAM[cam] : 1;
}   /* the camera language byte 0x3c64e70 (natmenu.c) */
int i18n_last_error;
void i18n_tick(void)                                     /* NOVA's task: load the language when the wish changes */
{
    int w = i18n_wanted();
    if (w == want_last) return;
    want_last = w; i18n_last_error = load(w);
    if (i18n_last_error && w > 1) feat_note(LANGS[w].ename, 3000);   /* the file / block is missing: English stays */
}
void i18n_init(void) { want_last = -1; i18n_tick(); }
/* ---- the "Language" row: Auto, English, then every language of the fixed list (native names; when the current fonts cannot
 * draw a name, e.g. Cyrillic while a Latin language is loaded, the English name is shown) ---- */
static int can_draw(const char *s)
{
#ifdef NOVA_G80
    extern int natfont_can(const char *s); return natfont_can(s);    /* 22 Dec: the camera's own font draws every language */
#endif
    while (*s) { const u8 *p = (const u8 *)s; unsigned c = *p++;
        if (c >= 0xe0) { c = ((c & 15) << 12) | ((p[0] & 63) << 6) | (p[1] & 63); p += 2; } else if (c >= 0xc0) { c = ((c & 31) << 6) | (p[0] & 63); p += 1; }
        s = (const char *)p; if (c < 0x180) continue;
        if (c >= 0x218 && c <= 0x21b) continue; const u8 *b; if (!i18n_glyph(&F_ROW, c, &b)) return 0; }
    return 1;
}
const char *i18n_lang_name(int i) { if (i < 0 || i >= NL) return "?"; return can_draw(LANGS[i].name) ? LANGS[i].name : LANGS[i].ename; }
int i18n_nlangs(void) { return NL; }
