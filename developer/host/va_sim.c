/* va_sim.c -- what the monitor shows with View Assist, for README screenshots (29 Dec 2026).
 * usage: va_sim NOVALUTS.BIN <view LUT name part> in.ppm(640x480, display-referred sRGB) out_view.ppm out_full.ppm [out_vlog.ppm]
 *   1. the recorded picture: V-Log L (709 colour) = the V-Log L code value per RGB channel of the scene (sRGB decoded to
 *      linear; exposed as NOVA asks, -1 2/3 EV, so 18 % grey lands on V-Log's 42 %),
 *   2. out_view: View Assist as feat.c va_build reduces the view LUT: 16-knot tone curve per channel from the LUT's
 *      neutral axis, then one chroma gain (Q6) around mid tones; hue changes of the LUT are dropped, as on the camera,
 *   3. out_full: the same view LUT applied whole (trilinear, lutc.c), i.e. what the LUT gives in post,
 *   4. out_vlog (optional): the V-Log L film as the screen shows it without View Assist: the V-Log record output (no lift)
 *      through the built-in V-Gamut table (vlogluts.h), as feat.c sends it to the hardware.
 * Build: cc -O2 -o host/va_sim host/va_sim.c src/lutc.c -lm */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "../src/lutc.h"
#include "../src/vlogluts.h"
#define LUT_REC 2212
static int clamp8(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }
static void apply_ycc(const lu8 *t, int y, int cb, int cr, int *oy, int *ob, int *orr) { lut9_apply_ycc(t, y, cb, cr, oy, ob, orr); }
static void va_rgb(const lu8 *t, int y, int cb, int cr, int rgb[3])   /* feat.c va_rgb */
{
    int oy, ob, orr; apply_ycc(t, y, cb, cr, &oy, &ob, &orr); ob -= 128; orr -= 128;
    rgb[0] = clamp8(oy + ((359 * orr) >> 8)); rgb[1] = clamp8(oy - ((88 * ob + 183 * orr) >> 8)); rgb[2] = clamp8(oy + ((454 * ob) >> 8));
}
static const unsigned char VA_LOG2[16] = { 2, 2, 3, 3, 3, 3, 3, 4, 4, 4, 4, 4, 5, 5, 5, 5 };
static int curve[3][257], va_sat;
static void va_build(const lu8 *t)                                      /* feat.c va_build, knots expanded to a 0..256 curve */
{
    for (int ch = 0; ch < 3; ch++) {
        int x = 0, prev = 0, kx[17] = {0}, ky[17] = {0};
        for (int k = 0; k < 16; k++) {
            int lg = VA_LOG2[k], rgb[3]; x += 1 << lg;
            va_rgb(t, x > 255 ? 255 : x, 128, 128, rgb);
            int out = x >= 256 ? rgb[ch] * 256 / 255 : rgb[ch], inc = out - prev; if (inc < 0) inc = 0; prev += inc;
            kx[k + 1] = x; ky[k + 1] = prev;
        }
        for (int k = 0; k < 16; k++) for (int i = kx[k]; i <= kx[k + 1]; i++) curve[ch][i] = ky[k] + (ky[k + 1] - ky[k]) * (i - kx[k]) / (kx[k + 1] - kx[k]);
    }
    int acc = 0, n = 0; static const short YS[3] = { 80, 128, 176 }, DB[4] = { 40, -40, 0, 0 }, DR[4] = { 0, 0, 40, -40 };
    for (int i = 0; i < 3; i++) {
        int y = YS[i], lo[3], hi[3], ny, nb, nr; va_rgb(t, y - 16, 128, 128, lo); va_rgb(t, y + 16, 128, 128, hi);
        int slope = ((lo[0] + lo[1] + lo[2]) - (hi[0] + hi[1] + hi[2])) * -64 / (3 * 32); if (slope < 16) slope = 16;
        apply_ycc(t, y, 128, 128, &ny, &nb, &nr);
        for (int d = 0; d < 4; d++) { int oy, ob, orr; apply_ycc(t, y, 128 + DB[d], 128 + DR[d], &oy, &ob, &orr);
            int db = ob - nb, dr = orr - nr, m = (db < 0 ? -db : db) + (dr < 0 ? -dr : dr); acc += m * 64 * 64 / (40 * slope); n++; }
    }
    va_sat = n ? acc / n : 0x40; if (va_sat < 0) va_sat = 0; if (va_sat > 160) va_sat = 160;
}
static double vlog(double x) { return x < 0.01 ? 5.6 * x + 0.125 : 0.241514 * log10(x + 0.00873) + 0.598206; }
static double lin(double c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
static void ycc(int r, int g, int b, int *y, int *cb, int *cr)          /* full-range BT.601, as the camera's LUT path */
{ *y = clamp8((77 * r + 150 * g + 29 * b + 128) >> 8); *cb = clamp8(128 + ((-43 * r - 85 * g + 128 * b + 128) >> 8)); *cr = clamp8(128 + ((128 * r - 107 * g - 21 * b + 128) >> 8)); }
static void rgb_of(int y, int cb, int cr, int *r, int *g, int *b)
{ cb -= 128; cr -= 128; *r = clamp8(y + ((359 * cr) >> 8)); *g = clamp8(y - ((88 * cb + 183 * cr) >> 8)); *b = clamp8(y + ((454 * cb) >> 8)); }
int main(int argc, char **argv)
{
    if (argc < 6) { fprintf(stderr, "usage: va_sim NOVALUTS.BIN name in.ppm out_view.ppm out_full.ppm\n"); return 2; }
    FILE *f = fopen(argv[1], "rb"); unsigned char hd[8], rec[LUT_REC]; lu8 tab[LUT9_BYTES]; int found = 0;
    if (!f || fread(hd, 1, 8, f) != 8 || memcmp(hd, "NLUT", 4)) { fprintf(stderr, "no pack\n"); return 1; }
    for (int i = 0, n = hd[4] | hd[5] << 8; i < n && !found; i++) { if (fread(rec, 1, LUT_REC, f) != LUT_REC) break; char nm[21]; memcpy(nm, rec, 20); nm[20] = 0;
        if (strstr(nm, argv[2])) { memcpy(tab, rec + 24, LUT9_BYTES); found = 1; printf("view LUT: %s\n", nm); } }
    fclose(f); if (!found) { fprintf(stderr, "LUT not found\n"); return 1; }
    va_build(tab); printf("va_sat %d (Q6, 64 = unchanged)\n", va_sat);
    FILE *in = fopen(argv[3], "rb"); char m[3]; int w, h, mx; if (!in || fscanf(in, "%2s %d %d %d", m, &w, &h, &mx) != 4) return 1; fgetc(in);
    unsigned char *px = malloc((size_t)w * h * 3), *ov = malloc((size_t)w * h * 3), *of = malloc((size_t)w * h * 3), *og = malloc((size_t)w * h * 3);
    if (fread(px, 1, (size_t)w * h * 3, in) != (size_t)w * h * 3) return 1; fclose(in);
    for (int i = 0; i < w * h; i++) {
        int c[3]; for (int k = 0; k < 3; k++) c[k] = clamp8((int)lround(vlog(lin(px[3 * i + k] / 255.0)) * 255.0));   /* recorded V-Log code */
        int r = curve[0][c[0]], g = curve[1][c[1]], b = curve[2][c[2]], y, cb, cr;                                  /* View Assist */
        ycc(clamp8(r), clamp8(g), clamp8(b), &y, &cb, &cr); cb = clamp8(128 + (cb - 128) * va_sat / 64); cr = clamp8(128 + (cr - 128) * va_sat / 64);
        rgb_of(y, cb, cr, &r, &g, &b); ov[3 * i] = (unsigned char)r; ov[3 * i + 1] = (unsigned char)g; ov[3 * i + 2] = (unsigned char)b;
        { int q[3], gy, gb, gr; for (int k = 0; k < 3; k++) q[k] = clamp8((c[k] * 255 - 32 * 255) / (int)(0.875 * 255));   /* record domain: no lift */
          ycc(q[0], q[1], q[2], &gy, &gb, &gr); va_rgb(vlog_lut[VLOG_VGO], gy, gb, gr, q); for (int k = 0; k < 3; k++) og[3 * i + k] = (unsigned char)q[k]; }
        ycc(c[0], c[1], c[2], &y, &cb, &cr); va_rgb(tab, y, cb, cr, c); of[3 * i] = (unsigned char)c[0]; of[3 * i + 1] = (unsigned char)c[1]; of[3 * i + 2] = (unsigned char)c[2];
    }
    for (int o = 0; o < 3 && 4 + o < argc; o++) { FILE *q = fopen(argv[4 + o], "wb"); fprintf(q, "P6\n%d %d\n255\n", w, h); fwrite(o == 2 ? og : o ? of : ov, 1, (size_t)w * h * 3, q); fclose(q); }
    return 0;
}
