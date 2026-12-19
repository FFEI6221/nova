/* opengate.h: G80 open gate state for the tag, toasts and menu diagram (opengate.c) */
#pragma once
#ifdef NOVA_G80
enum { OGW_OK = 0, OGW_REC, OGW_4KPHOTO, OGW_COMBO };    /* og_info why: ok, Rec Quality / Format, 4K Photo, combination */
typedef struct { int set, why, asp, area, used, fps, x2, sw, sh, fw, fh; } og_info_t;
extern int og_area;                                       /* Image Area: 0 Auto, 1 Crop, 2 Full Sensor */
int og_info(int asp, int area, og_info_t *o);             /* asp < 0: the live settings */
int og_text(const og_info_t *o, char *l1, char *l2, int u);   /* l1, l2 >= 64 bytes; 1 = amber */
void og_diagram(int x, int y, int w, int h, const og_info_t *o);   /* gfx: sensor, recorded area, native 4K */
#endif
