/* g80_stubs.c -- PC simulator, G80 build only (-DNOVA_G80): stand-ins for the camera-side G80 functions the menu sources
 * call (fw.c, expo.c, native.c, g9_*.c are not part of the simulator). Values are those of an idle camera in Creative
 * Video: no card events, no recording, Synchro Scan and shutter angle off. Used by host/readme_shots.py --g80. */
#include "../src/menu.h"
#include "../src/g9_ae.h"

int c24_fix_extra, c24_fix_fhd;
int (*volatile fn_slot_hook)(int, int);
void g9_ae_get_diag(g9_ae_diag *d) { char *p = (char *)d; for (unsigned i = 0; i < sizeof *d; i++) p[i] = 0; }
int g9_fn_queue(int id, int pressed) { (void)id; (void)pressed; return 0; }
int g9_va_active(void) { return 0; }
int g9_va_apply(const u32 *w33, int sat_q6) { (void)w33; (void)sat_q6; return 0; }
void g9_va_poll(void) { }
int g9cs_current_crc(int with_slots, u32 *crc) { (void)with_slots; if (crc) *crc = 0; return -1; }
u32 g9cs_file_crc(int slot) { (void)slot; return 0; }
int g9cs_restore(int slot, int with_slots) { (void)slot; (void)with_slots; return -1; }
volatile u32 nova_card_events;
int nova_fs_ok(void) { return 1; }
void nova_request_ask(void *it) { (void)it; }
int nv_fn_slot(void) { return 0; }
int p_card_has(const char *path) { (void)path; return 0; }
int p_card_nova_ver(void) { return 0; }
int p_keeper_cleanup(void) { return 0; }
void p_keeper_init(void) { }
int p_keeper_loader(void) { return 0; }
int p_keeper_nova(void) { return 0; }
int p_keeper_prep_add(const char *path, int user) { (void)path; (void)user; return -1; }
int p_keeper_prep_begin(void) { return -1; }
int p_keeper_prep_end(void) { return -1; }
int p_keeper_prepared(void) { return 0; }
int p_keeper_prepared_ok(void) { return 0; }
int p_keeper_update(void) { return 0; }
int p_keeper_write(const char *path, const void *src, u32 len) { (void)path; (void)src; (void)len; return -1; }
int p_keeper_write2(const char *path, const void *a, u32 an, const void *b, u32 bn) { (void)path; (void)a; (void)an; (void)b; (void)bn; return -1; }
int p_keeper_write_prepared(int *lost) { if (lost) *lost = 0; return -1; }
u32 p_nova_ver(void) { return 0; }
int p_playback(void) { return 0; }
int p_shoot_lv(void) { return 1; }
int p_stale_own(u32 a) { (void)a; return 0; }
int sg_ec_rev, sg_ec_wheel, sg_menu_on;
extern int sim_sg_md, sim_sg_iso, sim_sg_ec;                        /* sim.c scene J3: the Smooth ISO readout */
int sg_hud(int *iso, int *ec, int *lim) { *iso = sim_sg_iso; *ec = sim_sg_ec; *lim = 0; return sim_sg_md; }
void sg_poll(void) { }
void sg_set_aspeed(int n) { (void)n; }
void sg_set_ecmax(i32 ev) { (void)ev; }
void sg_set_glide(i32 ms) { (void)ms; }
void sg_set_max(i32 g) { (void)g; }
int sh_ang, sh_ai = 3, ss_flk;
u32 sh_a10_of(int i) { static const u32 a[] = { 450, 900, 1440, 1800, 2700, 3600 }; return i >= 0 && i < 6 ? a[i] : 1800; }
u32 sh_angle10(void) { return 1800; }
u32 sh_angle_hz(void) { return 0; }
u32 sh_fps100(void) { return 2500; }
u32 sscan_flk_base(void) { return 0; }
u32 sscan_hz_now(void) { return 0; }
int sscan_locked(void) { return 0; }
u32 sscan_need_hz(void) { return 0; }
