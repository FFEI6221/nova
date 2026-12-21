# GX80: changes from the G80 work that are untested on a GX80

The G80 port (branch `port/signature-resolver`) shares one codebase with the GX80. Most G80 code sits behind
`#ifdef NOVA_G80` and is not in a GX80 build at all. The changes below are not behind it: they reach every GX80
build, and **none of them has run on a GX80** (no GX80 body available). They are general NOVA usability changes,
each made and checked on a G80.

Method: the GX80 sources of upstream `main` (a9cc1b0) and of this branch were preprocessed the way the GX80
build compiles them (`-DNOVA_FW=12`, no `NOVA_G80`) and diffed, so G80-only code drops out of the comparison.

## What a GX80 user will notice

| Area | Change | Where |
|---|---|---|
| Toasts | A long message wraps onto two lines instead of being cut (NOVA menu and S9-style menu) | `ui.c` `ui_split2`, `s9menu.c` |
| Menu scroll | The Live LUT long list no longer stalls half way while scrolling (spring step clamped) | `ui.c`, `menu.c` |
| Menu tags | No "NEW" tag on Frame guide, Outside the frame, Safe area | `pages.c` |
| HUD pill | The status pill no longer shows "no limit" | `feat.c` |
| Frame guide | Drawn in finer dashes (20 / 16 pieces instead of 10 / 8); the safe area uses shorter pieces and sits inside the frame guide (16:9 + 9:16: inside the 16:9); help text updated | `ovl.c`, `pages.c` |
| Red recording frame | Drawn over the camera's own pixels too | `ovl.c`, `hud.c` |
| Hidden quality | Choosing a normal Rec Quality in the camera menu (within 3 s of the menu) ends Hidden quality | `feat.c` `vq_release` |
| 24p / audio repair | The last clip is checked at start; the repair waits for the shooting screen (no 30 s give-up); the toast names only the file and says "Clip audio repaired" for the audio repair | `expo.c`, `feat.c` |
| Synchro Scan | Stays applied when the Tv value is within ±42 of the anchor instead of only on an exact match | `expo.c` |
| NOVA Fn | NOVA puts its Fn assignment back if the camera resets the button (for example after a recording) | `native.c`, `g9menu.c` |
| Start guard | Note reworded: "NOVA skipped one start (safety)" | `fw.c` |
| USB webcam | The stream header gains an OSD stride field and a flag bit: the PC webcam app must be the matching version | `usbcam.c`, `usbcam.h` |

Compiled in but inert on GX80: the per-model row policy (`model_ui.c`: no hidden / UNTESTED / SOON rows on GX80),
the Rec Quality list (`natmenu.c`, G80 only), front-dial paging in the S9 menu (G80 key bits).

## Test checklist for a GX80 tester

1. Open the NOVA menu, scroll the Live LUT list to the end and back: smooth, no stall.
2. Trigger a long toast (for example change a look with a long name): two lines, readable.
3. Frame guide on (each ratio), Outside the frame on, Safe area on: dashes even, safe area inside the guide.
4. Record a short clip with the red recording frame on: frame visible over the whole picture, gone after stop.
5. Hidden quality: select one, then pick a normal Rec Quality in the camera menu: Hidden quality ends.
6. 24p clip with the audio repair: toast after stop names the file; clip plays in camera.
7. Synchro Scan in Creative Video: turn the Tv dial a little: the override stays.
8. Assign NOVA Fn, record a clip: the button still opens NOVA.
9. USB webcam with the PC app from this branch: picture and HUD.

## Memory: no headroom left

| GX80 v1.2 release `NOVA.BIN` | upstream a9cc1b0 | this branch |
|---|---|---|
| file | 635,572 B | 637,736 B |
| code (`.text`) | 628,748 B | 630,908 B (+2,160) |
| RAM (`.bss`) | 392,192 B | 397,824 B (+5,632, mostly the HUD element table 120 → 160 for the finer guide dashes) |
| `_end` (limit 0x90a800, the warm-restart journal) | 0x908a00 (7.5 KiB spare) | 0x90a800 (0 spare) |

- The v1.2 SD payload (`GX80LDR_nova.BIN`) still fits easily (`_end` 0x8fee00).
- **The v1.3 release `NOVA.BIN` overflows by 0x200 bytes** (`_end` 0x90aa00), so `FW=13` / `CARD=1` (`NOVA13.BIN`)
  does not build on this branch. Not fixed yet: any fix changes GX80 bytes.
- The GX80 test flavour (emulator only) links at 0x800000 since 4c23e0b, because it does not fit below the journal.

## Open decision (waits for a GX80 tester)

Fixing the v1.3 overflow changes how something looks on GX80, so it is decided only after a GX80 user has tested
this branch (checklist step 3). Cheapest candidate: keep the HUD element table at 120 on GX80 with coarser frame-guide
dashes there (frees ~5.6 KiB RAM). Until then, no GX80 bytes change.
