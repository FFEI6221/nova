/* NOVA on the camera (firmware v1.2): platform layer, key hook, task, entry point.
 * Image layout: entry at the first byte (Thumb). Linked at NOVA_BASE; loaded by the SD monitor or as GX80LDR.BIN. */
#include "gx80.h"
#include "menu.h"
#include "feat.h"
#include "gx80_state.h"
#include "native.h"
#include "theme2.h"
#include "hud.h"
#include "disp.h"                                   /* night 4: display ownership */
#include "usbcam.h"
#include "can.h"
#include "fwid.h"                                  /* port13: firmware identity (v1.2 / v1.3 builds) */
#include "g9ports.h"   /* G9P */
#include "s9menu.h"                                 /* S9: */
#include "boot.h"
#include "i18n.h"
#include "unhook.h"                                /* b18: warm-restart journal + unhook */
int ovl_init(void); void ovl_tick(u32 now); void ovl_menu(int open); void ovl_band_claim(void); int ovl_ready(void);
void pages_init(void);
#define OSD0 0x0564cd00u
#define OSD1 0x059d0d00u
#ifdef NOVA_G80
#define OSD_STRIDE 4096                     /* port13 G80: OSD planes are 1024 x 768 (screen struct 0x400 x 0x300, buffers 0x300000 apart) */
#else
#define OSD_STRIDE 5120
#endif
#define BAND_H 48
#define KEY_SITE 0x1651da
#define FW_REDRAW 0x002bd114u                  /* night 4: UI redraw request (menu handler tail), used at the hand-back */
#define KEY_SCAN 0x164f82
typedef struct { u32 magic, version, task_id, loops, frames, keys_seen, hook_ok, heartbeat, open, last_draw_ms, last_present_ms, err, raw_keys, scans, t_draw, t_present, t_flush, bands_sent, front, raw_keys_boot; } nova_state;
#define S nova_S                           /* one unambiguous symbol name for the PC tools */
static nova_state S;                       /* also read by the PC tools through the symbol file */
nova_state *const nova_state_ptr = &S;
#ifdef NOVA_PAYLOAD
const u32 nova_is_payload = 1;
#else
const u32 nova_is_payload = 0;
#endif
#define MAGIC 0x41564f4eu                  /* 'NOVA' */
typedef struct { u32 magic, stage, t_entry, t_task, t_lv, t_init, t_running, t_ready, polls, why, skipped, safe, flags; } nova_boot_t;
nova_boot_t nova_boot;                     /* start-up stage + timestamps (ms, sys_ticks); read by emu.py and the PC tools */
int nova_boot_stage(void) { return (int)nova_boot.stage; }

/* ---- libc bits the compiler may call ---- */
void *memcpy(void *d, const void *s, unsigned n) { u8 *a = d; const u8 *b = s; if ((((u32)a | (u32)b) & 3) == 0) { u32 *x = d; const u32 *y = s; while (n >= 4) { *x++ = *y++; n -= 4; } a = (u8 *)x; b = (const u8 *)y; } while (n--) *a++ = *b++; return d; }
void *memset(void *d, int c, unsigned n) { u8 *a = d; while (n--) *a++ = (u8)c; return d; }
void *p_memcpy(void *d, const void *s, u32 n) { return memcpy(d, s, n); }
void *p_memset(void *d, int c, u32 n) { return memset(d, c, n); }
u32 p_ticks(void) { return sys_ticks(); }
u32 p_peek32(u32 a) { return *(volatile u32 *)a; } u16 p_peek16(u32 a) { return *(volatile u16 *)a; } u8 p_peek8(u32 a) { return *(volatile u8 *)a; }
/* b18: warm-restart journal (unhook.h). Every write into the firmware image ranges that survive the power switch is
 * noted with the original bytes BEFORE it is made; the next dispatcher / entry puts them back (fw.c only writes it). */
static int nj_on;                                                         /* journal started by this instance (nova_entry) */
static void nj_note(u32 a, const u8 *b, u32 n, int code)
{
    if (!nj_on || n == 0 || n > 8) return;
    if (!uh_persistent(a)) {                     /* b20: elsewhere in firmware RAM only a pointer INTO NOVA is journalled (stale
                                                    after a restart: theme loader entries, live mode descriptor, callbacks) */
        u32 v = n == 4 ? (u32)b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24 : 0;
        if (n != 4 || (a & 3) || a < 0x01000000u || a >= 0x08000000u) return;
        if (code != 3) { if (!uh_nova_ptr_site(a, v)) return; code = 2; }
    }
    volatile nj_hdr *j = (volatile nj_hdr *)NJ_AT; u32 st = irq_lock();
    for (u32 i = j->n; i-- > 0; ) { volatile nj_ent *e = &j->e[i];
        if (e->addr == a && e->len == n) { for (u32 k = 0; k < n; k++) e->mine[k] = b[k]; irq_restore(st); return; }
        if (a < e->addr + e->len && e->addr < a + n) break;               /* overlaps an older entry: new entry (replayed first) */
    }
    if (j->n) { volatile nj_ent *e = &j->e[j->n - 1];                     /* coalesce sequential small writes (byte-wise tables) */
        if (!code && !e->code && e->addr + e->len == a && e->len + n <= 8) { for (u32 k = 0; k < n; k++) { e->orig[e->len + k] = ((volatile u8 *)a)[k]; e->mine[e->len + k] = b[k]; } e->len = (u8)(e->len + n); irq_restore(st); return; } }
    if (j->n >= NJ_CAP - (code ? 0 : 48)) { j->overflow++; irq_restore(st); return; }   /* the last 48 entries are kept for code patches */
    volatile nj_ent *e = &j->e[j->n];
    e->addr = a; e->len = (u8)n; e->code = (u8)code; for (u32 k = 0; k < 8; k++) { e->orig[k] = k < n ? ((volatile u8 *)a)[k] : 0; e->mine[k] = k < n ? b[k] : 0; }
    j->n++; irq_restore(st);
}
/* b20: a poke that is journalled wherever it goes in firmware RAM (fixed tables NOVA owns while active: the theme) */
void p_poke32_j(u32 a, u32 v) { if (nj_on) { u8 b[4] = {(u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24)}; nj_note(a, b, 4, 3); } *(volatile u32 *)a = v; }
void p_poke32(u32 a, u32 v) { if (nj_on) { u8 b[4] = {(u8)v, (u8)(v >> 8), (u8)(v >> 16), (u8)(v >> 24)}; nj_note(a, b, 4, 0); } *(volatile u32 *)a = v; }
void p_poke16(u32 a, u16 v) { if (nj_on) { u8 b[2] = {(u8)v, (u8)(v >> 8)}; nj_note(a, b, 2, 0); } *(volatile u16 *)a = v; }
void p_poke8(u32 a, u8 v) { if (nj_on) nj_note(a, &v, 1, 0); *(volatile u8 *)a = v; }
/* Code patches. The firmware runs on four cores and its own I-cache flush (0x434250) only covers the calling core, so:
 * a 4-byte patch is written as one store when aligned (two halfword stores otherwise), the caller keeps every patch inside one 64-byte
 * cache line, and the instruction caches of all cores are invalidated with the inner-shareable operation. */
extern void nv_store32(u32 addr, u32 value); extern void nv_icache_all(void);
#ifdef NOVA_G80
u32 p_thumb_b_target(u32 a)
{
    u32 h1 = p_peek16(a), h2 = p_peek16(a + 2);
    if ((h1 & 0xf800) != 0xf000 || (h2 & 0x9000) != 0x9000) return 0;     /* BL (11x1) or B.W T4 (10x1) */
    u32 s = (h1 >> 10) & 1, j1 = (h2 >> 13) & 1, j2 = (h2 >> 11) & 1, i1 = 1 ^ (j1 ^ s), i2 = 1 ^ (j2 ^ s);
    u32 off = (s << 24) | (i1 << 23) | (i2 << 22) | ((h1 & 0x3ff) << 12) | ((h2 & 0x7ff) << 1);
    if (s) off |= 0xfe000000u;
    return a + 4 + off;
}
int p_stale_own(u32 a) { u32 t = p_thumb_b_target(a); return t >= 0x822000u && t < 0x91f000u; }
#endif
void p_code_patch(u32 addr, const u8 *b, u32 n)
{
    nj_note(addr, b, n, 1);                                               /* b18: journal first (warm restart) */
    u32 irq = irq_lock();
    if (n == 4 && !(addr & 3)) nv_store32(addr, (u32)b[0] | (u32)b[1] << 8 | (u32)b[2] << 16 | (u32)b[3] << 24);
    else if (n == 4 && !(addr & 1)) { ((volatile u16 *)addr)[1] = (u16)(b[2] | b[3] << 8); ((volatile u16 *)addr)[0] = (u16)(b[0] | b[1] << 8); }   /* no unaligned access: alignment faults may be enabled */
    else for (u32 i = 0; i < n; i++) ((volatile u8 *)addr)[i] = b[i];
    irq_restore(irq);
    dcache_clean((void *)(addr & ~0x3fu), 0x80); nv_icache_all();
}
u32 p_call(u32 fn, u32 a, u32 b, u32 c, u32 d) { return ((u32 (*)(u32, u32, u32, u32))fn)(a, b, c, d); }
void p_log(const char *s) { (void)s; }
/* b20: no NOVA file access while the camera records, or for FS_QUIET_MS after a recording ended (the camera closes /
 * recovers the movie then; a NOVA fs call blocked inside the file system on the camera, dumps/b4_hw/stack_e34.bin).
 * All file I/O runs in NOVA's own task (never in the key / touch / GUI hooks). */
#define FS_QUIET_MS 2000u
static u32 fs_rec_seen; static int fs_rec_was;
/* b20 (A.4): card out -> in with the camera on reset the camera. No NOVA file access while no card is in, nor for
 * CARD_SETTLE_MS after one was inserted (the camera remounts, the loader starts the dispatcher, which now leaves a running
 * NOVA alone); a stream NOVA had open on the old card is dropped without touching the stale handle. */
#define CARD_SETTLE_MS 4000u
static fs_file g_stream; static int g_stream_open;
static u32 fs_card_back; static int fs_card_was = 1; volatile u32 nova_card_events;
int nova_fs_ok(void)
{
    u32 now = sys_ticks(); int rec = st_recording(), card = st_card_present();
    if (rec || fs_rec_was) { fs_rec_seen = now ? now : 1; }
    fs_rec_was = rec;
    if (!card) { if (fs_card_was) { g_stream_open = 0; nova_card_events++; } fs_card_was = 0; return 0; }
    if (!fs_card_was) { fs_card_was = 1; fs_card_back = now ? now : 1; nova_card_events++; }
    if (fs_card_back && now - fs_card_back < CARD_SETTLE_MS) return 0;
    return !rec && (!fs_rec_seen || now - fs_rec_seen >= FS_QUIET_MS);
}
int p_file_read(const char *path, void *dst, u32 max)
{
    if (!nova_fs_ok()) return -1;
    fs_file f; if (fs_open(&f, path, 2, 0)) return -1;
    int n = fs_read(&f, dst, max); fs_close(&f); return n;
}
int p_file_write(const char *path, const void *src, u32 len)
{
    if (!nova_fs_ok()) return -1;
    S.heartbeat = 0; disp_alive();
    fs_file f; if (fs_open(&f, path, 1, 1)) return -1;
    int n = fs_write(&f, src, len); fs_close(&f); S.heartbeat = 0; return n;
}
int p_file_remove(const char *path) { if (!nova_fs_ok()) return -1; return ((int (*)(const char *))(0x2da8a6u | 1))(path) == 0 ? 0 : -1; }   /* fs_remove (map/system-api.md 4.3) */
int p_fopen(const char *path) { if (!nova_fs_ok()) return -1; if (g_stream_open) { fs_close(&g_stream); g_stream_open = 0; } if (fs_open(&g_stream, path, 2, 0)) return -1; g_stream_open = 1; return 0; }
int p_fread(void *dst, u32 len) { S.heartbeat = 0; disp_alive(); return g_stream_open ? fs_read(&g_stream, dst, len) : -1; }   /* long reads must not look like a dead task to the key hook */
void p_fclose(void) { if (g_stream_open) { fs_close(&g_stream); g_stream_open = 0; } }
/* fs_seek 0x317902: s64 (fs_file *, int unused, s64 off, int whence) -> new position, or r0 0x8000000d (map/system-api.md 4.2) */
int p_fseek(u32 off)
{
    if (!g_stream_open) return -1;
    long long r = ((long long (*)(fs_file *, int, long long, int))(0x317902u | 1))(&g_stream, 0, (long long)off, 0);
    return (u32)r == off && (u32)((unsigned long long)r >> 32) == 0 ? 0 : -1;
}
/* b25: size of the open stream (fs_seek to the end, whence 2, then back to 0); -1 = unknown */
int p_fsize(void)
{
    if (!g_stream_open) return -1;
    long long (*sk)(fs_file *, int, long long, int) = (long long (*)(fs_file *, int, long long, int))(0x317902u | 1);
    long long r = sk(&g_stream, 0, 0, 2);
    if ((u32)((unsigned long long)r >> 32) != 0 || (u32)r >= 0x80000000u) return -1;
    if (p_fseek(0)) return -1;
    return (int)(u32)r;
}
/* firmware variable pool 3 (map/system-api.md 2.2; owner: postboot2's movie/playback engine, 0x48400 bytes, about
 * 0x47d50 free in live view): ref_mpl 0x33c68 {wtskid, fmplsz, fblksz}, pget_mpl 0x2ea1c (never blocks), rel_mpl
 * 0x2f244. NOVA leases only while its menu is open, never while recording, and only if 128 KiB stay free after it. */
static void *lease_p; static u32 lease_n;
volatile u32 nova_lease_stats[4];                                         /* granted, refused, released, last fblksz */
void *p_lease(u32 size)
{
    u32 r[3] = {0, 0, 0}; void *p = 0;
    if (lease_p || st_recording()) { nova_lease_stats[1]++; return 0; }
    if (p_call(0x33c68u | 1, 3, (u32)r, 0, 0) != 0) { nova_lease_stats[1]++; return 0; }
    nova_lease_stats[3] = r[2];
    if (r[2] < size + 0x20000u) { nova_lease_stats[1]++; return 0; }
    if (p_call(0x2ea1cu | 1, 3, size, (u32)&p, 0) != 0 || !p) { nova_lease_stats[1]++; return 0; }
    lease_p = p; lease_n = size; nova_lease_stats[0]++; return p;
}
void p_unlease(void *p) { if (p && p == lease_p) { p_call(0x2f244u | 1, 3, (u32)p, 0, 0); lease_p = 0; lease_n = 0; nova_lease_stats[2]++; } }
static void lease_forget(void) { lease_p = 0; lease_n = 0; }     /* warm restart: the kernel re-created the pools */
#if defined(NOVA_TEST) && !defined(NOVA_G80)   /* the screenshot tool: GX80 test builds only (on G80 its 2 KiB row buffer pushes the test payload into the unhook journal at 0x918000) */
int p_screenshot(void)                       /* slim: developer tool, TEST build only */
{
    static u32 seq; static char name[20] = "a:\\NOVA0000.BMP"; static u8 row[720 * 3 + 54];
    seq++; name[7] = '0' + (seq / 1000) % 10; name[8] = '0' + (seq / 100) % 10; name[9] = '0' + (seq / 10) % 10; name[10] = '0' + seq % 10;
    fs_file f; if (fs_open(&f, name, 1, 1)) return -1;
    u8 *h = row; p_memset(h, 0, 54); h[0] = 'B'; h[1] = 'M'; u32 sz = 54 + 720 * 480 * 3;
    h[2] = (u8)sz; h[3] = (u8)(sz >> 8); h[4] = (u8)(sz >> 16); h[10] = 54; h[14] = 40; h[18] = 720 & 255; h[19] = 720 >> 8; h[22] = 480 & 255; h[23] = 480 >> 8; h[26] = 1; h[28] = 24;
    if (fs_write(&f, h, 54) != 54) { fs_close(&f); return -1; }
    for (int y = 479; y >= 0; y--) {                                     /* BMP is bottom-up, BGR */
        const u32 *s = (const u32 *)(OSD0 + (u32)y * OSD_STRIDE);
        for (int x = 0; x < 720; x++) { u32 v = s[x]; row[3 * x] = (u8)(v >> 8); row[3 * x + 1] = (u8)(v >> 16); row[3 * x + 2] = (u8)(v >> 24); }
        S.heartbeat = 0;
        if (fs_write(&f, row, 720 * 3) != 720 * 3) { fs_close(&f); return -1; }
    }
    fs_close(&f); return (int)seq;
}
#endif

#if SCREEN_GRAB && defined(NOVA_G80)
int p_screengrab(void)                       /* hud.h SCREEN_GRAB: 32-bit BMP of the presented LCD OSD, alpha kept */
{
    extern u32 hud_grab_front(void); static u32 seq; static char name[20] = "a:\\NOVAG00.BMP"; static u8 row[720 * 4];
    u32 fb = hud_grab_front(); if (!fb) return -2;
    seq++; name[8] = (char)('0' + (seq / 10) % 10); name[9] = (char)('0' + seq % 10);   /* NOVAGnn */
    fs_file f; if (fs_open(&f, name, 1, 1)) return -1;
    u8 h[54]; p_memset(h, 0, 54); h[0] = 'B'; h[1] = 'M'; u32 sz = 54 + 720 * 480 * 4;
    h[2] = (u8)sz; h[3] = (u8)(sz >> 8); h[4] = (u8)(sz >> 16); h[10] = 54; h[14] = 40; h[18] = 720 & 255; h[19] = 720 >> 8; h[22] = 480 & 255; h[23] = 480 >> 8; h[26] = 1; h[28] = 32;
    if (fs_write(&f, h, 54) != 54) { fs_close(&f); return -1; }
    for (int y = 479; y >= 0; y--) {                                     /* bottom-up; the raw word, low byte first */
        const u8 *s = (const u8 *)(fb + (u32)y * OSD_STRIDE); for (int i = 0; i < 720 * 4; i++) row[i] = s[i];
        S.heartbeat = 0;
        if (fs_write(&f, row, 720 * 4) != 720 * 4) { fs_close(&f); return -1; }
    }
    fs_close(&f); return (int)seq;
}
#endif

/* ---- keys: runs inside the firmware's key task right after every scan (about 100 times per second) ---- */
extern void key_tramp(void);
#define QN 32
static volatile u32 q_keys[QN]; static volatile u32 q_head, q_tail;
static void q_push(u32 k) { if (q_head - q_tail < QN) { q_keys[q_head % QN] = k; q_head++; } }
static u32 prev_raw, hold_scans, replay_bits, replay_scans, wait_release, rep_scans, combo_fired;
static volatile u32 inject_mask;
static volatile u32 bd_bits, bd_scans;                /* a short key press for the camera while NOVA is open */
volatile u32 nova_block_flip;
void p_key_inject(u32 m) { inject_mask = m; }
static const u32 COMBO_KEY[3] = { K_MENU, K_DISP, K_FN1 };
#define HOLD_SCANS 55                      /* about 0.55 s */
#ifdef NOVA_G80
/* port13 G80: keep the camera awake while the NOVA / S9 menu is used. The key task posts every key change to the UI task
 * as message 0xd2001 (mailbox 0x9d, received at 0xa1d2c) through 0x1de120(key state, 0x54 bytes) right after the scan
 * (0x1df2a0); that message is what restarts Auto LVF/Monitor Off. NOVA hides the keys while its menu is open, so nothing
 * was posted and the monitor went dark after its timeout during S9 use. Here, at most once a second while NOVA keys
 * arrive, the same message with NO key down (activity, never a press). Sent from NOVA's own task: the first try called
 * it from inside the key hook (key task, nested under key_tramp/key_after) and the camera rebooted, most likely the
 * key task's stack. Written as a shift so mkg80 leaves the G80 address alone. */
#define G80_KEY_POST  (0x1de12u << 4)                      /* 0x1de120: push {r4,r5,lr}; sub sp,#0x14 */
#define G80_KEY_CUR   ((0x202abau << 4) | 4u)                      /* the key task's current key state (0x202ab54 + 0x50), 0x54 B */
/* NOT zeros: the state also holds the mode dial / switch positions (+0x30 = 0x10000053, +0x38 = 0x00120000 live); an
 * all-zero copy read as a mode change and the camera restarted its shooting app (second try). The current state while
 * NOVA's menu is open has no button down (the hook hides them), so a copy of it is "no press, same dial". */
static u32 g80_keys[0x54 / 4];
volatile u32 g80_awake_posts, g80_awake_t;
static void g80_keep_awake(u32 now)
{
    if (now - g80_awake_t < 1000u) return;
    g80_awake_t = now;
    if (p_peek32(G80_KEY_POST) != 0xb085b530u) return;
    for (u32 k = 0; k < 0x54 / 4; k++) g80_keys[k] = p_peek32(G80_KEY_CUR + 4 * k);
    if (!g80_keys[12]) return;                             /* +0x30 never 0 in a real state: wrong address, stay out */
    for (u32 k = 0; k < 12; k++) g80_keys[k] = 0;          /* button words: none down, whatever the scan saw */
    p_call(G80_KEY_POST | 1, (u32)g80_keys, 0, 0, 0);
    g80_awake_posts++;
}
#endif
void key_after(u32 *ks)
{
    u32 raw = ks[0]; S.scans++; S.raw_keys = raw; S.keys_seen |= raw;
    if (nova_boot.stage < NB_RUNNING || nova_boot.stage >= NB_SKIPPED) return;   /* slim: not up yet (or skipped): stay out of the way */
    if (++S.heartbeat > 150) { S.open = 0; wait_release = 0; hold_scans = 0; replay_scans = 0; nova_block_flip = 0; inject_mask = 0;   /* our task is not running: stay out of the way */
        disp_task_dead(); hud_suspend(1); return; }                                        /* night 4: the GUI task gives the screen back at its next swap; the HUD erases our pixels */
    g9_fnx_key_filter(ks, g9_fn_hold_mask); raw = ks[0];   /* G9P: map/g9-ports.md §0.1 (operation lock, key pulses, hold release) */
#ifdef NOVA_G80
    { extern volatile u32 rack_own, fnk_own; void rack_key(u32 phys); void fnk_key(u32 phys); u32 m = rack_own | fnk_own;   /* 23 Dec: NOVA Fn per button (g9menu.c) */
      if (m) { rack_key(S.raw_keys); fnk_key(S.raw_keys); ks[0] &= ~m; ks[1] &= ~m; raw = ks[0]; } }   /* 23 Dec: the Rack focus button is NOVA's: timed here, hidden from the camera */
#endif
    u32 ck = COMBO_KEY[cfg.open_combo > 2 ? 0 : cfg.open_combo];
    if (S.open) {
        u32 pressed = raw & ~prev_raw;
        if (pressed) { q_push(pressed); rep_scans = 0; }
        else if (raw & (K_UP | K_DOWN | K_LEFT | K_RIGHT)) { if (++rep_scans > 40 && (rep_scans % 9) == 0) q_push(raw & (K_UP | K_DOWN | K_LEFT | K_RIGHT)); }
        else rep_scans = 0;
#ifdef NOVA_G80
        { int d = -(*(volatile i16 *)((u8 *)ks + 0x28)), f = -(*(volatile i16 *)((u8 *)ks + 0x2c));   /* port13 G80: rear, front deltas, + = right */
          if (d) q_push(menu_compact() ? (d > 0 ? K_RIGHT : K_LEFT) : (d > 0 ? K_DOWN : K_UP));
          if (f) q_push((menu_compact() ? (f > 0 ? K_RIGHT : K_LEFT) : (f > 0 ? K_DOWN : K_UP)) | (f > 0 ? K_FD_NEXT : K_FD_PREV));   /* S9: front dial = pages */
          *(volatile i16 *)((u8 *)ks + 0x28) = 0; *(volatile i16 *)((u8 *)ks + 0x2c) = 0; }
#else
        { int d = *(volatile i16 *)((u8 *)ks + 0x26) + *(volatile i16 *)((u8 *)ks + 0x2a);                 /* dials scroll the menu and are hidden from the camera */
          if (d) q_push(menu_compact() ? (d > 0 ? K_RIGHT : K_LEFT) : (d > 0 ? K_DOWN : K_UP));   /* peek: the dial changes the value (Synchro Scan etc.) */
          *(volatile i16 *)((u8 *)ks + 0x26) = 0; *(volatile i16 *)((u8 *)ks + 0x2a) = 0; }
#endif
        prev_raw = raw; ks[0] = 0; ks[1] = 0;                           /* the camera sees no buttons while the menu is open */
        replay_scans = 0; hold_scans = 0; combo_fired = 0;              /* natm2: a replay still pending from before NOVA opened is stale: it must
                                                                           never reach the camera later (it confirmed the next S9 hand-over screen) */
        if (bd_scans) { bd_scans--; ks[0] = bd_bits; ks[1] = bd_bits; }   /* except the ones NOVA presses itself (camera menu as backdrop) */
        wait_release = 1; return;
    }
    if (wait_release) { if (raw) { prev_raw = raw; ks[0] = 0; ks[1] = 0; return; } wait_release = 0; }
#ifdef NOVA_G80
    { extern int sg_dial_ec(int rear, int front);                      /* 19 Dec: EC wheel (expo.c) */
      int h = sg_dial_ec(-(*(volatile i16 *)((u8 *)ks + 0x28)), -(*(volatile i16 *)((u8 *)ks + 0x2c)));
      if (h & 1) *(volatile i16 *)((u8 *)ks + 0x28) = 0;
      if (h & 2) *(volatile i16 *)((u8 *)ks + 0x2c) = 0; }
#endif
    /* natm2: S9 hand-over to a firmware screen: the buttons are the screen's, unmodified and at once. The "hold MENU" combo
     * logic below used to hide MENU/SET while held and replay it for 8 scans after release; the rest of that replay survived
     * the return to the S9 menu (the S.open path never counted it down) and was injected into the NEXT firmware screen
     * ~100-160 ms after it opened, confirming it (map/natmenu-fix.md §8). */
    if (s9_native_active()) { hold_scans = 0; combo_fired = 0; replay_scans = 0; if (inject_mask) { ks[0] |= inject_mask; ks[1] |= inject_mask; } prev_raw = raw; return; }
    /* S9: with the S9 menu on, a press of MENU on the recording screen (app 1; playback app id not mapped yet) opens NOVA's S9 menu instead of the
     * camera's (the firmware never sees the press); not during a hand-over to a firmware screen (MENU/SET is its SET) */
    /* build 3: when the open combo is "Hold MENU", MENU is decided on release instead: short = S9 menu, held = NOVA's own
     * (M-Film) menu as before (0x80000001); with another combo key a MENU press opens the S9 menu at once */
    if (s9_on() && ck != K_MENU && !s9_native_active() && (raw & ~prev_raw & K_MENU)) { int app = st_ui_app();
        if (app == 1) { S.open = 1; q_push(0x80000000u); wait_release = 1; prev_raw = raw; ks[0] = 0; ks[1] = 0; return; } }
    /* hold the combo key to open; a short press is replayed to the camera afterwards */
    if (raw & ck) {
        if (!combo_fired) { hold_scans++; ks[0] &= ~ck; ks[1] &= ~ck;
            if (hold_scans >= HOLD_SCANS) { combo_fired = 1; hold_scans = 0; S.open = 1; q_push(s9_on() && ck == K_MENU ? 0x80000001u : 0x80000000u); wait_release = 1; ks[0] = 0; ks[1] = 0; } }   /* S9: held MENU = NOVA's own menu */
        else { ks[0] &= ~ck; ks[1] &= ~ck; }
    } else {
        if (hold_scans && !combo_fired && s9_on() && ck == K_MENU && !s9_native_active() && st_ui_app() == 1) { hold_scans = 0; S.open = 1; q_push(0x80000000u); prev_raw = raw; return; }   /* S9: short MENU on the recording screen = S9 menu */
        if (hold_scans && !combo_fired) { replay_bits = ck; replay_scans = 8; }
        hold_scans = 0; combo_fired = 0;
    }
    if (replay_scans) { replay_scans--; ks[0] |= replay_bits; ks[1] |= replay_bits; }
    if (inject_mask) { ks[0] |= inject_mask; ks[1] |= inject_mask; }      /* intervalometer and friends */
    prev_raw = raw;
}
static int install_key_hook(void)
{
    u16 *p = (u16 *)KEY_SITE;
    if ((p[0] & 0xf800) != 0xf000 || (p[1] & 0xd000) != 0xd000) return 0;      /* must be a bl */
    u32 dst = (u32)&key_tramp & ~1u, off = dst - (KEY_SITE + 4);
    u32 s = (off >> 24) & 1, i1 = (off >> 23) & 1, i2 = (off >> 22) & 1; u8 b[4];
    u16 h1 = (u16)(0xf000 | (s << 10) | ((off >> 12) & 0x3ff));
    u16 h2 = (u16)(0xd000 | (((~(i1 ^ s)) & 1) << 13) | (((~(i2 ^ s)) & 1) << 11) | ((off >> 1) & 0x7ff));
    b[0] = (u8)h1; b[1] = (u8)(h1 >> 8); b[2] = (u8)h2; b[3] = (u8)(h2 >> 8); p_code_patch(KEY_SITE, b, 4);
    return 1;
}

u32 nova_raw_keys(void) { return S.raw_keys; }
/* ---- the firmware's UI present (postboot1 0x966d08) belongs to the HUD compositor (hud.c): holding it while the menu
 * is up is hud_hold(); p_block_flip stays as the thin wrapper the rest of NOVA calls ---- */
/* build 2 menu diagnostics (read by live/nova.py through the symbol nova_diag; layout documented in TESTPLAN.md) */
typedef struct { u32 t; u16 code, arg; } diag_ev;
typedef struct { u32 magic, opens, closes, first_ms_last, first_ms_max, quiet_waits, quiet_ms_max, quiet_timeouts, renders, render_ms_max,
                 bd_menu, bd_half, close_hold_ms_last, holds_on, holds_off, ev_n; diag_ev ev[32]; } nova_diag_t;
nova_diag_t nova_diag;
enum { EV_OPEN = 1, EV_FIRST_FRAME, EV_HOLD_ON, EV_HOLD_OFF, EV_BD_MENU, EV_BD_HALF, EV_APP, EV_CLOSE, EV_CLEARED, EV_CLOSE_END, EV_PEEK, EV_QUIET_TIMEOUT };
static void diag(int code, int arg) { diag_ev *e = &nova_diag.ev[nova_diag.ev_n & 31]; e->t = sys_ticks(); e->code = (u16)code; e->arg = (u16)arg; nova_diag.ev_n++; nova_diag.magic = 0x47414944u; }
static void sleep_ms(u32 ms);
/* night 4: p_block_flip / present_quiet (hold the firmware's present, render gate) are gone: the menu owns the screen
 * through disp.c (swap funnel frozen, overlay planes masked, hand-back at a complete firmware frame). */
/* ---- image-processing push hook: lets features edit the register image right before it is written to hardware ---- */
extern void ip_tramp(void); static int ip_hooked; volatile u32 nova_ip_calls, nova_ip_types;
void feat_ip_edit(u8 *image, u32 type);
void ip_edit(u8 *image, u32 type) { nova_ip_calls++; nova_ip_types |= 1u << (type & 31); if (image) feat_ip_edit(image, type); }
int p_ip_hook(int on)
{
    static const u8 ORIG[4] = {0x10, 0xf0, 0xef, 0xfb};                 /* bl 0xf7024 */
    if (on && !ip_hooked) {
        if (p_peek16(0xe6842) != 0xf010 || p_peek16(0xe6844) != 0xfbef) return 0;       /* bl 0xf7024 (the site is not 4-byte aligned: read it as halfwords) */
        u32 dst = (u32)&ip_tramp & ~1u, off = dst - (0xe6842 + 4);
        u32 s = (off >> 24) & 1, i1 = (off >> 23) & 1, i2 = (off >> 22) & 1; u8 b[4];
        u16 h1 = (u16)(0xf000 | (s << 10) | ((off >> 12) & 0x3ff)), h2 = (u16)(0xd000 | (((~(i1 ^ s)) & 1) << 13) | (((~(i2 ^ s)) & 1) << 11) | ((off >> 1) & 0x7ff));
        b[0] = (u8)h1; b[1] = (u8)(h1 >> 8); b[2] = (u8)h2; b[3] = (u8)(h2 >> 8); p_code_patch(0xe6842, b, 4); ip_hooked = 1;
    } else if (!on && ip_hooked) { p_code_patch(0xe6842, ORIG, 4); ip_hooked = 0; }
    return ip_hooked;
}
u32 p_ip_calls(void) { return nova_ip_calls; }
int p_arena_free(void) { return p_peek32(0x03c5b1f4) == 0x18 && !st_recording(); }
#ifdef NOVA_G80
int p_shoot_lv(void) { return p_peek32(0x03c5b1f4) == 0x18; }   /* 24 Dec: recording-mode live view (also while recording); playback = 0x23 */
/* 24 Dec (research, scratchpad shutdown/report.md): the power-off screen is full-screen mode 0x12; pb1 0xa209a0 draws the
 * "!" instead of the logo while the saved initial-settings state 0x40426 is 0 (region unlocked). Which mode byte NOVA can
 * reads 0x12 then: bit 0 = pb1 [0x3e056c0], bit 1 = main [0x1d8dd44], bit 2 = [0x3dfce90]; any one counts. Camera-verified
 * 24 Dec (try 4, after the address fix: the shift forms were one hex digit short).
 * Written in shift form: G80 addresses, kept out of the GX80 address rewrite. Reads only. */
int p_off_screen(void)
{
    int m = 0;
    if (p_peek8(((u32)0x3e056cu << 4) | 0x0u) == 0x12) m |= 1;
    if (p_peek8(((u32)0x1d8dd4u << 4) | 0x4u) == 0x12) m |= 2;
    if (p_peek8(((u32)0x3dfce9u << 4) | 0x0u) == 0x12) m |= 4;
    return m && p_peek16(((u32)0x40u << 12) | 0x426u) == 0 ? m : 0;
}
const char *p_off_text(void) { return "Camera OK. Shown because NOVA unlocked 30p / 60p."; }   /* here: lang scan reads fw.c */
int p_playback(void) { return p_peek32(0x03c5b1f4) != 0x18; }   /* 24 Dec: not recording-mode live view = playback (and its menus); 0x23 was a guess: owner test failed */
#endif      /* current memory mode (what memmode_get 0x2b6fca returns) == live view in recording mode */
#ifdef NOVA_G80
/* ---- card keeper (20 Dec 2026, G80): put NOVA back on a card that lacks it (option 1, memory g80-card-keeper-design) ----
 * NOVAG80.BIN is written from NOVA's own file image in RAM: the linker keeps code, constants and the .data initialiser
 * unchanged after the load (g80_payload.ld: live .data runs outside the image), only the .loadmark word reads 0 instead of
 * 'LOAD' (probe 20 Dec: 542640 bytes compared, only those 4 differ). A hash of the image taken at start-up must still match
 * when copying. GX80LDR.BIN is the stage 1 built with this payload (out/GX80LDR_s1.BIN, embedded below), so a new card
 * always gets the loader with the alive check. Write order: NOVAG80.BIN, then the caller's files, then GX80LDR.BIN last
 * (a card without the loader boots stock: the safe failure). Every write is streamed in chunks and stops when the card
 * leaves or a recording starts (b20: a NOVA file call blocked inside the file system while the camera recorded). */
__asm__(".section .rodata.g80s1,\"a\"\n.balign 4\n.global g80_s1_img\ng80_s1_img:\n.incbin \"out/GX80LDR_s1.BIN\"\n"
        ".global g80_s1_img_end\ng80_s1_img_end:\n.previous\n");
extern const u8 g80_s1_img[], g80_s1_img_end[];
extern volatile u32 nova_loadmark; int nova_entry(void *arg);
#define KK_CHUNK 0x4000u
static fs_file kk_f; static int kk_open; static u32 kk_hw, kk_wn, kk_img_h0, kk_ev; static const char *kk_path;
static u32 kk_fnv(u32 h, const u8 *p, u32 n) { for (u32 i = 0; i < n; i++) h = (h ^ p[i]) * 0x01000193u; return h; }
static u32 kk_base(void) { return ((u32)nova_entry & ~1u) - 8u; }      /* the file image starts 8 bytes (GXLD header) before the entry */
static u32 kk_len(void) { extern u32 __data_start[], __data_end[], __data_load[]; return (u32)__data_load + ((u32)__data_end - (u32)__data_start) - kk_base(); }
static u32 kk_img_hash(void)                     /* the image as the file holds it: the loadmark word counted as 'LOAD' */
{
    u32 b = kk_base(), n = kk_len(), lm = (u32)&nova_loadmark - b; static const u32 load = 0x44414f4cu;
    u32 h = kk_fnv(0x811c9dc5u, (const u8 *)b, lm); h = kk_fnv(h, (const u8 *)&load, 4); return kk_fnv(h, (const u8 *)(b + lm + 4), n - lm - 4);
}
void p_keeper_init(void) { if (!kk_img_h0) kk_img_h0 = kk_img_hash(); }   /* NOVA task, soon after start (image as loaded) */
static int kk_card_same(void) { return st_card_present() && nova_card_events == kk_ev; }   /* the card the write began on */
static int kk_safe(void) { return kk_card_same() && !st_recording() && !(nova_raw_keys() & 0x03); }   /* no recording, no shutter press */
static int kk_begin(const char *path)
{
    if (kk_open || !nova_fs_ok()) return -1;
    kk_ev = nova_card_events; kk_path = path;
    if (fs_open(&kk_f, path, 1, 1)) return -1;
    kk_open = 1; kk_hw = 0x811c9dc5u; kk_wn = 0; return 0;
}
static int kk_put(const void *src, u32 len)
{
    const u8 *p = (const u8 *)src;
    while (len) {
        u32 c = len > KK_CHUNK ? KK_CHUNK : len;
        if (!kk_open || !kk_safe()) return -1;
        S.heartbeat = 0; disp_alive();
        if ((u32)fs_write(&kk_f, p, c) != c) return -1;
        kk_hw = kk_fnv(kk_hw, p, c); kk_wn += c; p += c; len -= c;
    }
    return 0;
}
static int kk_end(int ok, const char *path)       /* 0 = written and read back equal; -1 failed (file removed);
                                                     -3 stopped by a recording / shutter press: p_keeper_cleanup() finishes later */
{
    if (!ok) {
        if (!kk_card_same()) { kk_open = 0; return -1; }                 /* card gone: drop the stale handle (as p_fopen's stream) */
        if (!kk_safe()) return -3;                                       /* camera busy: no file call now (b20), handle kept */
        fs_close(&kk_f); kk_open = 0; p_file_remove(path); return -1;
    }
    fs_close(&kk_f); kk_open = 0;
    {                                     /* read back through the band buffer (free between frames, NOVA task) */
        u32 wl; u8 *w = (u8 *)p_scratch(&wl); u32 h = 0x811c9dc5u, got = 0; int n;
        if (wl > KK_CHUNK) wl = KK_CHUNK;
        if (p_fopen(path)) ok = 0;
        else { int sz = p_fsize();                /* size first: fs_read may fail instead of a short read past the end (cube.c b25) */
               while (sz >= 0 && got < (u32)sz) { u32 want = (u32)sz - got; if (want > wl) want = wl; if ((n = p_fread(w, want)) <= 0) break; h = kk_fnv(h, w, (u32)n); got += (u32)n; }
               p_fclose(); ok = sz >= 0 && (u32)sz == kk_wn && got == kk_wn && h == kk_hw; }
    }
    if (!ok && kk_safe()) p_file_remove(path);
    return ok ? 0 : -1;
}
int p_keeper_cleanup(void)                        /* a write stopped by a busy camera: 0 none, 1 finished (retry), -1 still waiting */
{
    if (!kk_open) return 0;
    if (!kk_card_same()) { kk_open = 0; return 1; }
    if (!nova_fs_ok() || !kk_safe()) return -1;
    fs_close(&kk_f); kk_open = 0; p_file_remove(kk_path); return 1;
}
int p_keeper_write(const char *path, const void *src, u32 len) { if (kk_begin(path)) return -1; return kk_end(kk_put(src, len) == 0, path); }
int p_keeper_write2(const char *path, const void *a, u32 an, const void *b, u32 bn)   /* a header and a body (feat.c keeper_lang) */
{ if (kk_begin(path)) return -1; return kk_end(kk_put(a, an) == 0 && kk_put(b, bn) == 0, path); }
int p_keeper_nova(void)                           /* a:\NOVAG80.BIN from RAM: 0 ok, -2 image changed since start, -1 write failed */
{
    if (!kk_img_h0 || kk_img_hash() != kk_img_h0) return -2;
    u32 b = kk_base(), n = kk_len(), lm = (u32)&nova_loadmark - b; static const u32 load = 0x44414f4cu;
    if (kk_begin("a:\\NOVAG80.BIN")) return -1;
    int ok = kk_put((const void *)b, lm) == 0 && kk_put(&load, 4) == 0 && kk_put((const void *)(b + lm + 4), n - lm - 4) == 0;
    return kk_end(ok, "a:\\NOVAG80.BIN");
}
int p_keeper_loader(void) { return p_keeper_write("a:\\GX80LDR.BIN", g80_s1_img, (u32)(g80_s1_img_end - g80_s1_img)); }   /* last */
/* NOVA version (20 Dec 2026, src/nova_ver.h): the last 16 bytes of NOVAG80.BIN are {'NVER', version, ~version, 0}
 * (g80_payload.ld puts .nver at the end of .data, the end of the file). A card file without them is older (<= 1.0.9). */
#include "nova_ver.h"
__attribute__((section(".nver"), used)) const u32 nova_ver_trailer[4] = { 0x5245564eu, NOVA_G80_VER, ~NOVA_G80_VER, 0 };
u32 p_nova_ver(void) { return nova_ver_trailer[1]; }
int p_card_nova_ver(void)                         /* -1 no a:\NOVAG80.BIN, 0 one without a version (older), else its version */
{
    u32 t[4]; if (p_fopen("a:\\NOVAG80.BIN")) return -1;
    int sz = p_fsize(), v = 0;                    /* size first, then only the last 16 bytes (fs_read past the end may fail) */
    if (sz >= 16 && !p_fseek((u32)sz - 16u) && p_fread(t, 16) == 16 && t[0] == 0x5245564eu && t[2] == ~t[1] && t[1]) v = (int)t[1];
    p_fclose(); return v;
}
int p_card_has(const char *path);
int p_keeper_update(void)                         /* an older NOVA on this card replaced by this one: 0 ok, -1 failed, -2 image
                                                     changed, -3 stopped by a busy camera. GX80LDR.BIN goes first (a card with
                                                     half a NOVAG80.BIN must not start it) and comes back last, the new one */
{
    if (!kk_img_h0 || kk_img_hash() != kk_img_h0) return -2;
    if (p_card_has("a:\\GX80LDR.BIN") && p_file_remove("a:\\GX80LDR.BIN")) return -1;
    int r = p_keeper_nova(); if (r) return r;
    return p_keeper_loader();
}
int p_card_has(const char *path) { if (p_fopen(path)) return 0; p_fclose(); return 1; }
/* folders (21 Dec 2026): fs_mkdir = GX80 v1.2 0x2da8ce / G80 0x1eb15a, the wrapper after fs_remove (same path resolver
 * 0x2da7c0, then 0x2ba808 (volume, path, 0)); the firmware's own caller makes A:\LCD_PIC1 .. A:\TV_PIC2 with it and then
 * writes A:\TV_PIC2\%08d.DYC into them (G80 0x1f77fc: four calls, results ORed). fs_is_dir 0x2da914 (cube.c).
 * Probe 21 Dec (MKPRB.TXT, 32 GB FAT32 card formatted in the camera): A:\NOVAMK1, a:\NOVAMK2 and A:\LUTS WERE made (files
 * written into them and read back, chkdsk clean) but fs_mkdir returned 0x80000010 every time, also again on an existing
 * folder (no harm), and fs_is_dir("\NOVAMK1") / ("\LUTS") returned 0 for existing folders: trust neither result. */
int p_is_dir(const char *path) { if (!nova_fs_ok()) return 0; return ((int (*)(const char *))(0x2da914u | 1))(path) != 0; }
int p_mkdir_rc(const char *path) { if (!nova_fs_ok()) return -1; return ((int (*)(const char *))(0x2da8ceu | 1))(path); }
/* option 2, Tools > "Keep NOVA for swap/format" (was "Prepare card swap"): the card's other NOVA files go into the R1 arena (0x0c000000, the webcam's work area, free in
 * memory mode 0x18 = shooting live view: p_arena_free) with a hash each. Probe 20 Dec: 16 MiB untouched while the card was out
 * in live view, written in playback and at some menu changes, so every file is hashed again before it is written to the new
 * card; a changed one is not written (NOVALUTS.BIN lost: the caller falls back to option 1's mini pack). The arena is never
 * left with dirty cache lines of NOVA's (a later clean would overwrite what the camera put there).
 * 21 Dec 2026 (owner): also the user's own files: LUTnn.GX3, LOOKnn.GXL, NOVACSnn.BIN and a:\LUTS\*.CUB, 16 MiB in all, the
 * caller adds them in priority order and what no longer fits is left out (counted). The file table lives in the arena too
 * (no RAM of NOVA's image: the G80 build has ~0.6 KB left below its journal), hashed like the files. a:\LUTS is made on the
 * new card (fs_mkdir) before its first .cube. A user file the new card already has is never overwritten. */
#define KK_ARENA     0x0c000000u
#define KK_ARENA_MAX 0x01000000u                  /* the 16 MiB probed (owner 21 Dec: all of it) */
#define KK_MAXF      80                           /* 5 NOVA files + 16 .GX3 + 12 .GXL + 10 NOVACS + 32 .cube (MAXCUBE) */
typedef struct { char path[23]; u8 user; u32 off, len, hash; } kk_ent;   /* user: never written over a file the card has */
typedef struct { u32 n, used; kk_ent e[KK_MAXF]; } kk_tab_t;
#define KK_TAB   ((kk_tab_t *)KK_ARENA)
#define KK_DATA  ((sizeof(kk_tab_t) + 63u) & ~63u)
static u32 kk_tab_h; static int kk_prep, kk_prep_open;
static void kk_cci(u32 a, u32 len) { for (u32 p = a & ~63u; p < a + len; p += 64) __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"(p) : "memory"); __asm__ volatile("dsb" ::: "memory"); }
static u32 kk_hash_mem(u32 a, u32 len) { kk_cci(a, len); return kk_fnv(0x811c9dc5u, (const u8 *)a, len); }
static int kk_tab_ok(void) { return kk_prep && kk_hash_mem(KK_ARENA, sizeof(kk_tab_t)) == kk_tab_h && KK_TAB->n <= KK_MAXF; }
int p_keeper_prep_begin(void)                     /* 0 = ready to add files, -1 not now (camera not in live view / busy) */
{
    if (!p_arena_free() || !nova_fs_ok()) return -1;
    kk_prep = 0; kk_prep_open = 1; kk_tab_t *t = KK_TAB; kk_cci(KK_ARENA, sizeof(kk_tab_t)); t->n = 0; t->used = KK_DATA; return 0;
}
int p_keeper_prep_add(const char *path, int user) /* 1 loaded, 0 not on this card, -2 does not fit (left out), -1 read error / not now */
{
    kk_tab_t *t = KK_TAB;
    if (!kk_prep_open || t->n >= KK_MAXF) return -2;
    if (!p_arena_free()) return -1;
    if (p_fopen(path)) return 0;
    int sz = p_fsize(); u32 a = KK_ARENA + t->used, got = 0;
    if (sz <= 0) { p_fclose(); return 0; }
    if (t->used + (u32)sz > KK_ARENA_MAX) { p_fclose(); return -2; }
    kk_cci(a, (u32)sz);                           /* no stale lines of ours over the destination */
    while (got < (u32)sz) { u32 want = (u32)sz - got; if (want > KK_CHUNK) want = KK_CHUNK;   /* never past the end (cube.c b25) */
        S.heartbeat = 0; disp_alive();            /* a 16 MiB prepare takes seconds */
        int r = p_fread((void *)(a + got), want); if (r <= 0) break; got += (u32)r; }
    p_fclose();
    if (got != (u32)sz) return -1;
    kk_ent *e = &t->e[t->n]; int k = 0;
    for (; path[k] && k < (int)sizeof e->path - 1; k++) e->path[k] = path[k]; e->path[k] = 0;
    e->user = (u8)user; e->off = t->used; e->len = got; e->hash = kk_hash_mem(a, got);   /* also cleans: nothing of ours stays dirty */
    t->used += (got + 63u) & ~63u; t->n++; return 1;
}
int p_keeper_prep_end(void)                       /* files loaded; the table hashed */
{
    kk_prep_open = 0; int n = (int)KK_TAB->n;
    kk_tab_h = kk_hash_mem(KK_ARENA, sizeof(kk_tab_t)); kk_prep = n > 0; return n;
}
int p_keeper_prepared(void) { return kk_prep; }
int p_keeper_prepared_ok(void) { if (kk_tab_ok()) return 1; kk_prep = 0; return 0; }   /* the table intact (each file is checked when written) */
volatile int kk_wr_stat[4];                       /* USB: written, lost (changed in memory), skipped (already on the card), folder failed */
int p_keeper_write_prepared(int *lost)            /* 0 done (*lost = files not written: changed in memory / no folder), -1 failed
                                                     (nothing or not all written), -3 stopped by a busy camera */
{
    int nl = 0, dir = 0; *lost = 0; for (int i = 0; i < 4; i++) kk_wr_stat[i] = 0;
    if (!kk_tab_ok()) { kk_prep = 0; return -1; }  /* the table itself changed: nothing written, option 1 instead */
    kk_tab_t *t = KK_TAB;
    for (u32 i = 0; i < t->n; i++) {
        kk_ent *e = &t->e[i]; const char *p = e->path;
        if (kk_hash_mem(KK_ARENA + e->off, e->len) != e->hash) { nl++; kk_wr_stat[1]++; continue; }
        if (e->user && p_card_has(p)) { kk_wr_stat[2]++; continue; }
        int cub = p[3] == 'L' && p[4] == 'U' && p[5] == 'T' && p[6] == 'S' && p[7] == '\\';
        if (cub && !dir) { p_mkdir_rc("A:\\LUTS"); dir = 1; }   /* result not trusted (probe 21 Dec): the write tells */
        int r = p_keeper_write(p, (const void *)(KK_ARENA + e->off), e->len);
        if (r == -1 && cub) { nl++; kk_wr_stat[3]++; continue; }   /* no folder: this .cube lost, the rest goes on */
        if (r) return r;
        kk_wr_stat[0]++;
    }
    *lost = nl; return 0;
}
#endif
/* 20 Dec 2026 card keeper probe (KP_PROBE 1 = test build only, read-only). Two questions for "put NOVA back on a fresh
 * card" (design: memory g80-card-keeper-design):
 *  1. image: does NOVA's file image in RAM (base .. __data_load + .data) still equal a:\NOVAG80.BIN? Expected: equal
 *     except the .loadmark word ('LOAD' in the file, 0 in RAM). Checked once, the first time the card is usable.
 *  2. buffer: is RAM that could hold ~0.9 MB (NOVALUTS + NOVALANG) left untouched while the card is out and while the
 *     camera formats? Read-only checksums of 16 x 1 MiB blocks of the R1 arena (UCAM_ARENA 0x0c000000, used by the
 *     webcam in memory mode 0x18) and of 0x91d700..0x91f000 (between the journal end and the breadcrumbs), every slow
 *     tick (~150 ms). A checksum that changes rules the block out; an unchanged one does not prove it free (a second,
 *     writing probe would). Sampled lines are cleaned + invalidated first so DMA writes are seen.
 * Log: a ring of state changes (memory mode, card, recording, blocks changed) written to a:\KPPRB.BIN once at start-up
 * and after every card re-insert (never in between: the camera may be formatting the card). Read with developer/tools/kpprobe.py. */
#if KP_PROBE
/* v2 (20 Dec, after the camera rebooted on card re-insert and the log was lost): the log lives at a fixed address in the
 * breadcrumb page (0x91f100, above _end, below the empty FAR at 0x91f800), cache-cleaned on every change, so if RAM
 * survives a self-restart the next start saves it as a:\KPPRV.BIN first. `step` says what the probe was doing.
 * Lighter scan: one word per 4 KiB, a 1 ms yield after each 1 MiB block. */
#define KP_N    80
#define KP_BLK  16
#define KP_ARENA 0x0c000000u
#define KP_GAP0 0x0091d700u
#define KP_GAP1 0x0091f000u
#define KP_PB1T0 (0xcec4u << 8)                                                /* 21 Dec: G80 postboot1 0xFF tail = the language arena (i18n.c) */
#define KP_PB1T1 ((0xd2u << 16) - 8u)
#define KP_MAGIC 0x3250504bu                                                    /* "KPP2" */
typedef struct { u32 t0, t1, mask; u16 n; u8 mm, fl; } kp_e_t;                 /* 16 B: first / last tick, blocks changed */
typedef struct { u32 magic, n, idx, esz, img_len, img_diff, img_first, img_lm, img_state, samples, writes, step, boot, t_last;
                 u32 ever[2]; kp_e_t e[KP_N]; } kp_t;                           /* ever[0] changed with card in, [1] card out */
#define kp (*(kp_t *)0x0091f100u)
static u32 kp_h[KP_BLK + 2], kp_last_w, kp_dirty, kp_t0; static int kp_state;  /* 0 first call, 1 saving the previous log, 2 on */
extern u32 __data_start[], __data_end[], __data_load[];
extern volatile u32 nova_loadmark; int nova_entry(void *arg);
static void kp_flush(void) { dcache_clean((void *)&kp, sizeof(kp_t)); }
static void kp_step(u32 s, u32 now) { kp.step = s; kp.t_last = now; dcache_clean((void *)&kp, 64); }
static u32 kp_hash(u32 a, u32 len, u32 step)
{
    u32 h = 0x811c9dc5u;
    for (u32 o = 0; o < len; o += step) {
        __asm__ volatile("mcr p15, 0, %0, c7, c14, 1" :: "r"((a + o) & ~63u) : "memory");   /* DCCIMVAC: see DMA writes */
        h = (h ^ *(volatile u32 *)(a + o)) * 0x01000193u; }
    __asm__ volatile("dsb" ::: "memory");
    return h;
}
static void kp_image(void)                       /* 1: RAM image vs a:\NOVAG80.BIN, once */
{
    u32 base = ((u32)nova_entry & ~1u) - 8u, len = (u32)__data_load + ((u32)__data_end - (u32)__data_start) - base;
    u32 wl; u8 *w = (u8 *)p_scratch(&wl); if (wl > 0x8000u) wl = 0x8000u;
    kp.img_len = len; kp.img_first = 0xffffffffu; kp.img_lm = (u32)&nova_loadmark - base;
    if (p_fopen("a:\\NOVAG80.BIN")) { kp.img_state = 2; return; }
    u32 off = 0; int n;
    while (off < len && (n = p_fread(w, wl)) > 0) {
        for (int i = 0; i < n && off + (u32)i < len; i++)
            if (w[i] != *(volatile u8 *)(base + off + (u32)i)) { kp.img_diff++; if (kp.img_first == 0xffffffffu) kp.img_first = off + (u32)i; }
        off += (u32)n; }
    p_fclose();
    kp.img_state = off >= len ? 1 : 3;                 /* 1 compared, 3 file shorter than the image */
}
static void kp_log(u32 now, u32 mask, int mm, int fl)
{
    kp_e_t *p = kp.n ? &kp.e[(kp.idx + KP_N - 1) % KP_N] : 0;
    if (p && p->mask == mask && p->mm == (u8)mm && p->fl == (u8)fl) { p->t1 = now; if (p->n < 0xffff) p->n++; return; }
    kp_e_t *x = &kp.e[kp.idx]; x->t0 = x->t1 = now; x->mask = mask; x->n = 1; x->mm = (u8)mm; x->fl = (u8)fl;
    kp.idx = (kp.idx + 1) % KP_N; if (kp.n < KP_N) kp.n++; kp_dirty = 1;
}
void kp_poll(u32 now)                            /* NOVA task, slow tick */
{
    int card = st_card_present(), rec = st_recording(), mm = (int)p_peek32(0x03c5b1f4);
    if (kp_state == 0) { kp_t0 = now; kp_state = kp.magic == KP_MAGIC && kp.esz == sizeof(kp_e_t) && kp.n <= KP_N ? 1 : 2;
        if (kp_state == 2) { u32 b = 0; p_memset(&kp, 0, sizeof(kp_t)); kp.magic = KP_MAGIC; kp.esz = sizeof(kp_e_t); kp.boot = b; kp_flush(); } }
    if (kp_state == 1) {                         /* the previous start's log survived in RAM: save it before anything else */
        int done = card && nova_fs_ok() && p_file_write("a:\\KPPRV.BIN", &kp, sizeof(kp_t)) > 0;
        if (!done && now - kp_t0 < 20000u) return;
        u32 b = kp.boot + 1; p_memset(&kp, 0, sizeof(kp_t)); kp.magic = KP_MAGIC; kp.esz = sizeof(kp_e_t); kp.boot = b; kp_flush(); kp_state = 2; }
    u32 mask = 0;
    kp_step(1, now);
    for (int b = 0; b < KP_BLK; b++) { u32 h = kp_hash(KP_ARENA + ((u32)b << 20), 1u << 20, 4096); if (kp.samples && h != kp_h[b]) mask |= 1u << b; kp_h[b] = h; dly_tsk(1); }
    kp_step(2, now);
    { u32 h = kp_hash(KP_GAP0, KP_GAP1 - KP_GAP0, 4); if (kp.samples && h != kp_h[KP_BLK]) mask |= 1u << KP_BLK; kp_h[KP_BLK] = h; }
    { u32 h = kp_hash(KP_PB1T0, KP_PB1T1 - KP_PB1T0, 64); if (kp.samples && h != kp_h[KP_BLK + 1]) mask |= 1u << (KP_BLK + 1); kp_h[KP_BLK + 1] = h; }   /* keep the language on English for this test */
    kp.samples++; kp.ever[card ? 0 : 1] |= mask;
    kp_log(now, mask, mm, (card ? 1 : 0) | (rec ? 2 : 0) | (p_arena_free() ? 4 : 0));
    kp_step(0, now); kp_flush();
    if (!card || !nova_fs_ok()) return;
    if (!kp.img_state) { kp_step(3, now); kp_image(); kp_dirty = 1; kp_step(0, now); }
    /* write only at start-up and after a card re-insert: never while the camera may be formatting the card */
    if (kp_dirty && (kp.writes == 0 || nova_card_events != kp_last_w)) {
        kp_step(4, now); kp.writes++; if (p_file_write("a:\\KPPRB.BIN", &kp, sizeof(kp_t)) > 0) kp_dirty = 0;
        kp_last_w = nova_card_events; kp_step(0, now); kp_flush(); }
}
#endif
/* ---- native UI integration (native.c): calls in the UI task, Cinelike in the camera's own menu, an Fn button for NOVA ---- */
int p_ui_call(u32 fn, u32 a0, u32 a1, u32 a2, u32 a3) { if (ui_hook_enable() < 0) return -1; return ui_call(fn, a0, a1, a2, a3); }
static void sleep_ms(u32 ms) { S.heartbeat = 0; disp_alive(); dly_tsk(ms ? ms : 1); }   /* also declared above p_block_flip */
int p_cinelike(int on)
{
#ifdef NOVA_G80
    if (on) return -1;    /* port13 G80: cinelike_enable's cleanup rewrites every pointer in 0x7d0000..0x920000 (G80 firmware data
                           * up to 0x8215f6 lies there) and uses unresolved v1.2 RAM tables (MENU_REF_DATA): off until ported */
#endif
    if (on) { if (ui_hook_enable() < 0) return -1; return cinelike_enable() < 0 ? -2 : 1; }
    if (cinelike_active()) { int t = cinelike_disable(0); (void)t; (void)sleep_ms; }
    return 0;
}
/* slim: "Open NOVA" is a NOVA Fn function now (g9menu.c, UI task): only flags NOVA's task */
void nova_request_open(void) { if (!S.open) { S.open = 1; q_push(0x80000000u); } }
#ifdef NOVA_G80
static void *ask_item;
void nova_request_ask(void *it) { if (!S.open) { ask_item = it; S.open = 1; q_push(0x80000002u); } }   /* 20 Dec: menu_ask from NOVA's task */
#endif
/* ---- touch: the panel record (0x01fc3bcc, 640x480 space) is produced in task 14; while NOVA is open the firmware never
 * hears about touches and NOVA gets them instead ---- */
extern void touch_tramp(void); static int touch_hooked, touch_hold;
int touch_after(int r)
{
    volatile const st_touch_t *t = ST_TOUCH_REC;
    static int fw_down;                                                  /* the camera has seen a press and not yet its release */
    int mine = S.open;
    if (fw_down || (!mine && !touch_hold)) { if (r) fw_down = (t->st == 1 || t->st == 3); return r; }      /* a touch that began before the menu opened ends in the camera */
    if (r) { u32 st = t->st, x = (u32)t->x + ((u32)t->x >> 3), y = t->y;
        if (mine) q_push(0x40000000u | (st & 3) << 24 | (x & 0xfff) << 12 | (y & 0xfff));
        touch_hold = (st == 1 || st == 3);                              /* keep hiding until the finger is lifted */
    }
    return 0;
}
int p_touch_enable(int on)
{
    static const u8 ORIG[4] = {0xed, 0xf1, 0x75, 0xfe};                 /* bl 0x3700f6 */
#ifdef NOVA_G80
    if (!touch_hooked && p_stale_own(0x182408)) p_code_patch(0x182408, ORIG, 4);   /* an earlier build's touch hook: restore the bl */
#endif
    if (on && !touch_hooked) {
        if (p_peek32(0x182408) != 0xfe75f1edu) return -1;
        u32 dst = (u32)&touch_tramp & ~1u, off = dst - (0x182408 + 4);
        u32 s = (off >> 24) & 1, i1 = (off >> 23) & 1, i2 = (off >> 22) & 1; u8 b[4];
        u16 h1 = (u16)(0xf000 | (s << 10) | ((off >> 12) & 0x3ff)), h2 = (u16)(0xd000 | (((~(i1 ^ s)) & 1) << 13) | (((~(i2 ^ s)) & 1) << 11) | ((off >> 1) & 0x7ff));
        b[0] = (u8)h1; b[1] = (u8)(h1 >> 8); b[2] = (u8)h2; b[3] = (u8)(h2 >> 8); p_code_patch(0x182408, b, 4); touch_hooked = 1;
    } else if (!on && touch_hooked) { p_code_patch(0x182408, ORIG, 4); touch_hooked = 0; touch_hold = 0; }
    return touch_hooked;
}
/* camera-menu theme (theme2.c): level 0 stock, 1 colours, 2 + images, 3 + black background, 4 + typeface, 5 + S9 row layout */
int p_theme(int level)
{
    static const u32 F[6] = {0, T2_F_PALETTE | T2_F_COLOURS, T2_F_PALETTE | T2_F_COLOURS | T2_F_IMAGES, T2_F_PALETTE | T2_F_COLOURS | T2_F_IMAGES | T2_F_BLACKBG, T2_DEFAULT, T2_ALL};
    if (level < 0 || level > 5) level = 0;
    if (theme2_flags() == F[level]) return level;
    theme2_restore();
    for (int i = 0; i < 50 && theme2_font_state() > 0; i++) sleep_ms(20);   /* the typeface comes off in the UI task: wait for it, or the next apply refuses (-5) */
    if (!level) return 0;
    return theme2_apply(F[level]) < 0 ? -1 : level;
}
/* ---- shooting state for NOVA's info bar ---- */
int p_plain_shooting(void) { return st_ui_app() == 1 && st_ui_screen() == 0x1001; }      /* the menu-level byte keeps its last value: not usable (seen on camera) */
int p_recording(void) { return st_recording(); }
int p_battery_bars(void) { return st_battery_bars(); }
void p_state_text(int what, char *d)
{
    d[0] = 0;
    switch (what) {
    case 0: { int m = st_mode(); d[0] = m == ST_MODE_P ? 'P' : m == ST_MODE_A ? 'A' : m == ST_MODE_S ? 'S' : m == ST_MODE_M ? 'M' : '-'; d[1] = 0; break; }
    case 1: st_fmt_shutter(d, st_tv_apex256()); break;
    case 2: st_fmt_aperture(d, st_av_apex256()); break;
    case 3: st_fmt_ev_thirds(d, st_ec_thirds()); break;
    case 4: if (st_recording()) st_fmt_hms(d, st_rec_seconds()); else { char *p = st_putu(d, (st_u32)st_shots_left()); *p = 0; } break;
    case 5: { st_rtc_t t; st_rtc_get(&t); char *p = d; int hh = ((u8 *)&t)[4], mm = ((u8 *)&t)[5]; (void)hh; (void)mm; *p = 0; break; }
    }
}
/* ---- screen ---- */
static u32 band[SCR_W * BAND_H] __attribute__((aligned(64)));   /* 138 KiB: the menu's band buffer; lent to HUD sprites while the menu is closed (ovl.c) */
u32 *nova_band(u32 *len) { *len = sizeof band; return band; }
void *p_scratch(u32 *len) { ovl_band_claim(); *len = sizeof band; return band; }
static void osd_flush(u32 fb, int y0, int h) { for (int y = y0; y < y0 + h; y++) dcache_clean((void *)(fb + (u32)y * OSD_STRIDE), SCR_W * 4); }
/* the buffer the LCD shows now (map/ui-osd-drawing.md): 0 if the firmware structures do not look as expected */
static u32 osd_front(void)
{
    u32 scr = p_peek32(0x3dc3058 + 0x2c); if (scr < 0x01000000u || scr >= 0x08000000u || (scr & 3)) return 0;
    u32 f = (p_peek16(scr + 0xe) == 1 ? p_peek32(scr + 0x10) : p_peek32(scr + 0x14)) & ~0x10000000u;
    return (f == OSD0 || f == OSD1) ? f : 0;
}
static u32 band_hash[SCR_H / BAND_H + 1], hash_front; static int hash_valid;
/* one menu frame, band by band (night 4). While NOVA owns the screen (disp_own) the swap funnel is frozen: the buffer F
 * on the scan-out is never a GPU target and never leaves the scan-out, so NOVA writes only F, only the bands that changed.
 * Without the display hooks (refused on this firmware) the old fallback: write both buffers every time. */
static void render(void)
{
    u32 tr0 = sys_ticks();
    u32 front = disp_front(), t0, td = 0, tp = 0, tf = 0, sent = 0;
    if (!front && disp_installed()) return;                              /* not owned (open refused / being handed back): draw nothing */
    ovl_band_claim();
    if (!front || front != hash_front) hash_valid = 0;
#ifdef NOVA_G80
    { static int was_evf = -1; int ev = p_peek8(0x01f5d0c8u + 0x24) != 0; if (ev != was_evf) { was_evf = ev; hash_valid = 0; } }   /* LCD <-> EVF: every band again */
#endif
    for (int y0 = 0, i = 0; y0 < SCR_H; y0 += BAND_H, i++) {
        t0 = sys_ticks();
        g_band(band, y0, BAND_H);
        menu_draw();
        u32 hs = front ? g_band_hash() : 0; td += sys_ticks() - t0;
        if (front && hash_valid && band_hash[i] == hs) continue;
        if (front) { disp_alive(); if (disp_front() != front) { hash_valid = 0; return; } }   /* handed back meanwhile (dead-man / watchdog): stop writing at once */
        band_hash[i] = hs; sent++; t0 = sys_ticks();
#ifdef NOVA_G80
        if (p_peek8(0x01f5d0c8u + 0x24)) {                               /* EVF on (S2 +0x24, as hud_style): the whole 1024x768 surface */
            int dy, dh;
            if (front) g_present_evf((u32 *)front, 0, OSD_STRIDE, &dy, &dh); else g_present_evf((u32 *)OSD0, (u32 *)OSD1, OSD_STRIDE, &dy, &dh);
            tp += sys_ticks() - t0; t0 = sys_ticks();
            for (int r = dy; r < dy + dh; r++) {
                if (front) dcache_clean((void *)(front + (u32)r * OSD_STRIDE), 1024 * 4);
                else { dcache_clean((void *)(OSD0 + (u32)r * OSD_STRIDE), 1024 * 4); dcache_clean((void *)(OSD1 + (u32)r * OSD_STRIDE), 1024 * 4); }
            }
            tf += sys_ticks() - t0; continue;
        }
#endif
        if (front) g_present((u32 *)front, 0, OSD_STRIDE, 0); else g_present((u32 *)OSD0, (u32 *)OSD1, OSD_STRIDE, 0);
        tp += sys_ticks() - t0; t0 = sys_ticks();
        if (front) osd_flush(front, y0, BAND_H); else { osd_flush(OSD0, y0, BAND_H); osd_flush(OSD1, y0, BAND_H); }
        tf += sys_ticks() - t0;
    }
    hash_front = front; hash_valid = front != 0;
    nova_diag.renders++; { u32 d = sys_ticks() - tr0; if (d > nova_diag.render_ms_max) nova_diag.render_ms_max = d; }
    S.frames++; S.t_draw = td; S.t_present = tp; S.t_flush = tf; S.bands_sent = sent; S.front = front;
}

static int file_load(const char *path, u8 *dst, u32 max)
{
    fs_file f; if (fs_open(&f, path, 2, 0)) return -1;
    u32 total = 0; while (total < max) { u32 want = max - total > 0x40000 ? 0x40000 : max - total; int n = fs_read(&f, dst + total, want); if (n <= 0) break; total += (u32)n; S.heartbeat = 0; disp_alive(); if ((u32)n < want) break; }
    fs_close(&f); return (int)total;
}
/* ---- USB mailbox (same protocol as the SD monitor, so live/mon.py and memtool.py keep working when NOVA runs alone) ---- */
typedef struct { u32 req, done, cmd, a[4], ret; } mailbox;
#define MB ((volatile mailbox *)0x3f180)
int nova_standalone;                       /* set when NOVA is the GX80LDR.BIN payload itself: it then owns the mailbox */
static void mailbox_service(void)
{
    if (!nova_standalone || MB->req == MB->done) return;
    u32 r = 0xffffffff;
    switch (MB->cmd) {
    case 1: r = ((u32 (*)(u32, u32, u32, u32))MB->a[0])(MB->a[1], MB->a[2], MB->a[3], 0); break;      /* call */
    case 5: r = (u32)file_load((const char *)MB->a[0], (u8 *)MB->a[1], MB->a[2]); break;              /* load a file */
    }
    MB->ret = r; MB->done = MB->req;
}
/* ---- start-up (slim phase 2, map/nova-slim-plan.md §C) ----
 * nova_entry runs in the loader's context (media task, right after the card mounts, possibly long before the UI is up):
 * it only clears BSS, copies .data, and creates NOVA's task. Everything else happens in the task once the firmware is up:
 *   1. wait until the camera is ready: UI app 1 (shooting screen), live-view memory mode 0x18, postboot1 resident (the swap
 *      funnel site 0x964408 holds its original bytes or our own branch), all of it stable for READY_STABLE_MS;
 *      DISP. held at any time during this wait = safe start (NOVA stays out, as when it is held at the entry);
 *   2. crash-loop breaker: a:\NOVA.RUN says "starting" if the previous start never reached "ready" -> this start is
 *      skipped (no hook, no patch, no setting applied; "skipped" is written so the next start runs normally);
 *   3. "starting" written, settings loaded (NOVA.CFG), key hook (original bytes checked) and features applied;
 *   4. "ready" written UP_SETTLE_MS after the bring-up finished with the HUD composing (b19; was READY_CONFIRM_MS = 10 s,
 *      so a normal power-off in between made the next start a false skip); stage READY still follows after 10 s.
 * The PC mailbox is served from the first moment (payload build), so a camera that never reaches step 1 stays reachable. */
#define READY_STABLE_MS 600
#define READY_CONFIRM_MS 10000
#define UP_SETTLE_MS     2000              /* b19: NOVA.RUN "ready" this long after the bring-up (features applied), once the HUD composed a frame */
#define UP_SETTLE_MAX_MS 5000              /* ... or this long after the bring-up without a composed frame */
static const char RUN_PATH[] = "a:\\NOVA.RUN";
static int boot_marker(void)               /* 1 = the previous start did not reach "ready", 2 = the previous start was skipped */
{
    char b[16]; int n = p_file_read(RUN_PATH, b, sizeof b - 1); if (n < 7) return 0;
    if (b[0] == 's' && b[1] == 'k' && b[2] == 'i' && b[3] == 'p') return 2;
    return n >= 8 && b[0] == 's' && b[1] == 't' && b[2] == 'a' && b[3] == 'r' && b[4] == 't' && b[5] == 'i' && b[6] == 'n' && b[7] == 'g';
}
static void boot_mark(const char *w) { int n = 0; while (w[n]) n++; p_file_write(RUN_PATH, w, (u32)n); }
static int fw_ready(void)
{
    if (st_ui_app() != 1 || p_peek32(0x03c5b1f4) != 0x18) return 0;
    u32 sw = p_peek32(0x964408);           /* postboot1 present: the funnel's original bytes, or our b.w after a warm restart */
    return sw == 0xb5704a40u || (sw & 0xd000f800u) == 0x9000f000u;   /* b18: B.W (T4) identity bits only: J1/J2 (hw2 bits 13/11) are
                                                                                 offset bits, a backward b.w (S=1, J1=J2=1) reads 0xb8xx */
}
#ifdef NOVA_G80
static int key_hook_site_ok(void) { return p_stale_own(KEY_SITE) || p_peek32(KEY_SITE) == 0xfed2f7ffu; }   /* bl 0x164f82, original */
#else
static int key_hook_site_ok(void) { return p_peek32(KEY_SITE) == 0xfed2f7ffu; }   /* bl 0x164f82, original */
#endif
int nova_running(void) { return nova_boot.stage >= NB_RUNNING && nova_boot.stage < NB_SKIPPED; }
int feat_boot_chip_pending(void);
static void boot_pump(void) { if (feat_boot_chip_pending()) {   /* b19: also before the HUD composes (installs it) */ for (int i = 0; i < 3; i++) { ovl_tick(sys_ticks()); boot_led_tick(sys_ticks()); dly_tsk(30); } } }   /* let the GUI task present a frame of the chip */
#ifdef NOVA_G80
/* port13 G80 bring-up breadcrumbs (debug): fixed RAM outside the image and the BSS (0x90fe00: above _end, below the
 * journal; never loaded, never cleared), cache-cleaned per write, so a power-switch restart after a crash keeps them and
 * the next (skipped) start's mailbox lets the PC read where the crashed start stopped.
 * [0] 'BCRB' [1] last step [2] ticks at it [3] WAIT polls [4] starts counted; [8..15] the previous start's [0..7].
 * (G80 RAM does not survive the power switch: [8..15] only helps across a card re-mount.) */
#define G80_NOJOURNAL 0                  /* port13 G80: journal on (mkg80 moves NJ_AT to 0x918000, above NOVA's _end, below the
                                            breadcrumbs 0x91f000); uh_run replays it at the next entry */
#define BC ((volatile u32 *)0x0091f000u)   /* above relocated NOVA (_end <= 0x91f000) */
static void bc_put(int i, u32 v) { BC[i] = v; __asm__ volatile("mcr p15, 0, %0, c7, c10, 1\n dsb" :: "r"((u32)&BC[i] & ~31u) : "memory"); }
static void bc_step(u32 s) { bc_put(2, sys_ticks()); bc_put(1, s); }
static void bc_entry(void)
{
    u32 n = BC[0] == 0x42524342u ? BC[4] + 1 : 1;
    for (int i = 0; i < 8; i++) bc_put(8 + i, BC[i]);
    for (int i = 0; i < 8; i++) bc_put(i, 0);
    bc_put(0, 0x42524342u); bc_put(4, n);
}
#else
#define bc_put(i, v) ((void)0)
#define bc_step(s) ((void)0)
#define bc_entry() ((void)0)
#define G80_NOJOURNAL 0
#endif
static void nova_bringup(int first)
{
    nova_boot.stage = NB_INIT; nova_boot.t_init = sys_ticks(); boot_led(NB_INIT);
#ifdef NOVA_G80
    { extern int nova_unhooked; bc_put(5, (u32)nova_unhooked); }
#ifdef NOVA_G80
    { extern u32 nova_s1_unhooked; bc_put(6, nova_s1_unhooked); }                                 /* restored by the stage 1 before the load */
#endif                                  /* journal entries undone at this entry (uh_run) */
#endif
    bc_step(1); if (first) { g_init(band); bc_step(2); g_band(band, 0, BAND_H); bc_step(3); feat_init(); bc_step(4); pages_init(); } bc_step(5);
    boot_progress(1); bc_step(6); boot_pump(); bc_step(7);                                       /* the start-up chip appears (settings are known now) */
    q_head = q_tail = 0; S.open = 0; S.heartbeat = 0; menu_close(); bc_step(8);
    nova_block_flip = 0; inject_mask = 0; wait_release = 0; hold_scans = 0; replay_scans = 0; combo_fired = 0;   /* nothing stale after a warm restart */
    hud_suspend(0); bc_step(9); hud_recheck(); bc_step(10); disp_reset(); bc_step(11);                        /* night 4: a warm restart never leaves the screen frozen */
    if (!first) { extern void can_lease_forget(void); lease_forget(); can_lease_forget(); }
    bc_step(12); if (key_hook_site_ok()) { bc_step(13); S.hook_ok = (u32)install_key_hook(); }        /* original bytes checked (also after a warm restart) */
    else if (!first && (p_peek16(KEY_SITE) & 0xf800) == 0xf000) S.hook_ok = 1;   /* our own bl survived a warm restart */
#ifdef NOVA_G80
    p_touch_enable(0);                                                   /* restores a stale touch hook (RAM kept over power-off) */
#endif
    bc_step(14); boot_progress(2); boot_pump(); bc_step(15);
    nova_boot.stage = NB_RUNNING; nova_boot.t_running = sys_ticks();
    if (first) feat_boot_apply(); bc_step(16);                                        /* settings from NOVA.CFG (feat.c: what is and is not re-applied) */
    boot_progress(3); boot_led(NB_RUNNING); bc_step(17);                             /* done: "NOVA ready" chip, LED on for 0.6 s */
}
static void nova_task(u32 exinf)
{
    int first = (int)exinf;
    nova_boot.stage = NB_WAIT; nova_boot.t_task = sys_ticks(); boot_led(NB_WAIT);
    u32 stable_since = 0, disp_since = 0;
    for (;;) {                                                           /* 1. wait for the firmware */
        S.loops++; S.heartbeat = 0; mailbox_service(); nova_boot.polls++; bc_put(3, nova_boot.polls);
        u32 t = sys_ticks();
        S.raw_keys_boot = p_peek32(0x01fc88bc);                          /* safe start: DISP. held for 1 s while NOVA waits */
        if (S.raw_keys_boot & K_DISP) { if (!disp_since) disp_since = t ? t : 1; if (t - disp_since >= 1000) { nova_boot.safe = 1; nova_boot.stage = NB_SAFE; boot_led(NB_SAFE); break; } }
        else disp_since = 0;
        if (fw_ready()) { if (!stable_since) stable_since = t ? t : 1; if (t - stable_since >= READY_STABLE_MS) break; }
        else stable_since = 0;
        boot_led_tick(t); dly_tsk(20);
    }
    nova_boot.t_lv = sys_ticks();
    if (nova_boot.stage != NB_SAFE) {
        bc_step(0x20); int mk = first ? boot_marker() : 0; bc_step(0x21);
        if (mk == 1) {                                                   /* 2. the previous start never got to "ready" */
            boot_mark("skipped\n"); nova_boot.skipped = 1; nova_boot.stage = NB_SKIPPED; boot_led(NB_SKIPPED);
        } else {
            if (first) boot_mark("starting\n"); bc_step(0x22);
            nova_bringup(first); bc_step(18);                                        /* 3. */
            if (mk == 2) feat_note(tr("NOVA skipped one start (safety)"), 9000);
        }
    }
    if (!nova_running()) { for (;;) { S.loops++; S.heartbeat = 0; mailbox_service(); boot_led_tick(sys_ticks()); dly_tsk(50); } }   /* skipped / safe start: PC mailbox only */
    u32 last_draw = 0; int was_open = 0, dirty = 1; int up_marked = 0; u32 up_p0 = hud_get_stats()->presents, up_t0 = sys_ticks();   /* b19: bring-up done (features applied) */
    for (;;) {
        S.loops++; S.heartbeat = 0; mailbox_service(); { extern void step_max(int, u32); u32 tu = sys_ticks(); ucam_poll(); step_max(6, tu); } (void)nova_fs_ok();   /* b20: tracks recording ends for the file gate */          /* USB webcam: host commands, deferred stop (map/webcam.md) */
        u32 now = sys_ticks();
        /* 4. b19: the start counts as good once bring-up is over and the main loop has run UP_SETTLE_MS with the HUD composing
         * (or UP_SETTLE_MAX_MS without it, e.g. a start in playback): a crash-loop can only come from the bring-up (hooks
         * going in), and a normal power-off between RUNNING and the old 10 s READY made every second start a false skip. */
        if (first && !up_marked && now - up_t0 >= UP_SETTLE_MS &&
            (hud_get_stats()->presents != up_p0 || now - up_t0 >= UP_SETTLE_MAX_MS)) { boot_mark("ready\n"); up_marked = 1; }
        if (nova_boot.stage == NB_RUNNING && now - nova_boot.t_running >= READY_CONFIRM_MS) {   /* stage READY (diagnostics) 10 s after RUNNING */
            nova_boot.stage = NB_READY; nova_boot.t_ready = now; boot_led(NB_READY); }
        boot_led_tick(now);
#ifdef NOVA_G80
        if (q_tail != q_head && S.open) g80_keep_awake(now);
#endif
        while (q_tail != q_head) {
            u32 k = q_keys[q_tail % QN]; q_tail++;
            if (k == 0x80000000u) { menu_open(); dirty = 1; continue; }
            if (k == 0x80000001u) { menu_open_classic(); dirty = 1; continue; }   /* S9: held MENU while the S9 style is on */
#ifdef NOVA_G80
            if (k == 0x80000002u) { menu_open_classic(); menu_ask((item *)ask_item); ask_item = 0; dirty = 1; continue; }
#endif
            if (k & 0x40000000u) { menu_touch((int)((k >> 12) & 0xfff), (int)(k & 0xfff), (int)((k >> 24) & 3)); dirty = 1; continue; }
            menu_key(k, S.raw_keys); dirty = 1;
        }
        if (s9_native_poll(now)) { menu_open(); S.open = 1; dirty = 1; }   /* S9: a firmware screen opened from the S9 menu has ended */
        if (S.open && !menu_is_open()) { S.open = 0; }                 /* closed from inside the menu */
        if (!S.open && menu_is_open()) menu_close();                  /* the key hook gave the buttons back (e.g. we were frozen in playback): do not leave a dead menu on screen */
        { extern void step_max(int, u32); u32 tt = sys_ticks(); feat_tick(now, menu_is_open()); step_max(7, tt); }
        /* Menu open / close (night 4, map/display-ownership.md §3). The camera menu is no longer opened behind NOVA
         * ("backdrop") and the present is no longer held:
         * open:  disp_own() freezes the swap funnel (the buffer on the scan-out stays there and the GPU never renders into
         *        it again), masks the overlay planes (histogram layer etc.) at the visibility applier, then NOVA draws.
         * close: disp_release(): a full firmware repaint is requested; at the next present the GUI task lets exactly that
         *        swap through (a complete firmware frame), copies it into NOVA's old buffer and restores the visibility.
         * S9 hand-over to a firmware screen: same, released at the first present after the app changed. */
        int app = st_ui_app(); static int last_app = -1;
        if (app != last_app) { diag(EV_APP, app); last_app = app; }
        if (menu_is_open() && !was_open) {
            nova_diag.opens++; diag(EV_OPEN, 0);
            ovl_menu(1); can_lease(1);                                  /* label slots 1..4 from pool 3 while open (refused while recording) */
            if (ovl_init()) { if (disp_own()) diag(EV_HOLD_ON, 0); }
            hash_valid = 0; dirty = 1;
        }
        if (!menu_is_open() && was_open) {                              /* give the screen back */
            nova_diag.closes++; diag(EV_CLOSE, 0); was_open = 0;
            int ho = s9_native_active();
            disp_release(ho ? DISP_REL_HANDOVER : DISP_REL_CLOSE, app);
            if (!ho && disp_owned()) p_ui_call(FW_REDRAW | 1, 0, 0, 0, 0);   /* the firmware repaints its whole screen: its next present is complete */
            ovl_menu(0); can_lease(0); hash_valid = 0; diag(EV_CLEARED, ho);
        }
        disp_poll(now);
        if (menu_is_open()) {
            static int first_done;
            if (!was_open) first_done = 0;
            if (disp_installed() && !disp_front() && disp_own()) { hash_valid = 0; dirty = 1; }   /* re-own (handed back by the dead-man / open refused) */
#ifdef NOVA_G80
            { static int evf_seen = -1; int ev = p_peek8(0x01f5d0c8u + 0x24) != 0;     /* issue #5: LCD <-> EVF with the menu open: draw for the new */
              if (ev != evf_seen) { if (evf_seen >= 0) dirty = 1; evf_seen = ev; } }  /* screen at once (it showed the other screen's frame up to 1 s) */
#endif
            if (dirty || menu_animating() || now - last_draw >= 1000u) {
                if (now - last_draw >= 1000u) hash_valid = 0;
                { extern void step_max(int, u32); u32 tr = sys_ticks(); menu_tick(now); render(); step_max(0, tr); } last_draw = now; dirty = 0; S.last_draw_ms = sys_ticks() - now;
                if (!first_done) { first_done = 1; u32 d = sys_ticks() - now; nova_diag.first_ms_last = d; if (d > nova_diag.first_ms_max) nova_diag.first_ms_max = d; diag(EV_FIRST_FRAME, d); }
            }
            was_open = 1; dly_tsk(16);
        } else {
            if (!disp_owned()) ovl_tick(now);                           /* HUD elements once the screen is the firmware's again */
            dly_tsk(30);
        }
    }
}
/* port13: wrong firmware (fwid.h). Nothing of NOVA is installed; the task only serves the PC mailbox's raw call command
 * (the PC passes absolute addresses for the firmware it sees). Firmware calls: dly_tsk only (0x2e53c, identical in v1.2
 * and v1.3, like acre_tsk 0x2cc70 and sys_ticks 0x325e8 used by nova_entry). No file, no drawing, no LED. */
static void nova_inert_task(u32 exinf)
{
    (void)exinf;
    for (;;) {
        S.loops++;
        if (nova_standalone && MB->req != MB->done) {
            u32 r = 0xfffffffeu;
            if (MB->cmd == 1) r = ((u32 (*)(u32, u32, u32, u32))MB->a[0])(MB->a[1], MB->a[2], MB->a[3], 0);
            MB->ret = r; MB->done = MB->req;
        }
        dly_tsk(50);
    }
}
static u8 nova_stack[0x6000] __attribute__((aligned(8)));   /* b25: 24 KiB (was 32): the deepest use seen on the camera was 7.3 KiB (dumps/b4_hw/stack_e34.bin, file system path); the 8 KiB go to the language block */
static T_CTSK ck;
static int task_alive(void)
{
    if (S.magic != MAGIC || S.task_id - 1 >= 219) return 0;
    const u32 *tcb = (const u32 *)(0x01d004b4 + (S.task_id - 1) * 0x144);
    return tcb[0] == 0x54485244 && (tcb[0xd8 / 4] == (u32)nova_task || tcb[0xd8 / 4] == (u32)nova_inert_task);
}
/* a word inside the loaded file: it reads 'LOAD' only right after the loader (or the PC) copied the file into RAM */
__attribute__((section(".loadmark"), used)) volatile u32 nova_loadmark = 0x44414f4cu;
u32 nova_s1_unhooked;                       /* port13 G80: journal sites the stage 1 restored before loading this build (-1: no valid journal) */
int nova_unhooked;                         /* b18: sites restored by uh_run() at this entry (-1: a journalled NOVA was alive) */
__attribute__((section(".text.entry"))) int nova_entry(void *arg)
{
    (void)arg;
#ifdef NOVA_G80
    {   /* port13 G80: put back the firmware program data that the stage 1 (src/g80_stage1.S, at 0x800000) overwrote */
        extern const unsigned char g80_s1_orig[]; extern const unsigned int g80_s1_len;
        for (unsigned int i = 0; i < g80_s1_len; i++) ((volatile unsigned char *)0x800000u)[i] = g80_s1_orig[i];
        for (unsigned int p = 0x800000u; p < 0x800000u + g80_s1_len; p += 32) __asm__ volatile("mcr p15, 0, %0, c7, c10, 1" :: "r"(p) : "memory");
        __asm__ volatile("dsb" ::: "memory");
    }
#endif
    int fresh = nova_loadmark == 0x44414f4cu; nova_loadmark = 0;
    if (task_alive()) return 1;                                         /* card re-inserted: the loader copied the file again;
                                                                           live .data / BSS sit outside the file image (nova.ld) */
    if ((*(volatile u32 *)0x01fc88bc) & K_DISP) return -100;            /* safe start: hold DISP. while the card mounts (also checked
                                                                           later, while NOVA waits for the camera: see nova_task) */
    bc_entry(); int first = fresh || S.magic != MAGIC;
    int fw = fwid_detect();                                             /* port13: built for NOVA_FW; anything else -> inert */
    /* b18: power-switch restart: RAM (and every patch of the previous NOVA instance) survived, its task did not. Put the
     * firmware back before anything else (unhook.h): with the card dispatcher this already happened before the load;
     * as a direct GX80LDR.BIN payload (or PC load) the loader's copy may already have overwritten the old code that the
     * firmware's tasks still branch into (that window cannot be closed here: use the dispatcher card). */
#ifdef NOVA_G80
    u32 s1u = uh_journal_valid((volatile nj_hdr *)NJ_AT, NJ_CAP) ? ((volatile nj_hdr *)NJ_AT)->rsv : 0xffffffffu;   /* sites the stage 1 restored before the load */
#endif
    int uh = fw == NOVA_FW ? uh_run(fw) : 0;
    if (first) {
        extern u32 __bss_start[], __bss_end[], __data_start[], __data_end[], __data_load[];
        for (u32 *p = __bss_start; p < __bss_end; p++) *p = 0;          /* word-wise: ~0.5 ms */
        for (u32 *p = __data_start, *q = __data_load; p < __data_end; ) *p++ = *q++;
        extern const u32 nova_is_payload; nova_standalone = (int)nova_is_payload;
        if (nova_standalone) { for (volatile u32 *q = (volatile u32 *)0x3f140; q < (volatile u32 *)0x3f1c0; q++) *q = 0; *(volatile u32 *)0x3f140 = 0x4d4f4f44u; }
        S.magic = MAGIC; S.version = 2;
    }
    nova_boot.magic = 0x544f4f42u; nova_boot.stage = NB_ENTRY; nova_boot.t_entry = sys_ticks();
    nova_unhooked = uh;
#ifdef NOVA_G80
    { extern u32 nova_s1_unhooked; nova_s1_unhooked = s1u; }
#endif
    nova_boot.flags = (nova_boot.flags & ~0xff00u) | ((u32)fw << 8);
    ck.tskatr = TA_ACT; ck.exinf = (u32)first; ck.task = nova_task; ck.itskpri = 150; ck.stksz = sizeof nova_stack; ck.stk = nova_stack;
    if (fw != NOVA_FW) { nova_boot.stage = NB_WRONGFW; nova_boot.why = 0x46570000u | (u32)fw; ck.task = nova_inert_task; }
    int id = acre_tsk(&ck); S.task_id = (u32)id;
    if (fw == NOVA_FW && id > 0 && id <= 219 && !G80_NOJOURNAL) {                         /* b18: a new journal, owned by this task */
        volatile nj_hdr *j = (volatile nj_hdr *)NJ_AT;
        j->n = 0; j->overflow = 0; j->rsv = 0; j->gen++; j->tcb = 0x01d004b4u + ((u32)id - 1) * 0x144u; j->task_fn = (u32)nova_task;
        j->inv = ~NJ_MAGIC; j->magic = NJ_MAGIC; nj_on = 1;
    }
    return id;                                                          /* nothing else here: no hook, no file, no patch */
}
