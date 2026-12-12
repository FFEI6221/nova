/* model_ui.c -- per-model menu policy (owner rule, 12 Dec 2026): on a model where a feature does not work, its row is
 * hidden (FL_MHIDE); where it is ported but not yet verified on that model's hardware, the row carries an "UNTESTED" tag
 * (FL_UNTESTED). The menu tables stay shared by every model: the flags are set once at menu start, by label. */
#include "menu.h"

#ifdef NOVA_G80
static const char *const HIDE[] = {
    "4K 24p", "4K bitrate (experimental)", "Open gate", "Ultraviolet",          /* sensor readout / encoder tables not ported */
    "Cinelike D / V in Photo Style",                                          /* refused on G80 (pointer rewrite range); the G80 has Cinelike built in */
    "USB webcam", "Webcam: camera HUD (experimental)",                        /* usbcam not ported */
    "Camera menu theme",                                                      /* theme2 tables / layout sites not ported yet */
    "Save / restore camera settings",                                         /* g9_camset refused on G80 (settings block layout) */
};
static const char *const UNTESTED[] = {
    "Min. shutter speed", "ISO Auto max. (video)", "Exposure offset adjust", "Exposure comp. in M",
    "Tone tuner", "Colour mixer", "Hue per colour", "WB warmth", "WB tint", "Film WB", "Look colour", "Apply instantly",
    "Texture (video / live)", "L.Monochrome D in Photo Style", "Synchro Scan", "Auto level control off",
    "Red frame while recording", "WB / style while recording", "Night mode", "NOVA Fn",
    "Lock DISP.", "Lock cursor keys", "Lock dials", "AF point scope", "Frame guide", "Safe area", "Screenshot",
    "Check file", "Delete file",
};
#define N_HIDE (sizeof HIDE / sizeof HIDE[0])
#define N_UNTESTED (sizeof UNTESTED / sizeof UNTESTED[0])
#else
static const char *const HIDE[1] = { 0 }, *const UNTESTED[1] = { 0 };
#define N_HIDE 0u
#define N_UNTESTED 0u
#endif

static int eq(const char *a, const char *b) { if (!a || !b) return 0; while (*a && *a == *b) { a++; b++; } return *a == *b; }
static int in(const char *l, const char *const *t, unsigned n) { for (unsigned i = 0; i < n; i++) if (eq(l, t[i])) return 1; return 0; }

static void walk(const page *p, int depth)
{
    if (!p || depth > 6) return;
    for (int i = 0; i < p->n; i++) {
        item *it = &p->items[i];
        if (it->type != IT_HEADER) {
            if (in(it->label, HIDE, N_HIDE)) it->flags |= FL_MHIDE;
            else if (in(it->label, UNTESTED, N_UNTESTED)) it->flags |= FL_UNTESTED;
        }
        if (it->type == IT_SUB && it->sub && !(it->flags & FL_MHIDE)) walk(it->sub, depth + 1);
    }
}
void model_ui_apply(const page *const *tabs, int n) { if (!N_HIDE && !N_UNTESTED) return; for (int i = 0; i < n; i++) walk(tabs[i], 0); }
