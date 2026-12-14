# G80 port: feature status

Last updated: 2026-12-14. Branch `port/signature-resolver`.

Status words:

- **Done**: works on a real G80.
- **Untested**: ported and builds, but not yet tried on a G80. The menu row shows an UNTESTED tag.
- **Soon**: can be ported, but has not been yet. The menu row is greyed out and shows SOON.
- **In progress**: someone is working on it now.
- **Not possible**: does not work on the G80, or is not needed there. The menu row is hidden.

The menu tags come from `developer/src/model_ui.c`. When a feature's status changes, update that table and this file together.

## Summary

| Status | Rows |
|---|---|
| Done | 12 features |
| Untested | 29 menu rows |
| Soon | 9 menu rows |
| Not possible | 1 row, plus 2 behaviours (see below) |

Firmware addresses in the compiled sources: 580 resolved, 131 still unresolved (`developer/tools/port13/g80_gap.tsv`). Most of the unresolved ones belong to the Soon features.

## Done (verified on a G80)

| Feature | Notes |
|---|---|
| Install (key flash, then loader flash) and SD loader | Two-stage flash. NOVA loads from the card at every boot. |
| Films, looks and Live LUT | |
| 29:59 recording limit removed | |
| Auto ISO limits (`g9_ae`) | ISO caps at the limit you set (tested at 800). |
| Folder and file name info (`g9_folder`) | |
| Hidden quality (extra Rec Quality modes) | G80 quality ids are the GX80 ids + 5. The names show the measured bitrates. |
| Hidden quality audio repair | Runs in the camera after a recording, or at boot for the last clip. |
| Rough grain | Colour is kept. JPEG only. |
| NOVA status chip | Uses the free-spot search on the G80. |
| Native WB / ISO / aperture / focus overlays | Work alongside NOVA. |
| Synchro Scan detects Creative Video | Fixed in 4aa54b4. The row itself is still Untested. |
| Live LUT long-list scrolling | Taken from upstream PR #33 (e0008ad). Model-independent. |

## Untested (ported, needs a camera test)

Test each row on the G80. When it works, move it from `UNTESTED[]` in `model_ui.c` to this file's Done table.

| Group | Rows | Result |
|---|---|---|
| Exposure | Min. shutter speed · ISO Auto max. (video) · Exposure offset adjust · Exposure comp. in M | |
| Colour | Tone tuner · Colour mixer · Hue per colour · WB warmth · WB tint · Film WB · Look colour · Apply instantly | |
| Video | Texture (video / live) · Synchro Scan · Auto level control off · Red frame while recording · WB / style while recording | |
| Photo Style | L.Monochrome D in Photo Style | |
| Display | Night mode · Frame guide · Safe area · AF point scope | |
| Controls | NOVA Fn · Lock DISP. · Lock cursor keys · Lock dials | |
| Tools | Screenshot · Check file · Delete file | |

## Soon (portable, not ported yet)

| Feature | What is missing | Estimate | Notes |
|---|---|---|---|
| Camera menu theme (**In progress**) | Found by content in live G80 RAM: palette `PAL_SRC` 0x6f6d34, descriptor 0x6f71f0, widget tables `WTAB_LO` 0xb1f4ec / `WTAB_HI` 0xb213ac (same 0x1ec0 gap as on the GX80). Still open: `SET2`/`SET3` pointer tables, the renderer RAM `PAL_CUR`/`PAL_LIVE`/`PAL_LIVE_PM` (needs a normal-mode RAM read on the camera), and 13 layout code patches in postboot1. The G80 orders that code differently, so each patch site needs finding by hand (for example, the stock word for v1.2 0xa588c4 is at G80 0xa31092, not the portmap's 0xa3107e). Plus a RAM home for the 120 KiB image pool. | ½–1 day left | Plan: port the colours first, then the layout patches. The pool cannot go in high RAM: that space is live firmware in normal mode. |
| Save / restore camera settings | The layout of the settings block the camera saves to flash | ½–1 day | The block is written to flash, so test carefully. |
| USB webcam, Webcam: camera HUD | usbcam (13 addresses) and hud | ~1 day | |
| 4K 24p, Open gate, Ultraviolet | The G80 sensor readout tables (expo.c, 16 addresses) | 1–3 days, uncertain | Upstream PRs #18, #20 and #29 improve Open gate on the GX85 (16:9 full width, Creative Video gate). They become portable once the G80 tables are found. |
| 4K bitrate (experimental) | Encoder tables | — | Low priority. The same experiment left a GX80 in a lasting failure state. |

## Not possible

| Item | Why |
|---|---|
| Cinelike D / V in Photo Style (row hidden) | The G80 already has Cinelike D / V built in, and NOVA's rewrite would hit G80 firmware data. |
| Lumix grain type | On the G80, grain never passes through the blend call that Lumix grain replaces, so the G80 offers Rough grain only. A new hook point might work (2–4 h, uncertain). |
| Playing Hidden quality clips back in the camera | Tested: LPCM audio fails the camera's playback check, and ALL-I clips without audio pass the check but crash the decoder. The clips play on a computer. Not tried yet: patching the check for long-GOP Hidden clips only. |

## Upstream pull requests reviewed (2026-12-14)

| PR | Use for the G80 |
|---|---|
| #33 Favourites + Live LUT scroll fix | Scroll fix taken. Its camera-style crash fix was already here. Favourites: optional feature, not taken. |
| #29 UI and features (C-Log 1, Sim ND, LUT categories…) | Large and GX85 v1.3-specific in places. Not taken yet. |
| #18, #20 Open gate on the GX85 | Reference for porting Open gate after the G80 sensor tables are found. |
| #11, #8, #7, #12, #16 | Installer, languages, docs. Not about the G80. |
