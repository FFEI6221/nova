# G80 port: feature status

Last updated: 2026-12-23. Latest release: `v1.0.12-g80-beta`; user-facing per-model list: [docs/cameras.md](../../docs/cameras.md). Earlier: 1.0.9 (Smooth ISO stutter with a frame guide fixed; 1.0.8: open gate 4:3 menu, in-camera playback, EVF scaling, EC wheel, clean-view readout, verified frame guide / safe area). Branch `port/signature-resolver`. Published at `github.com/mockery903/nova`. Open gate guide: https://mockery903.github.io/nova/g80-open-gate.html

## Summary

| Status | Rows |
|---|---|
| Done | 31 features |
| Untested | Screenshot (test builds only) |
| Soon | 8 menu rows |
| Not possible | 1 row, plus 2 behaviours (see below) |

Firmware addresses in the compiled sources: 580 resolved, 131 still unresolved (`developer/tools/port13/g80_gap.tsv`). Most of the unresolved ones belong to the Soon features.

The one-app installer now installs, boots and removes NOVA end to end on a real G80 (verified 15 Dec): the card-boot
layout fix (stage-1 `GX80LDR.BIN` + `NOVAG80.BIN`), the layout-aware RAM-key apply, and per-model auto-copy of the
NOVA card files. 15 Dec: USB webcam works on a G80 (1920x1080, 30 fps).

17 Dec: **first G85 confirmed.** A tester's DMC-G85 (region PP, 0x122) installed with the installer and runs NOVA 1.0.4
("NOVA ready", menu on held MENU). Panasonic's G80/G81/G85 1.6 files are one file (same SHA-256); the camera only
takes it under its own model's name, which the installer now writes.

**Card mounted again while NOVA runs (G85 tester, 17 Dec; FIXED in 1.0.5-g80, verified on the owner's G80 17 Dec):** after a card swap,
NOVA did not start (no chip, MENU opens Panasonic's menu) until a battery pull or one start with DISP held. Most likely cause, in
the stage 1 (`src/g80_stage1.S`): on every card mount it undid the running NOVA's hooks and copied `NOVAG80.BIN` over
it *before* NOVA's entry could see its own task alive, so NOVA kept running without hooks. The stage 1 now checks the
journal's task first (`s1_alive`, same test as `unhook.h`) and, when NOVA runs, skips the unhook and the load and only
calls NOVA's entry (which puts back the bytes at 0x800000 and returns). Stage 1 grew to 484 bytes (limit 0x200, also
in `mkg80.py`'s `g80_s1orig.c`). The GX80 card dispatcher already had this check (`fwdisp.c`, "load NOTHING").
Verified on the G80 with 1.0.5-g80: normal start, card out and in with the camera on (NOVA keeps running), and card out
and in with the camera off (NOVA starts). In the last case the camera restarts once by itself before NOVA appears; not
yet checked whether stock firmware does the same after a card swap.

**G80 service mode (18 Dec):** mode dial on **P**, hold **DISPLAY + AF/AE LOCK + RIGHT** while switching on (the GX80's
PLAYBACK + AF/AE LOCK + RIGHT does not work on the G80, and on another dial position the combo gives normal USB). The USB
service interface `04da:2370` then appears. Holding DISPLAY also starts the camera without NOVA. On a normal start
`2370` appears only with init_state 0x40426 = 0 (region unlocked); with 25p / 50p on (state 1) it is `2372`, so the NOVA
Installer needs the DISPLAY start and NOVA Webcam needs 30p / 60p. A DISPLAY start with state 1 turns it into 2 (0x178dc0);
the unlock save (PLAYBACK, hold AF/AE LOCK + UP, switch off) then sets 0 (0x314e52).

**G81 tester (19 Dec):** a DMC-G81 (region EG, 0x102) passed the installer's read-only check (SUPPORTED, stock). The
tester confirmed `DISPLAY + AF/AE LOCK + RIGHT` opens `04da:2370` directly, while `DISPLAY + AF/AE LOCK` without RIGHT
shows ROM BACKUP but does not open the service interface. They also found the camera's power saving stays active in
service mode and switched it off after about five minutes mid-read; `Setup > Economy > Sleep Mode` OFF fixed it. Both
are now in the installer prompts and the install / beta guides (all models). Install and removal on the G81 not yet
reported.

**Settings block (G80):** 0x40000 (0x4800 bytes) plus a slot image at 0x44800, from two flash slots (0x40c20000 /
0x40c40000, writer 0x32591a). Start-up (0x2daa40) keeps 0x40000 when its generation token 0x40416 matches the slot's,
otherwise copies the slot over it. 0x40416 is that token, not a USB flag: an earlier note here (and builds 8cc2887 /
fr3-fr5) wrote it and made the camera load the other copy. Do not write it.

**NOVA journal gotcha:** `p_poke16` / `p_poke8` note the old value in the warm-restart journal, and the next NOVA start
writes it back. For a camera setting that has to survive power-off (like init_state), use a plain store. That cost a
day of Frame rates tests on 18 Dec. Other U-area writes through `p_poke*` need the same check.

Status words:

- **Done**: works on a real G80.
- **Untested**: ported and builds, but not yet tried on a G80. The menu row shows an UNTESTED tag.
- **Soon**: can be ported, but has not been yet. The menu row is greyed out and shows SOON.
- **In progress**: someone is working on it now.
- **Not possible**: does not work on the G80, or is not needed there. The menu row is hidden.

The menu tags come from `developer/src/model_ui.c`. When a feature's status changes, update that table, this file and
the user-facing per-model list [docs/cameras.md](../../docs/cameras.md) together. A new feature, a model-only feature or
a new release also goes into docs/cameras.md.

## Done (verified on a G80)

| Feature | Notes |
|---|---|
| Install (key flash, then loader flash) and SD loader | Two-stage flash. NOVA loads from the card at every boot. |
| Films, looks and Live LUT | Films are also in recorded video (verified 14 Dec). The live view during recording may look like the film is off; the file has it. |
| 29:59 recording limit removed | |
| Auto ISO limits (`g9_ae`) | ISO caps at the limit you set (tested at 800). |
| Folder and file name info (`g9_folder`) | |
| Hidden quality (extra Rec Quality modes) | G80 quality ids are the GX80 ids + 5. The names show the measured bitrates. |
| Hidden quality audio repair | Runs in the camera after a recording, or at boot for the last clip. |
| Rough grain | Colour is kept. JPEG only. |
| NOVA status chip | Uses the free-spot search on the G80. |
| Native WB / ISO / aperture / focus overlays | Work alongside NOVA. |
| Synchro Scan | Verified 17 Dec (Creative Video M, 1080 30p, 100 Hz against 50 Hz mains): no banding from 1/30 to 1/800. Two fixes: menu 1/125 reaches the camera as 1/120 (now matched within half a 1/3 step), and a frequency longer than one frame (1080 30p reads the sensor at 60 fps, so below about 60 Hz) now shows "too low for this mode, use … Hz or more" instead of being cut silently. Still off from 1/1000 up: the camera recomputes the line count there (G80 0x29b632). |
| Smooth ISO (Creative Video M) | Verified 18 Dec. Auto (NOVA meters, ISO 200 up to ISO Auto max.) and Manual (your ISO + EC, every click a smooth S-curve). With Synchro Scan the rear wheel is EC (1/3 EV a click, range set in the menu) and the shutter display holds 1/hz. EV and real ISO readout above the meter; the camera's own ISO is your setting, shown dimmed with a hollow SET tag. Recording: the camera's gain is 1 EV lower in record mode at the same ISO; NOVA passes that through in the same frame, so starting and stopping a recording changes nothing (siso28/29). 19 Dec (isod2): in record mode the camera computes Bv differently, by an amount that depends on the ISO set (open gate 4K 24p, same scene: ISO 6400 read 1.1 EV brighter, ISO 800 0.1 EV darker), so AUTO ISO walked at every record start (6400: 2200 -> 1000). Now the total is held 48 frames at each record start/stop and the leftover error becomes the meter zero (sg_moff); user-verified at ISO 800 and 6400. Fast first approach after boot (sg_acq) added, boot speed not yet confirmed. Diagnostic tag line: SG_DIAG in expo.c. |
| Tone tuner, Colour mixer, WB warmth, WB tint | Verified 14 Dec. |
| Red frame while recording | Verified 14 Dec. |
| Film WB, Apply instantly | Verified 14 Dec. |
| Exposure comp. in M | Verified 14 Dec. |
| WB / style while recording | Verified 14 Dec (NOVA Fn page, last row). Needed the Fn-slot re-apply after recording. |
| L.Monochrome D in Photo Style | Verified 14 Dec. Works only with no film and no V-Log LUT loaded: a loaded film replaces the Photo Style curves (same as on the GX80). |
| Night mode | Verified 14 Dec, after fixing three firmware checks that read the wrong G80 addresses. |
| AF point scope | Verified 14 Dec, after fixing the magnification / position fields (+0x9c). The magnified view looks brighter than live view: probably the camera's own MF-assist behaviour (it does not simulate exposure); to confirm. |
| Operation lock (Lock DISP. / cursor keys / dials) | Verified 14 Dec. There is no on-screen sign that the lock is on; a toast or icon would help. |
| NOVA Fn (Fn1, WB: Daylight, Style: Vivid, Open NOVA) | Verified 14 Dec after two fixes: Fn table address and the G80's moved mode / WB / style fields. |
| USB webcam | Verified 15 Dec: 1920x1080 at 30 fps in the NOVA Webcam app (recording mode, live view, no HDMI cable). E2 USB reads reach 30 MB/s at 256 KiB chunks. Camera microphone (15 Dec): with the virtual HDMI attach the firmware's audio monitor (0xa0678 -> mon_out_rec_start) DMAs 48 kHz s16 stereo into ring 0x150f4500 (0x18000 B, write pointer 0x01d96da0); the PC follows it and serves http://127.0.0.1:8080/audio.wav, and picture + sound together at http://127.0.0.1:8080/obs for an OBS Browser source ("Control audio via OBS", ~0.1 s sound buffer). Verified in OBS 15 Dec. No camera code; no sound while recording. Notes below. |
| Frame rates: 30p/60p or + 25p/50p (Video page) | Verified 18 Dec on an EG body (area 0x109). The camera picks its system frequency once at boot (0x178b98 -> word0 of 0x1d9c51c, read by the quality check 0x2e410c: 0 = list 0x662248, 1 = 0x66226a with 4K 25p, FHD 50p/25p, HD 25p). Word0 = 1 when the saved initial-settings state 0x40426 is not 0 and the area is one of the 24 PAL areas of 0xbf3f6. The row writes that state (0 or 1) and asks for a restart. Files checked: FHD 25.00 / 50.00 / 29.97 fps and 4K 25.00 fps, full length. With + 25p/50p AVCHD offers the PAL set only, the USB service interface needs the DISPLAY + AF/AE LOCK + RIGHT start (dial on P), and NOVA Webcam needs 30p / 60p. The row writes the state with a plain store (not `p_poke16`, whose journal undid it at the next start); round trip both ways verified 18 Dec. Changing word0 at run time is not enough: the sensor timing is set at boot (a Hidden-quality 25p id recorded 59.94 fps and stopped after 270 frames). |
| Webcam: camera HUD (experimental) | Verified 15 Dec on NOVA 1.0.3: the rear-screen info (mode, settings row, exposure row, Fn tabs, NOVA menu) over the webcam picture in true colours. The G80 draws no HDMI OSD in webcam mode, so the rear-screen OSD is used: 1024x768 surface, stride 4096 (hdr 0x164, UCAM_CAP_OSDSTR), pixels 0xRRGGBBAA (osd_flags bit 3), picture rectangle at LCD object +0x44/+0x4c. The PC overlays the whole 720x480 OSD when the picture is letterboxed (info rows sit in the bars), so the HUD is ~16 % flatter. Nothing is cropped: the camera draws its bottom bar to the LCD edge (OSD rows 424..474). The 1024x768 surface is the EVF size; rows/columns outside 720x480 hold stale EVF screens. With the eye at the EVF the layout is 1024x768 and the PC still shows only 720x480 (not handled). With the NOVA menu open the stream drops to ~11 fps |
| Open gate 4:3 menu | Verified 19 Dec. Rows Open Gate (Off / 4:3 / 3:2) and Image Area (Auto / Crop / Full Sensor 2.3K); live tag + toast + help panel show the sensor area, readout and file size. Full Sensor 4:3 at 25p/30p (2296x1722 read, upscaled 3328x2496); 4:3 Crop 24p (4K detail); 3:2 Crop 30p. Pauses on unsupported Rec Quality (tag turns amber, says which to set). See "Open gate limits". |
| Open gate and E-Stabilization (78eead0) | 23 Dec (issue #63): E-Stabilization (Video) ON froze live view in every open gate set (4:3 Crop 24p, Full Sensor 24/25/30p, 3:2 Crop 30p; NOVA menu alive, power switch dead, battery pull). Open gate now pauses while it is on (GATE hollow, "Open gate: set E-Stab. off"). Setting = settings working copy 0x40098 bit 0x08 CLEAR when on (service-USB diff off/on/off, follows the menu live; 0x400f7 1c/0f moves with it, unused). Camera-tested (es1, 1a0522e2): pause works. In-body stabilizer (Operation Mode) with open gate: not tested separately |
| Open gate tag modes | Verified 19 Dec. Full / Compact / Auto / Off (default Auto): Auto shows the full tag 3 s after a change, then compact; a paused (amber) open gate always shows full. |
| In-camera playback of open gate clips | Verified 19 Dec. NOVA marks each new open gate clip so the camera's own playback accepts it (a couple of seconds after recording on the shooting screen; if the camera was switched off first, at the next start). 1.0.7-and-earlier clips play only on a computer. |
| EVF scaling | Verified 19 Dec. The NOVA menu and live-view elements (tag, frame, readouts, guides) fill the 1024x768 EVF surface like the monitor. A few labels still sit slightly off the camera's icons. |
| EC wheel (Off / Rear / Front) | Verified 19 Dec. Default Off. With Smooth ISO the chosen wheel is exposure comp (1/3 EV a click); shutter (rear) or aperture (front) holds. Also used by Synchro Scan. Menu rows renamed EC wheel direction / range. |
| Clean view readout | Verified 19 Dec. In DISP info-off, NOVA's EV / ISO and Hz tag show while you change a value and until the ISO glide settles; at the Auto ISO limit the ISO alone blinks at the bottom. |
| Look colour, Texture (video / live), Hue per colour, ISO Auto max. (video), Exposure offset adjust | Verified 22 Dec (removed from `UNTESTED[]` in `model_ui.c`). |
| Frame guide, Safe area (native pass) | Verified 19 Dec. Drawn by the camera's GUI pass under its own icons, no gaps. Safe area sits inside the frame guide when one is on (16:9 + 9:16: inside the 16:9). Replaces the 14 Dec "gaps" result below. |

## Untested (ported, needs a camera test)

Test each row on the G80. When it works, move it from `UNTESTED[]` in `model_ui.c` to this file's Done table.

| Row | How to test | Result (14 Dec) |
|---|---|---|
| Screenshot | Test builds only; not in the normal build | — |

### USB webcam port notes (15 Dec, now Done)

Every address the 1080p path calls, patches or reads was checked against the G80 disassembly (`fwdis.py` / `fwtwin.py`
/ `litvote.py` in `developer/tools/port13`), not taken from the resolver alone. Three resolver results were wrong and
are fixed in `g80_override.tsv`: the WLV start/stop callbacks (0x1e7281 / 0x1e7283), the condition flags
(0x1d9d03c = base + 0x38) and two bitmasks that were rewritten as addresses. Found by hand: memory-block list
0x3e01ea0, allocator vtable 0x6f9f08, HPD site 0x22ee04 (+ byte 0x1f8113d), output-format selector 0x2a1dfa,
mode-switch follow-up 0x26ffbe. G80 layout differences handled in `usbcam.h` (`UCAM_DSH` etc.): display-object fields
from 0xa0 sit 8 bytes later, the layer record is one word longer (9-word encoder descriptor, buffer object at +0x30),
and the patch sites have G80 original bytes. The PC app needs no change (no model check; the header scan covers
0x822000..).

Checked on top of the addresses: the encoder job callee (0x2e92ea: job 0x30 bytes, 0x24-byte descriptor copy, buffer
object at +0x28), condition 2 (raised and cleared by the same TV-attach code, 0x14f23a = v12 0x12e8c2), and the
second HDMI predicate the state machine uses (0x2a0414 -> 0x233338). That one is NOT G80-only: it is the twin of
v1.2 0x2895d0 -> 0x21de1a, which the GX80 port never forced either (the G80 version adds one tail check).

Camera test 15 Dec: all risks below cleared (stream ran at 1080p30, no freeze).

Risks before the camera test:

- **R1 work area and its uncached alias.** The ring and the 4 MiB output buffer use 0x0c000000.. (written through
  0x1c000000..) as on the GX80. Offline evidence only: the postboot1 memory tables hold the same R1 constants in the
  same order, and both firmwares load the same spread of 0x1c... literals. The block-list guard (now at the G80
  address) stops the stream if the camera claims that memory. If the camera freezes at the first frame, suspect this.
- **Transport.** The PC reads frames with the firmware's CBW E2 command (G80 handler 0x13b42ae, exact twin) and writes
  commands with op 0x9c. 0x9c is proven in normal mode on the G80 (installer RAM-key step); E2 has not been run on a
  G80 yet. Read-only check first: `python webcam/engine/e2bench.py` (camera on, NOVA loaded). Ran 15 Dec: 6.3 MB/s at
  16 KiB chunks, 30.4 MB/s at 256 KiB.
- **Recovery.** A freeze is RAM-only: battery pull. Pull the SD card to boot stock.

## Roadmap (20 Dec 2026, after 1.0.10-g80-beta; updated 22 Dec)

Agreed with the owner; order is a proposal. Estimates are coding time plus one camera test.

**Done since 1.0.10, released in 1.0.11-g80-beta (21 Dec)**

| Item | State |
|---|---|
| Own files on new and formatted cards | Keep NOVA for swap/format carries `LUTnn.GX3`, `LOOKnn.GXL`, `NOVACSnn.BIN` and `LUTS\*.cube` (16 MiB, fit what fits). Camera-tested: Keep NOVA, then Format, gave every file back byte-identical (long cube names come back as their 8.3 name). Folder create = fs_mkdir 0x1eb15a; its return value and fs_is_dir are not trustworthy, the write is the check |
| Plain copy (no Keep NOVA) | Also writes the Live LUT, if a card LUT, as `LUTnn.GX3` (camera-tested: V-Log .cube, base kept after a restart) and the looks (`LOOKnn.GXL`, untested) |
| HUD style Nova / Native-like | Settings > HUD style (default Native-like). Native-like: one column of white tags at the left, LOOK / LUT / GATE / SYNC, only as wide as the text, top centre when the left is full; camera-tested (4:3 next to the frame line, 16:9 at the edge). Nova: the LOOK / LUT pill top centre. Both styles share the GATE row ("4:3 · 2.3K", "CROP 1.1×", hollow "PAUSED"; the reason for a pause shows 3 s in the middle) and the SYNC row (hollow = on, not holding); the two-line / compact Open gate tags and the Hz tag on the shutter are gone. Open gate tag setting is On / Off. A shutter wheel turn Synchro holds back shows "Shutter held: Synchro 50Hz" (2 s). GATE short text, pause message, SYNC both styles: untested |
| Tag column steady | Camera-tested 21 Dec (62f4e4d): no blinking after a Rec Quality change, top-left icons never covered. Cause (firmware 0x942fce / 0x943394): a live-view frame is swap, draw, swap back; the standby OSD buffer is never repainted and kept the picker's panel, NOVA checked against it and gave way every frame. Fix: the column mirrors itself into the standby buffer at the frame-begin swap, never draws over a foreign pixel, gives way only after 0.3 s, moves only when a new spot is found twice. Screen edge in every picture shape (b2dea92, bdf3b8c): the camera's frame line (2 px, 0x6c6c6cff, found by g80_find_line up to x 160) is background for the column only; owner 21 Dec: 4:3 consistent, 1:1 photo acceptable for now |
| Live-view messages | One rule for every message (open gate reason, Shutter held, card keeper, warnings): one fixed spot (centred, y 290; the tag column stays above y 280), 3 s, the same text at most every 5 s, on top of everything, also in clean view; only the camera's menu and playback hide it. Fixes the column vanishing / duplicating while a message showed. Camera-tested earlier build: Shutter held works; this build untested |
| EV/ISO readout steady | Camera-tested 21 Dec (3ac307f): no more yellow/red flashes. Cause: the compositor read a one-buffer sprite while the task was redrawing it (outline in renderer byte order read as red); the sprite is now skipped for that frame |
| Smooth ISO Auto transition speed | Exposure > Auto transition speed Slow / Normal / Fast / Very fast (c8c162d); "Manual transition time" renamed. Eased start and soft landing, with the meter's 8-frame lag taken off the error (935708f). Camera-tested 21 Dec: works |
| Synchro Scan half press | Half press (AF reads the sensor at ~240 fps) gave a broken frame and a "242 Hz or more" warning; frames 1/hz does not fit while the button is pressed (+300 ms) go to the camera (0a24ce9). Camera-tested 21 Dec: fixed, the warning was seen once for one frame |
| Installer key-block check | Verifies only the 64 key bytes (neighbours are volatile), 5ce2615; stored block hashes relabelled (be3cd4d). Confirm on the next live install |
| Tag column while recording | Goes top centre (timer and red card icon fill the left); y bound lowered to 388 where the message spot allows, no change seen. Owner 21 Dec: acceptable |
| Flicker-safe shutter wheel | Synchro Scan > Shutter wheel: Locked / 50 Hz mains / 60 Hz mains (b3432f4, 7c8412d). The rear wheel steps Synchro through 1/100, 1/50, 1/33, 1/25 (60 Hz: 1/120, 1/60, 1/40, 1/30); at the ends "Fastest / Slowest flicker-safe" shows; EC wheel Rear moves to the front. Camera-tested 21 Dec: works |
| Synchro Scan not cut to a frame | NOVA cut Synchro to one readout frame (GX80 code), so FHD / 4K 30p (60 fps readout) allowed only 1/60 and faster. The camera itself exposes up to 1/fps; without the cut 1/50 and 1/33 in FHD 30p were clean and flicker-free (3e79769). The "Hz or more" warning is gone. 1/33 and 1/25 in 60p: owner 22 Dec, works |
| Languages on the G80 | Arena moved to the postboot1 0xFF tail (66f7e95, other session). Camera-tested 21 Dec with upstream 1.3 NOVALANG.BIN: Deutsch works. Strings added since 1.3 stay English until mklang runs (needs its font) |
| Shutter section: Camera / Angle / Synchro Scan | Video > Shutter (3f85181, agreed 21 Dec). Angle holds 45 / 90 / 172.8 / 180 / 270 / 360° in every MP4 frame rate through the Synchro engine (fps from the Rec Quality code, hardware map 21 Dec; AVCHD: "MP4 only"). Flicker-safe (Off / 50 / 60 Hz mains) gives the nearest flicker-free angle, or the stepping wheel in Synchro Scan mode. Rear wheel steps angles, locked while recording; tag row ANGL 180°. Camera-tested 21 Dec: works great; 360° at 50p / 60p works (owner 22 Dec) |


**Done since 1.0.11 (not released yet)**

| Item | State |
|---|---|
| Card keeper: language file (22 Dec, 93f2c01) | A card NOVA fills by itself gets the language in use as a one-language NOVALANG.BIN (header + the block from RAM, only if intact). Camera-tested 22 Dec: Nederlands, 6,972 B, block byte-identical to upstream. Also: gen/mklang.py runs on Windows (NOVA_NOTO_DIR, 44d4951); en.txt has 923 strings, ~157 new ones untranslated |
| Translations 85-89% (22 Dec) | All 9 languages: fork strings and old help lines machine-translated (=?, 306153f, 13d66b7), camera menu names from the G80 firmware string tables (7545378, exact wording; osdover 0x2df340 + lang * 0x818c). Rest = values, brand names, debug text. NOVALANG.BIN 367,568 B (ru block 94.6 KB, arena 207 KB). **Next G80 release must ship developer/out/NOVALANG_G80.BIN (gen/mklang.py --g80) renamed to NOVALANG.BIN; plain out/NOVALANG.BIN is the GX80 file (Barlow glyph packs, no ja / zhs / zht / ko / vi).** Camera-tested 22 Dec (Nederlands): perfect |
| Camera ISO icon shows the real ISO (22 Dec, 4318b56 + this) | While Smooth ISO runs, the bottom-bar ISO icon (AUTO or your setting) shows the ISO NOVA runs at, rounded to the camera's nearest step. Hook: BL at the icon getter's exit pb1 0x9e98a0 (strh.w ip,[r5]) -> iso_tramp swaps the icon id (table pb1 0xb4bd1e), screen 0x1001 only; repaint through the AE dirty bits 0x1f67e6(0xff), at most every 150 ms. Q.MENU and the ISO setting screen keep your setting. The SET dim stays only as the fallback when the hook is refused. Camera-tested 22 Dec (iso1 constant 20000, iso2 real ISO) |
| EVF: frame guide, darkening, safe area full size (22 Dec, 4318b56) | The camera's GUI pass draws in 512x384 units in the EVF; NOVA's guide rects are now scaled x 64/45, y 8/5 there. Camera-tested 22 Dec |
| 9 more languages (22 Dec, f5b2160) | Svenska, Dansk, Norsk, Čeština, Magyar, Română, Türkçe, Українська, Ελληνικά: machine-translated (needs-review) + camera names from firmware, 80-83%. NOVALANG.BIN 782,212 B, 18 languages, largest block ru 94.6 KB (G80 arena 146 KB). Camera-tested 22 Dec: all switch |
| Camera test round 22 Dec | Works: GATE short text + pause message, SYNC row, Shutter held in clean view, Greek labels, Colour mixer (hue per colour), Tone tuner, Look colour, Texture (4 open gate clips high -> off: detail/noise 11.7 -> 6.4, 1.8x, measured on the PC), ISO Auto max. (video), card keeper: NOVA + files copied message, write-locked card, blank card, card pulled mid-copy. ISO Auto max. (video) list now ends at 6400 on the G80 (owner: more choices than the camera supports). Min. shutter speed: still not working |
| Language arena probe: PASS (22 Dec) | KP_PROBE build db616bf1 (test only, CUBE_CACHE 7 to fit): 848 samples, 146 s with recording, playback (memory mode 0 / 2) and a card out / in: pb1tail (0xcec400..0xd1fff8) never changed; RAM image = card file except the loadmark. Wi-Fi not covered |
| RAM: 43.6 KB free (22 Dec) | .cube cache 9 -> 7 on the G80 (7a7e45b, 3.3 KB); message / EV sprite to .g80hi 0xd10000, the top of the postboot1 tail (d1f228c, 38.7 KB; language arena now 142 KiB). Payload end 0x90d5b4. Camera-tested 22 Dec (f06a07e0): EV readout, messages, Russian, 10 .cube LUTs incl. 8th-10th: all fine; emulator 35/39 (baseline) |

**New features**

| Item | What | Estimate |
|---|---|---|
| Auto keep (proposal) | Keep NOVA prepared in the background (live view, idle), so a swap or format without preparation still carries everything. Costs card reads after each playback visit (the arena is overwritten there) and conflicts with the webcam's use of the arena | 1-2 h, needs RAM |
| Top-left NOVA space (owner idea, 21 Dec) | Option: NOVA takes over the camera's mode / Photo Style icon corner (top left) and shows mode and colour profile small in its own column; saves space. Later |  - |
| Film/LUT tag styles C and D | Parked (owner 21 Dec: Native left-aligned covers it) | - |
| Card keeper messages visible | "NOVA + files copied", "Ready…" were not seen by the owner; now that messages show on top and in clean view, check whether they appear; if not, they fire while the HUD is hidden (card swap / playback): queue them until live view | camera test, ~30 min if needed |
| Long cube names | Copies keep the 8.3 name (CINEMA~1.CUB); needs the firmware's long-name listing | unknown |
| AF tuning | AF speed / sensitivity for video; next step a live RAM diff AFS vs AFC (see g80-af-tuning notes) | unknown |

**Fixes and checks**

| Item | What | Estimate |
|---|---|---|
| Card keeper edge tests | Card pulled during a copy (must retry); write-locked card (fails cleanly); Keep NOVA then swap to a blank card; a target card that already has LUT01.GX3 keeps it; exFAT card (> 32 GB) folder create | 20 min test |
| Untested rows | None left (Live LUT long-list scrolling: owner 22 Dec, works). Auto level control off: hidden on the G80 (owner 22 Dec: F3 tone test, NOVA's byte changed nothing; the camera has its own Mic Level Adj. / Limiter) | camera test |
| Clean-view guide lag | Going into clean view, the frame guide / darkening took ~1 s to catch up. Owner 22 Dec (later builds): works | done |

**Done since 1.0.11, 22 Dec (not released)**

| Item | State |
|---|---|
| Boot / standby flashing (6ed849a, 70a2312) | Tag column shows once its text, size and band claims are quiet for 800 ms (once per power-on); the chip mirrors into the standby buffer like the column; own-mode darkening fills from the swap hook. Guide-line gaps beside the EV/ISO readout fixed (`behind()` no longer hides under-pieces). Camera-tested 22 Dec: readout steady, darkening complete in the slimmed record screen, column steady at boot and during "NOVA + files copied", bottom guide line complete |
| Own LUT kept through Keep NOVA + Format | Camera-tested 22 Dec: LUT01.GX3 (COOL) byte-identical after the format, 10 cubes kept |
| False colour (NOVA Fn action) | Camera-tested 22 Dec: works |
| About shows the NOVA version (c2fdfd1) | The NOVA row read the default "slim 1"; it now formats NOVA_G80_VER (nova_ver.h). Camera-tested 23 Dec: "1.0.12-g80 beta" |
| Camera menu theme hidden on the G80 (c2fdfd1) | Owner 23 Dec: row hidden instead of greyed SOON; its 120 KiB image pool has no free RAM home (built at 16 bytes). Camera-tested 23 Dec: row gone. Port notes stay in the Soon table below |
| Min. shutter speed hidden on the G80 (d0617ef) | Owner 22 Dec: the camera has its own Min. Shtr Speed; NOVA's row is hidden and its value forced to 0 on the G80 |
| Exposure offset adjust (d0617ef + this) | 22 Dec: the EC hook gets metering code 5 in P / Multi, not 0-2, so no offset was applied. Codes >= 3 now map from the camera's Metering Mode (cfg+0x1e: 0 spot, 1 multi, 2 centre). Camera-tested 22 Dec (de847779): Multi +6 took Bv 973 -> 717 (exactly 1 EV); photo 1/60 -> 1/40 at ISO 3200 (dim scene, at the Auto ISO ceiling, so 0.6 EV got through), JPEG mean 70 -> 96. Proven 22 Dec, same scene, 1/60 f1.7: Multi 0 ISO 500, -6 ISO 250, +6 ISO 1000 (exactly -1 / +1 EV in the photo). Then (agreed 22 Dec, d116c75..7d6fe15): the live view shows the offset and it applies to video in Creative Video P/A/S (the EC helper 0x29a89c's four callers 0x29b22c / 0x29b23e / 0x29e866 / 0x29e8a0 go to ev_stub, + the offset of the camera's Metering Mode); tag column row EXPO ("+1/3 EV"), hollow when the camera takes no EC (M, Creative Video M); no toast on these rows; a saved offset acts from power-on regardless of Apply at start-up. Camera-tested 22 Dec (2e87285c): EXPO at boot, live view darker / brighter in P, video clips -6 / +6 differ, hollow in Creative Video M: all work. Test rows removed; the page keeps Camera metering and Offset in use |

The "Soon" table below lists the larger ports (camera menu theme, hidden until it has a RAM home; settings save / restore, native ISO display).

## Firmware 1.61 (loader3 confirmed, loader1/2 unreachable, paused 22 Dec)

1.61 is 1.60 recompiled (code moved +0..+144 B, +128 B net; only functional change is a per-camera Wi-Fi
default password for 2025 EU/UK rules). Every NOVA firmware address (~700) remaps cleanly. The one open
question was the boot loaders: if a 1.61 body's loaders differ from 1.60, anything built on 1.60 could fail
to boot, and a bad flash can't be undone by pulling the card.

A G85 tester (GK, Mar 2025, V1.61/0x0161) ran the read-only `HANDOFF-1.61-loader-capture.md` kit. Capture
in `firmware/preserved/g85_v161_loaders/` (outer + inner SHA verified, 0 gaps, 0 recoveries, 0 PII hits);
analysis in that folder's `FINDING.md`.

- **Resident loader3 is byte-identical to 1.60** (RAM `0x0`, 40960 B, diff = 0 vs
  `firmware/preserved/g80_decrypted/loader3.plaintext.bin`). The final-stage loader does not change in 1.61.
- loader1 (4 KB) / loader2 (32 KB) are earlier-stage, not resident at RAM `0x0`. A second read-only capture
  (22 Dec, `flash_probe_2/`) dumped `0x40c00000..0x40c30000`: it is **live working RAM, not flash** (content
  changes within one session, low entropy, mostly 0x00-0x04) and holds no loader (no vector table, no
  64-byte chunk of 1.60 loader1/2/3). The earlier guess that loader1/2 live there was wrong.
  `0x40000000` = all zero. loader1/2 stay **unconfirmed**; the read-only service read may not reach the
  loader flash copies at all. Only a hardware read of the flash chip would settle them.
- Tester body is GK (China market), area code `0x107`. The per-camera Wi-Fi password path is gated on
  `0x109` / `0x12d`, so on this body it most likely never runs (inferred, not traced).

Verdict: loader3 identical removes the biggest unknown, but loader1/2 can't be confirmed with read-only
tools. Any 1.61 flash carries that residual risk; it is the owner's decision, with the risk stated to the
tester. Paused 22 Dec.

Package path (22 Dec rethink): a Panasonic 1.61 `.UPD` is NOT required. The `key` + `loader6` packages are
built from an official firmware `.bin` (we have 1.60 `G80__V16.bin`), re-signed with the project P-256 key;
the 1.61 body accepts them via the RAM pubkey swap + project signature + MC361 AES-5 key + a version-word
bump. Flashing a 1.60-built package onto a 1.61 body is a downgrade-by-flash: the body becomes 1.60 running
NOVA (1.61 adds no photo/video features; it loses only the per-camera Wi-Fi default password and settings-
copy format). Open for that path: bump the package version to accept on an 0x0161 body (0x0160->0x0161 is
not > installed; needs 0x0162), and confirm the pubkey RAM-swap address on 1.61 (shift map: `.data`/`.bss`
did not move, so likely unchanged). loader3 identical is the safety basis; loader1/2 remain unconfirmed.

When a 1.61 profile is created (copy of g80-v1.6): it must carry the same JP DMC-G8 entries added to
g80-v1.6 in dfcfb53 (identity.models "DMC-G8", card_names, also_named/search) — G8 1.61 file name likely
`G8___V161.bin`-style, check the Panasonic JP page. No 1.61 body is flashed until the package path + owner
approval are in hand.

## Soon (portable, not ported yet)

| Feature | What is missing | Estimate | Notes |
|---|---|---|---|
| Camera menu theme | Found by content in live G80 RAM: palette `PAL_SRC` 0x6f6a00 (verified live), descriptor 0x6f6f00 (320 colours; the GX80 has 303, so colour indices need checking), widget tables `WTAB_LO` 0xb1f4ec / `WTAB_HI` 0xb213ac (same 0x1ec0 gap as on the GX80). Still open: `SET2`/`SET3` pointer tables, the renderer RAM `PAL_CUR`/`PAL_LIVE`/`PAL_LIVE_PM` (needs a normal-mode RAM read on the camera), and 13 layout code patches in postboot1. The G80 orders that code differently, so each patch site needs finding by hand (for example, the stock word for v1.2 0xa588c4 is at G80 0xa31092, not the portmap's 0xa3107e). Plus a RAM home for the 120 KiB image pool. | ½–1 day left | Plan: port the colours first, then the layout patches. The pool cannot go in high RAM: that space is live firmware in normal mode. |
| Save / restore camera settings (with Check file, Delete file) | The layout of the settings block the camera saves to flash. Check file and Delete file act on the saved file, so they wait for this | ½–1 day | The block is written to flash, so test carefully. |
| 4K 24p full width (menu row "4K 24p"), Open gate, Ultraviolet | The camera's own 4K 24p (Rec Quality) already works on the G80 without NOVA. The NOVA row adds only the full-width (uncropped) readout, which is what is missing here. The G80 has native 4K 24p, including 24.00p (encoder table in RAM at 0x1d89cfc.., w7 = 4). What is left is full width (no crop) and the 4:3 open gate. Settings fields read live on 14 Dec: Rec Quality S+0x276 (4K 24p = 0x2d, FHD 30p = 0x14, saved copy 0x400fe), Aspect S2+0x3c6 (0x100 = 4:3, 0x300 = 16:9), Rec Format S+0x1f8 (5 = MP4, 0 = AVCHD). Matches on the G80: sensor window movw 0x14321e..0x14323a (byte-identical), 4 timing words. Still missing: the key -> engine mode mapping. The G80 has no (key, mode, mode) table: not in any image, and not in live RAM 0xb60000..0x1200000 (read 14 Dec). Postboot2 loads at 0xd20000 like the GX80, but the G80 replaced the GX80 lookup at pb2 0x2be44 with different code (twin area pb2 0x2b4fc), so this needs decompiling the G80 movie-key path, the timing and LVM rows (the G80 has extra rows, so the indices shift), and 6 code sites that map to unrelated code. The build refuses to patch (commit 6d1b837). | 2–4 days, with several camera tests and some crash risk | Upstream PRs #18, #20 and #29 (GX85 open gate) become usable once these are found. |
| 4K bitrate (experimental) | Encoder tables | — | Low priority. The same experiment left a GX80 in a lasting failure state. |

## Open gate port map (18 Dec 2026, offline map; working chain tested on the camera, see "Open gate limits")

G80 keys are not mapped by code: a key record table at 0x5363f4 (0xbb rows of 64 bytes: +0 key, +4 class, +8 rate code
0 = 23.976 / 1 = 29.97 / 2 = 59.94 / 5 = 24.00, +0x24 size class 6 = 4:3 / 8 = UHD / 9 = FHD, +0x30 / +0x34 engine mode,
+0x38 tag) read by 0x24d710 and accessors 0x24d78e..0x24d822. Most open gate changes become data patches.

| GX80 v1.2 | G80 1.6 | Confidence |
|---|---|---|
| aspect 0x36bc7a | 0x33461a (ids +5) | verified |
| capture window 0xfa7fa | 0x1289d2 | verified |
| sensor window movw 0x1091fa / 0x109200 / 0x10920a / 0x109216 | 0x14321e / 0x143224 / 0x14322e / 0x14323a | byte-identical |
| capture width 0xf97a4 / height 0xf98dc | 0x12793e / 0x127ace | verified |
| qid -> key 0x32b508 (qid 0x28 -> 0x79) | 0x2cf1b6 (qid 0x2d -> 0x79), function 0x2cf080 | verified |
| key 0x94 (3328x2496 24.00p, mode 41) | key 0x96 (row 0x536db4, "FB") | structural |
| key 0x94 at 23.976 (patch 41 -> 46) | key 0x97 (row 0x536df4, mode 46), native | structural |
| key -> mode lookup pb2 0xd4be3c, table 0x1037a3c | pb2 0xd3e7f4 -> 0x24d822 -> record +0x30 / +0x34 | verified |
| "pro" range 0x2d734a (AAC) | class word 0x536db8 3 -> 1 (0x536df8 for 0x97); predicates 0x24dac0.. | structural, effect a guess |
| camera id 0x280a00 (0xb -> 0xd) | 0x2975be | structural |
| row 14 LVM / fps 0x6b5a28 / 0x6b5a2c | 0x6f8508 (34 -> 36) / 0x6f850c | verified data |
| LVM 35 arrays | LVM 36: 0x6f8734 / 0x6f87d4 / 0x6f8848 / 0x6f8994 / 0x6f8ad4 | verified data |
| sensor mode 9 | mode 10 (GX80 modes 6..9 = G80 7..10) | verified |
| timing row 21 0x6ba8d0.. | row 22 0x6fd560 / 64 / 68, terminator 0x6fd56c == 0xb | verified data |
| record 0x6ba75c, subtables 0x6ba4b4 / 0x6ba2c0 | 0x6fd3e0, 0x6fd138 / 0x6fcf44 | byte-identical |
| mode 1 / mode 9 descriptors 0x6b8d44 / 0x6ba450 | 0x6fb928 / 0x6fd0d4 | verified |

Also native: keys 0x7d "QS4" (mode 41) and 0x7e "QS3" (mode 46), class 1, size 6 (4K Photo 4:3 24p?). On the GX80 a 4K Photo
key stopped after ~4 s. Still to port: the 4K Photo drive check (v12 0x2b19bc, S+0x170) and the c24 full-width sensor set.

Acceptance (issue frxncyyy/nova#40: a squeezed 16:9 is not open gate): same scene, tripod, native 4K 16:9 vs open gate.
Pass only if a round object stays round (ratio within 2 %), the open gate frame shows scene above and below the 16:9 edge
marks (expected ~30 % more height), at least the same width, and the file is 3328x2496, SAR 1:1, steady fps, full length.

## Open gate limits (18 Dec 2026, tested on the camera)

Working now: 4:3 at 24p. The sensor reads 4128x3096 (crop 1.11 against the full 4592x3448), and the file is 3328x2496.
Clip P1080217 had all 132 of 132 frames clean.

25p and 30p (19 Dec 2026, tested on the camera, then removed): the camera's own key 0x95 (3328x2496, engine modes
0x1f/0x20, the 4K Photo 4:3 30p readout 3568x2676) records clean 4:3 files at 29.97p (P1080256) and, after a 25p/50p
start, 25.00p (P1080272): the key table has no 25p rows, rate code 1 becomes 25.00. But that readout is narrower than
native 4K 30p (about 80 % of its width, ~106 % of its height: P1080276 vs P1080277, same scene), so it is a 4:3 crop,
not open gate, and it was taken out. Open gate means at least the native 4K width plus more height. At full detail
(~300 Mpx/s) only 24p has room for that; native 4K 30p already uses almost all of the throughput. 25p might fit 3:2
(~4128x2752) and 30p only with a reduced whole-sensor readout.

Full-sensor test (full1, FHD 30p with the 4:3 raw branch): the FHD readout covers a 16:9 strip, so a 4:3 window from it
is a crop of ~1.28 (P1080274 vs P1080275), not the whole sensor.

Before recording, the 4:3 live view reads about 4030 px of the sensor width (measured: clip P1080267, an edge on the
preview border sat 6 % inside the frame). 24p records 4128 px, at least what live view shows, so it needs no border
(the 30p crop needed one at 88.5 %).

### Sensor area, readout and file per mode (19 Dec 2026)

Whole sensor = 4592x3448 (15.8 Mpx, the photo area). Crop = sensor width / width used. "Captured" is the real detail;
a file larger than that is upscaled.

| Mode | Sensor area used | Captured (read) | Output file | Crop | Status |
|---|---|---|---|---|---|
| Photo (reference) | 4592x3448 | 4592x3448 | 4592x3448 | 1.00 | stock |
| Open gate 4:3 24p | 4128x3096 | 4128x3096 (12.8 Mpx) | 3328x2496 (downscaled) | 1.11 | works (P1080217) |
| 4:3 crop 25p (removed) | 3568x2676 | 3568x2676 (9.5 Mpx) | 3328x2496 (downscaled) | 1.29 | recorded clean (P1080272), not open gate |
| 4:3 crop 30p (removed) | 3568x2676 | 3568x2676 (9.5 Mpx) | 3328x2496 (downscaled) | 1.29 | recorded clean (P1080256), ~80 % of native 4K 30p width: not open gate |
| 4K Photo 4:3 30p | 3568x2676 | 3568x2676 | 3328x2496 | 1.29 | stock |
| Stock 4K 16:9 24/30p | 4128x2322 | 4128x2322 (9.6 Mpx) | 3840x2160 | 1.11 | stock, measured (P1080278/279) |
| Stock FHD 16:9 | ~4592x2583 (whole width) | ~1765x993 (reduced ~2.6x) | 1920x1080 (slightly upscaled) | ~1.00 | stock, estimated |
| Full Sensor 4:3, 4K file | 4592x3444 (whole, 2x2) | 2296x1722 (4.0 Mpx) | 3328x2496 (upscaled 1.45x) | 1.00 | works 24/25/30p (P1080344..354) |
| Full Sensor 4:3, Native | 4592x3444 (whole, 2x2) | 2296x1722 | ~2304x1728 (144x108 = 15,552 MB) | 1.00 | parked: encoder engine hangs on a non-stock size |
| Crop 4:3, Native | 4128x3096 | 4128x3096 (12.8 Mpx) | 4128x3096 (258x194 = 50,052 MB, 1.38x the ~36,300 MB limit) | 1.11 | parked with Full Sensor Native (same encoder blocker) |
| Full 4:3, FHD file | 4592x3448 | ~1765x1324 | 1440x1080 (downscaled) | 1.00 | planned, least useful |
| Full sensor, full detail 24p | 4592x3448 | 4592x3448 (380 Mpx/s) | - | 1.00 | tears (og15) |

Native research (19 Dec, firmware only). YUV size switch 0x18d838: index (struct +0x2bc) -> {w,h} at r1 and an aspect
pair at r2: 0 640x480 {320,240} (case 0x18d8b8), 1 1280x720, 2 1920x1080 (default), 3 3840x2160 {416,240}, 4 3504x2336
{352,240}, 5 3328x2496 {320,240}, 6 2880x2880 {240,240}, 7 4096x2160 {448,240}. The pair is the display aspect
(320:240 = 4:3). Jump table bytes at 0x18d862; open gate already repoints index 3 (0x18d864 043b -> 143b). Native
plan: repoint index 3 to the 640x480 case and patch its two movw immediates (0x280 -> w, 0x1e0 -> h); its aspect pair
is already 4:3. Callers: 0x18d9da, 0x18e25a. Key table entries (0x40 B, e.g. 0x536da8 for key 0x96) carry no width /
height, only a size enum (+0x30), bitrates and class. Open: buffer sizes (Full Native 2304x1728 is smaller than
3328x2496, so safe; Crop Native 4128x3096 is 1.54x the pixels and may overrun buffers sized for 4K), the MP4 header
size source, and the encoder's level / macroblock check.
nat1 (resizer only, size index 3 -> patched 640x480 case = 2304x1728): P1080355 (24p, 996 frames) and P1080356 (30p,
1425 frames) recorded without a crash, but the files stay 3328x2496: the clean 2304x1728 picture sits top-left (row
stride right) and the rest is stale buffer. The encoder takes its size from 0x24d982 (predicates on the movie mode;
3328x2496 branch movw at 0x24d9a4 / 0x24d9aa). nat2 patches those to 2304x1728 too. User also saw a mains-light wobble
at the end of the 30p clip when the hand left the frame.
nat2 (resizer + encoder size 0x24d982 both 2304x1728): the red recording border shows but recording never starts (no
red dot) and cannot be stopped; battery pull. So a third consumer still expects 3328x2496. Suspect: the buffer row
stride (nat1 showed the resizer writing 2304-wide rows at the 3328 stride) or the MP4 / SPS setup for key 0x96.
0x24d982 has no direct BL or pointer callers in program / postboot images (reached indirectly). Native test code stays
in opengate.c behind OG_NATIVE_TEST (0).
nat3 (encoder size 2304x1728 only, resizer stays 3328x2496): same hang, no red dot, live view runs, stop impossible.
So the stride / resizer is not the cause: the encoder (or its setup) itself will not start at 2304x1728. Likely it only
runs the sizes it has setups for (per-size tables keyed by the size class 0x24d946: 1 = 4:3, 640x480 / 3328x2496).
Card back on the safe build. Native blocked pending deeper encoder research.
enc1 (hook on 0x24d982, stock answers): no calls in standby; at record start 2 calls, key 0x96, return addresses
0xd2f086 and 0xd43af2, both in postboot2 (loaded at 0xd20000). 0xd2f082: encoder setup (stores w / h as u16 in a big
setup block after the per-mode record 0xd2eda8). 0xd43aee (via veneer 0xed2e78): recording setup, w / h at +0x2c /
+0x2e of r4+0x174. enc2 bisects: 24p gives 2304x1728 to the encoder setup only, 30p to the recording setup only.
enc2 result: 24p (encoder setup 2304x1728) hangs (P1080361/363 .mdt); 30p (recording setup only) records a normal
3328x2496 clip (P1080362). Cause found: postboot2 0xd4f370 whitelists the encoder size (1920x1080, 1280x720, 3840 /
4096x2160, 3328x2496, 3504x2336, 2880x2880) and turns any other size into 640x480 (+0x2c / +0x30), plus a secondary
size (1440x1080 for 3328x2496) and a class (6). A second list at 0xd5adf0 gives a size code. nat4: resizer + encoder
size 2304x1728 and both lists' 3328 / 2496 compares changed to 2304 / 1728 (cmp.w #0x900 / #0x6c0).
nat4 result: still hangs (P1080364 .mdt). The whitelist is at most part of it. postboot5's 3328 / 2496 constants are
network code ("recordScheduleID", "dlna:PN"), not related. enc3 (diagnostic): 24p gives the encoder setup 1920x1080
(a stock size, wrong for the mode): records -> the encoder checks a value list; hangs -> the setup must agree with
per-mode state. 30p = nat4 via the hook, tag photographed during the hang.
enc3 result: 24p (encoder setup 1920x1080) gets further: the recording dot flashes, but nothing is written
(P1080365 .mdt, 0 B) and stop hangs. 30p (2304x1728 everywhere, whitelists patched): no dot, hang (P1080366 .mdt).
Reading: a known size passes more checks than 2304x1728 (so more size lists exist past the two patched), and even a
known size hangs when it disagrees with the mode (buffers / recording setup sized for 3328x2496). Card back on safe4.
mk1 (14 call-site markers on the record-start path, tag shows first-hit order): 25p (stock size, records), 24p (encoder
setup 1920x1080, hangs) and 30p (2304x1728, hangs) all show the same order "b c 0 3 a 4 5" and 2 size calls:
recording setup (b), encoder setup entry (c), per-mode record (0), 0xd31ff6 (3), size code 0xd5add4 (a), 0xd32a4e (4),
hand-off blx 0xdd9c84 (5, ARM). Markers 6-9 (callers of the whitelist 0xd4f2fe) never fire: that list is not on the
movie path, so nat4's whitelist patch was moot. Conclusion: the setup path completes identically; the hang is after
the hand-off, inside the ARM encoder engine (0xdd9c84 onwards), which has its own size handling or buffers. A known
size (1920x1080) gets further there (recording dot) than 2304x1728.
**Native parked (19 Dec, user decision).** Full Sensor records 3328x2496 (upscaled). Resume point: the ARM encoder
engine after the hand-off 0xd2f48e -> 0xdd9c84 (postboot2); test code in opengate.c behind OG_NATIVE_TEST (1 nat,
2 encoder only, 3 caller log, 4 enc3, 5 mk1 markers), all off.
**9:16 dropped (19 Dec, user decision).** Turning the camera gives native 2160x3840; a 9:16 mode would read at most
~1940x3448 of the landscape sensor (upscaled) and hit the same encoder size blocker as Native. Open gate 4:3 cropped
to 9:16 (~1404x2496) covers vertical from one clip; a 9:16 frame guide comes with step 3.

"Estimated" rows come from the throughput, not a direct measurement.

Measured 19 Dec by image registration (SIFT + RANSAC, 100+ matched points per pair, tripod, same scene): native 4K 24p
(P1080278) and native 4K 30p (P1080279) have the identical field of view; open gate 24p (P1080280) has the same width
(100.0 %) and 133.4 % of the height. So native 4K reads 4128x2322 at both rates (287 Mpx/s at 30p, the stock rate), and
the 4:3 30p crop (3568 wide) was 86 % of the native width.

Open gate at native width (4128) per rate, within the proven <= 307 Mpx/s: 24p 4:3 (works); 25p 3:2 4128x2752
(284 Mpx/s, safe) or 4:3 (319 Mpx/s, between proven 307 and tearing 380: needs a test); 30p at most ~4128x2480 (+7 %
height, little use). More at 30p needs a reduced readout of the whole sensor.

Sensor readout modes (19 Dec, mode table 0x6fd57c = {id, descriptor} for 11 modes; factors = descriptor +0x12..+0x18):

| Mode | Factors | Delivers | Used for |
|---|---|---|---|
| 0, 1 | 1:1 | 4644x3506 | full resolution (1 = the 24p open gate chain) |
| 2 | 2x2 | 2320x1352 (16:9 strip, ~4640x2704 of sensor) | FHD 24/25/30/50/60p (LVM 26/27/28) |
| 4 | 2x2 | 2320x1750 (whole sensor, 4:3) | photo live view, LVM 2/18/19 at 40/30/25 fps |
| 3, 5, 6 | 3x5, 3x9, 3x20 | 1547 wide | high-speed / AF modes |
| 7 | 1:1 | 4644x1324 strip | probably Extra Tele Conversion |
| 8 / 9 / 10 | 1:1 | 2400 / 2600 / 2740 rows (8 = 4K 30/25p, 9 = 4K 24p, 10 = full-width 30/25p, camera id 0xd) |

FHD is a 2x2-reduced 16:9 strip (crop 1.28 for 4:3, as measured with full1), not the whole sensor and not line skipping.
A whole-sensor 4:3 reduced readout exists (mode 4); its 30p timing row (4, 2997) is stock, a record test is open. The
only 4:3 file sizes are 640x480 and 3328x2496 (no 1440x1080 / 1920x1440 in the YUV switch), so mode 4 would be upscaled
1.43x. The sensor line time is fixed: VMAX x rate = about 85.7k lines/s (2860 at 29.97, 3402 at 25, 3575 at 23.976).

30p 3:2 tests (19 Dec, Rec Quality 4K 30p -> key 0x93 3504x2336, opengate.c W32), hand-wave motion test, seams counted
per frame (straight hard edges in smooth areas; native P1080292 and 24p open gate P1080293 both 0):

| Build | Readout | Width / height vs native 4K (SIFT) | Mpx/s | Result |
|---|---|---|---|---|
| og32a | key 0x93 only (sensor mode 8) | 84 % / 99 % (1:1 crop) | 245 | clean, no gain |
| og32b | mode 10 (LVM 22 -> 34), 4056x2704 | 98.3 % / +16.5 % | 329 | 35/315 frames purple (white balance) in bursts |
| og32c | mode 10, 3920x2614 | 95.0 % / +12.6 % | 307 | stale tiles in 92 frames, all after ~13 s of recording |
| og32d | mode 10, 3792x2528 | ~92 % / +9 % | 287 | 1 stale-tile frame in 55 s; rare left/right half offset at the centre seam in fast motion |

At the same Mpx/s 24p holds (306, P1080293 clean) and 30p does not (307 degrades after ~13 s): 30 fps adds a per-frame
cost. 287 Mpx/s (the native 4K 30p rate) is the practical 30p limit.

Mode 4 record test og34a (key 0x95, all 4K 30p rows -> LVM 18, raw/capture 2304x1728): mode 4 did not engage. P1080296
was a 1:1 crop of about 56 % x 74 % of native 4K, first frame garbage, crop position jumping per frame. LVM 18 is a
photo live-view entry (drive 0x1000000d, family 1; a994 {2,0}), not a movie one. In progress: og34b builds a new LVM 37
the way the 24p LVM 36 is built (sensor mode 4, 29.97, a994 {3,1}, movie drive 0x40000024) and points the 4K 30p rows
at it. Sensor setup reads its mode through 0x297e72 (LVM struct +0x24 -> 0x6f86a4 table), callers 0x1119c4..0x111a44;
the camera id comes from 0x297704 (0xa/0xb/0xd = 4K rows).

Mode 4 / 2x2 record tests, 19 Dec (live LVM readout on the Open gate tag: a b.w hook on 0x297e72 lists every LVM
other than 0 used since apply; live view itself uses LVM 4 (mode 5) and 6 (mode 7), the record LVM appears at start):

| Build | Path, LVM | Result |
|---|---|---|
| og34b | 4K 30p, LVM 37 = mode 4, movie drive 0x40000024, stock mode-4 timing | 37(4) engaged; purple, crash ~20 s, stop dead |
| og34c | same + guessed mode-4 movie record/sub-table at 29.97 | greyscale then purple, crash ~20 s |
| og34s2 | 4K 30p, LVM 37 = stock FHD mode 2 at 59.94 (drive 0x40000005) | 37(2); glitches 30 s, crash 35 s (60 fps into a 30p path) |
| og24s | 4K 24p, LVM 36 = stock FHD mode 2 at 23.98 (drive 0x40000008) | 36(2); 45 s clean, stops (P1080306) |
| og24m4 | 4K 24p, LVM 36 = mode 4, new timing row (4, 2398), mode-4 record + FHD 24p sub | clean stop, blue = 0 (P1080307) |
| og24m4b | same, FHD 24p record 0x6fbedc as is | normal colour, clean stop (P1080309) |
| og24m4c | same, capture 4592x2584, raw 2296x1292 | same view (P1080311) |

Findings: mode-4 timing records (rows 4 / 12) have no movie sub-table (record +0x1c = 0); the record field set of
the FHD 24p record fixes colour. Field of view (P1080311 vs native P1080308, 69 SIFT inliers, full affine): 55.8 % x
55.7 % of native, stretched 1.34x vertically = the raw size 2296x1292 in 1:1 sensor pixels. The capture request change
did nothing. So in the 4K record chain the readout is 1:1 whatever the sensor mode; the 2x2 reduction of FHD comes from
the FHD chain (quality key / engine modes), not from the sensor mode number.

Correction (same day): 0x127846 returns one size, the readout window in sensor pixels (FHD 16:9 = 4128x2322 at
0x127988); r7 / sb there are scale references for types 7 / 8 only, so the "capture request" patches did nothing.
The sensor mode does the 2x2 reduction. Follow-up tests (4K 24p path, LVM 36 = mode 4, timing row 22 = (4, 2398) -> a
copy of the FHD 24p record 0x6fbedc):

| Build | Change | Result vs full-sensor photo (P1080314 / P1080318) |
|---|---|---|
| og24m4d | window 4592x2584 | 100 % width, rows to ~3179 only, bottom 12 % torn (P1080312) |
| og24m4e | sub-table rows 1316 -> 1716 | no change (P1080313) |
| og24m4f | sensor window case 0x14321e widened | no change (P1080316): mode 4 does not use that case |
| og24m4g | drive 0x40000008 -> 0x1000000d (mode 4's own) | no tear, 100 % x 75 %, 36 s clean (P1080317) |
| og24m4h | window 4592x3444 | **whole sensor: 99.9 % x 99.9 %, aspect 1.001, 0 torn rows, 1 seam frame of 648, stops normally (P1080319)** |

So 24p true open gate works: mode 4 (2x2), drive 0x1000000d, FHD 24p record and sub-table, window 4592x3444 ->
3328x2496 (upscaled 1.45x, 2296x1722 delivered, 95 Mpx/s). Next: the same at 29.97 in the 4K 30p path.

og30m4a (4K 30p path, LVM 37 = mode 4 29.97, drive 0x1000000d, timing row 12 -> FHD 24p record copy with VMAX 2988 /
0x0a 781, sub rows 1716 + mode 8 29.97 fields, window 4592x3444): first recording after boot crashed before 20 s
(P1080320.mdt, 0 bytes). After a reboot and one 24p recording, three 30p clips were clean: P1080323 (6 s), P1080324
(17 s), P1080325 (45 s, 1350 frames, stopped normally): 99.9 % x 99.8 % of the full-sensor photo, aspect 1.001, 0 seam
frames. Follow-up: 30p straight after boot crashed at 20 s; after a 24p recording, 30p crashed at 41 s: a crash after
a variable time (20-45 s), not a first-recording one. Suspect: sub-table 0x4a, which doubles at the 29.97 / 59.94
family in every stock table (1:1 0x12 -> 0x24; 2x2 0x25 -> 0x4b) and was left at the 23.98 value 0x25. og30m4b: 0x4b. Result: same 20 s crash
(boot straight to 30p, MF). Audio vs video length in P1080325 (45.08 vs 45.05 s) matches native: no frame-rate drift.
og30m4c (the 29.97 readout + timing in the 3:2 key 0x93 path that runs 55 s with mode 10): same 20 s crash, so the
29.97 timing values are the cause, not the key 0x95 chain. og30m4d bisect: the working 24p sub-table, only the record's
VMAX 2988 / 0x0a 781 at 29.97. Result: same 20 s crash, so the record is the cause. og30m4e: 0x0a back to 792, only VMAX 2988. Result: crash at 20-22 s. Difference left with the working 24p: 24p
uses a new timing row 22, 30p overwrote row 12 (4, 2997), the one photo live view (LVM 18) uses. og30m4f: row 12 stock,
30p gets its own row 22 (4, 2996) and LVM 37 fps x100 2996. Result: crash at 22 s.

Readout time (rolling-shutter skew of a vertical edge in pans, lean vs per-frame shift, linear fit over both pan
directions so camera tilt cancels): native 4K 24p (P1080336) 24.6 ms +- 0.6, whole-sensor 2x2 24p (P1080335) 17.7 ms
+- 0.6. The whole-sensor 2x2 readout fits well inside a 33.4 ms 30p frame: sensor timing does not cap open gate at 24p.

The LVM tables run to 58 slots, not 38, and there are two more per-LVM tables (8 B each): 0x6f8b2c ({2,1} almost
everywhere, {3,1} at LVM 6) and 0x6f8cfc. 0x6f8cfc +4 is a frame-rate class on the video LVMs: 3 = 30/60 (LVM 22, 26,
34), 4 = 25/50 (LVM 35), 5 = 24 (LVM 24, 28). Free slots 36 and 37 both ship {1,5}: right for the 24p set at 36, wrong
for the 30p set at 37. og30m4g: 0x6f8e28 (slot 37 +4) 5 -> 3.
Result: one clean run, P1080337 straight after boot: 3328x2496 29.97p, 51 s, 1530 frames, 0 seam frames, audio = video
length, stopped normally. og30m4h: the bisect leftovers back to the 29.97 values (record 0x0a 781, own sub-table with
the 29.97 fields), rate class kept.
og30m4h: crash at 19 s (a photo taken first). og30m4g again, cold boot, nothing first: glitches at 17 s, crash at 19 s.
So og30m4g's clean run was luck, like P1080325: **30p whole sensor still crashes at 17-22 s**, with the odd long clean
run. The rate class patch stays (it matches the stock pattern) but is not the fix. Rule from here: "fixed" = two clean
45 s+ runs, each from a cold boot. The glitches grow (purple flashes > noise > freeze): a pipeline falling behind.
Mode 4 24p works, mode 10 30p (3:2, more raw pixels, downscaled) works; mode 4 30p fails, and it is the only one that
upscales (2296x1722 -> 3328x2496). og30m4i: the LVM diagnostic hook off (og_diag 0), tag back to its normal text, to rule
out load from the hunt itself.
Result: crash at about 20 s, so the hook is not it. og30m4j: the same mode 4 29.97 readout in the FHD 30p path (qid 0x14,
rows 0x6f842c / 0x6f8468 LVM 26 -> 37), file 1920x1080 (4:3 squeezed): downscale instead of upscale. Two clean
cold-boot runs = the upscale to 3328x2496 at 30p is the limit; a crash = mode 4 at 29.97 itself.
Result: glitches at 16 s, freeze at 19 s (also at shutter 1/100 in M, so exposure length is ruled out). Mode 4 at 29.97
fails whatever the output size, aspect, record, sub-table or key: 30p whole sensor 2x2 is blocked for now.
og25m4a: whole sensor at 25p. Rec Quality table (flash 0x80d9a0, 32 B entries {qid, format, res, rate, ..}): 4K MP4
0x28 = 30p, 0x29 = 25p, 0x2d = 24p; FHD 0x12 60p, 0x13 50p, 0x14 30p, 0x15 25p, 0x35 24p. 4K 25p rows 0x6f82ec /
0x6f851c (LVM 23, mode 8) and 0x6f85f8 (LVM 35, mode 10) -> 37. W30M is shared (og_rate_fix sets aspect qid 0x29,
fps 25, fps x100 2500, rate class 4, timing row 22 rate 2500, record = og24m4h's with VMAX 3582). .data is at its 8 KiB
limit: W34 / W30T / W30F are out of the build.
Result: glitches at 18 s, crash at 21-23 s. So 25p fails like 30p; only 24p (LVM 36, key 0x96) survives.
og25m4b: W30M (25p and 30p) moved to LVM slot 36, the slot the working 24p uses (class 5 -> 4 / 3 at 0x6f8e20).
Result: **25p works.** P1080344 (52.8 s, 1320 frames) and P1080345 (54.7 s, 1368 frames), both 3328x2496 25p, 0 seam
frames, stopped normally. So LVM slot 37 itself caused the 17-22 s crash, not the rate: some table or runtime state
indexed by LVM that is wrong for 37 and right for 36 (not 0x6f86a4 / 0x6f878c / 0x6f8800 / 0x6f8874 / 0x6f8a44 /
0x6f8b2c / 0x6f8cfc, all patched or equal). Every 30p mode-4 test so far ran in slot 37. Next: 30p in slot 36 (this
build). Tag: first showed "24p crop 1.11" after the frame-rate switch, right text after setting Rec Quality again.
30p in slot 36, run 1: P1080346, 3328x2496 29.97p, 46 s, 1380 frames, stopped normally; the 11 flagged seam frames are
a hand moving through the frame (checked by eye). Needs a second cold-boot run before it counts as working.
Run 2: P1080347, 3328x2496 29.97p (30000/1001), 62.6 s, 1875 frames, stopped normally. **30p whole sensor works.**

**Whole-sensor 2x2 open gate (sensor mode 4, LVM slot 36): 24p, 25p and 30p all record 3328x2496 4:3, confirmed.**
P1080347's 32 flagged seam frames: all hand / headphone motion or static frames that look clean (checked by eye).
Open: the user saw Synchro Scan stop cancelling LED banding about 11-12 s after the hand left the frame. Not visible in
sampled frames; a stationary ~63-row ripple (~0.5 %) sits in the cup area throughout. Suspect: the shutter -> lines
conversion uses the timing record's line time, and our record is a hybrid (FHD 24p record, mode 4 drive).
Follow-up, same scene and lights: P1080348 (open gate 30p) and P1080349 (native 4K 30p) both show no banding burst
(user, by eye). Parked: seen once (P1080347 ~12.4-13.3 s, ~1 %, about one second), not reproduced. Revisit if testers
report it.
Also open: one boot freeze on the "!" screen.

Open gate menu (19 Dec, b2f7b2c): rows Open Gate (Off / 4:3 / 3:2) and Image Area (Auto / Crop / Full Sensor); tag, toast,
menu preview and S9 help built from one descriptor; sensor diagram drawn from numbers. Run 1 (menu1 build):
P1080350 3:2 Auto -> Crop 1.21x 30p, 3504x2336 29.97p, 65 s, 1950 frames. P1080351 4:3 Full Sensor 24p, 3328x2496
24.00p, 49 s, 1176 frames. P1080352 4:3 Full Sensor 30p, 3328x2496 29.97p, 53 s, 1575 frames. All frame counts match
the length. Image Area Crop <-> Full Sensor without reboot: tag follows. 25p not run (needs Frame rates + 25p / 50p
and a restart). Bug: with Open Gate Off the preview still drew the 4:3 set; fixed in menu2 (Off = dashed 4K 16:9 box,
"OPEN GATE OFF").
Run 2 (menu2): Off preview correct (dashed 4K box). P1080353 4:3 Crop 24p, 3328x2496 24.00p, 55.5 s, 1332 frames.
P1080354 4:3 Full Sensor 25p, 3328x2496 25p, 47 s, 1176 frames. Peek bar and 3:2 diagram fine. Bug: preview note text
ran into the card caption; menu3 caps the diagram height so three lines fit above it.
Run 3 (menu3): NOVA preview (3:2: Sensor / File / oversampled) and S9 help diagram (4:3 Full Sensor, 2x2 checker) correct.

Why the file is 3328x2496 and not the 4128x3096 the sensor reads:

- **Encoder frame size.** H.264 level 5.1/5.2 allows at most 36,864 macroblocks (16x16) per frame, about 9.4 MP.
  4128x3096 is 258x194 = 50,052 macroblocks, over the limit. 3328x2496 is 208x156 = 32,448, inside it.
  Stock 4K 3840x2160 is 32,400.
- **Fixed output sizes.** The resizer only knows the sizes in the YUV size switch 0x18d838: 640x480, 1280x720,
  1920x1080, 3840x2160, 3504x2336, 3328x2496, 2880x2880 and 4096x2160. 3328x2496 (the 4K Photo 4:3 size) is the largest
  4:3 entry.
- **Downscaling is the better result.** The resize averages 4128 sensor pixels into 3328 file pixels. The picture is
  sharper and less noisy than a 3328x2496 read straight off the sensor.
- **Larger 4:3 file.** About 3520x2640 (220x165 = 36,300 macroblocks) is the largest 4:3 size inside the encoder limit,
  +6 % per side. It is not in the size table. Getting it means patching a new resizer entry, and whether the hardware
  accepts it is unknown (work order step 7, "Native").

Why the crop is 1.11 and not the full sensor: the readout and processing path handles about 300 Mpx/s.

| Readout | Rate | Result |
|---|---|---|
| Stock 4K 30p | 287 Mpx/s | clean |
| 4K Photo 30p, 3568x2676 | 286 Mpx/s | clean |
| 4128x3096 @ 24p | 307 Mpx/s | clean |
| 4592x3448 @ 24p (full sensor) | 380 Mpx/s | bottom quarter torn in 61 of 95 frames (og15) |

The 4K Photo mode is cropped for the same reason. Full-sensor 4:3 is only possible with a reduced readout (FHD path,
about 1800x1352 raw), which is planned as Image Area "Full".

The camera cannot play open gate clips back yet; they play on a computer. After recording, the GX80 "24.00p" repair
(expo.c c24_fix_poll) still runs and rewrites the clip. The clips still decode cleanly; this is to be revisited at step 9
(playback).

LCD shape (step 2, tested on the camera, clip P1080251: 3328x2496, 4:3, 264 frames clean): with open gate the LCD
showed the 4:3 picture stretched into the 16:9 window. Two changes, both only while open gate is applied:

- **Before recording:** the live-view format chooser's call at 0x271386 goes to NOVA. It returns 0x123 (the 4:3 family)
  when the camera is not recording and not in 4K Photo, otherwise the camera's own answer. This is the G80 twin of
  upstream PR #18 (GX85).
- **While recording:** the movie display ratio at 0x13d162 changes from {16,9} to {4,3}. The LCD frame is fitted to that
  ratio (720x404 becomes 640x480), and the record format stays 0x315.

Dead ends, all tested on the camera:

| Change | Result |
|---|---|
| Format 0x123 during movie recording (plain patch, or record start reusing the standby format) | the picture froze, battery pull |
| LCD layer display size 640x480 through set_layer | no scaling: the image was drawn 1:1 with garbage rows |
| Format 0x30d -> 0x11a at 0x1ef726 | no effect |

The LCD buffer size comes from the display-ratio fit in 0x18d8de -> 0x26f7be.

Live view tag: two lines at the top centre, for example `OPEN GATE 4:3 · 24p · crop 1.11` over
`4128×3096 › 3328×2496 · oversampled`, amber when paused. Its sprite borrows the menu's band buffer (no BSS room left on
the G80), and it uses the chip's free-spot placement. The Barlow font has no '→' glyph: use '›'.

### Picture shape on LCD / HDMI / EVF (19 Dec 2026, tested on the camera, build isod2)

Round lens cap in frame, HDMI through an Elgato capture.

| Mode | HDMI standby | HDMI recording | LCD standby + recording | EVF |
|---|---|---|---|---|
| 4:3 Crop 24p | 4:3 pillarbox, round | same | 4:3, round | 4:3, HUD wrong (below) |
| 4:3 Full Sensor 30p | 4:3, round, but the **crop view** (about 1.11x tighter) | full sensor | full sensor, same view in both | not checked |
| 3:2 Crop 30p | correct | correct | correct | not checked |
| Off 30p | correct | correct | correct | not checked |

Open:
- ~~EVF: NOVA HUD drawn in LCD coordinates~~ FIXED 19 Dec (evf2, user-verified): the EVF shows the whole 1024x768
  OSD surface, the LCD its top-left 720x480. The menu (g_present_evf) and every HUD read/write (hud.c EX/EY/PX,
  ev_get/ev_put) are scaled x 64/45, y 8/5 while S2+0x24 is set; hud_image_rect maps the EVF picture back to LCD
  pixels. Small offsets remain (the 100Hz label next to the shutter value): accepted.
- **Full Sensor standby shows the crop view after a cold boot** (LCD and HDMI); at record start it widens to the full
  sensor, and a Rec Quality round trip (4K 30p -> 25p -> 30p) fixes standby too. Cause: NOVA applies the set after the
  camera has started live view, and the camera rebuilds the sensor mode only on a Rec Quality change. Only with HDMI
  connected at cold boot: a boot without HDMI is correct, and HDMI plugged in later keeps the full view.
  Tried 19 Dec (opengate.c OG_RELATCH / OG_DIAG, both off): the cached LV format 0x1d9dc7a reads 0x315 in every case
  (not the cause); calling the Rec Quality setter 0x334ad8 + change request 0x1f694a(1) / 0x1f66ec(1) on the UI task
  does rebuild live view (25p came up wide), but the step back to 4K 30p stays cropped, also with the 30p set applied
  before the switch (ogr5). PARKED 19 Dec (user). Workaround: boot without HDMI, or switch Rec Quality away and back
  by hand. A fix must not delay live view at boot.

## Frame guides on the G80 (18–19 Dec 2026, tested on the camera)

- With Open gate active the guides follow the 4:3 picture (40,0..680,480). New option "16:9 + 9:16" (G80 only): solid
  16:9 lines, dashed 9:16 lines (12 px dash / 12 px gap) over the full picture height.
- **Drawn "under" the icons, inside the UI plane.** Guide pixels go only where the OSD is empty (alpha < 16) or already
  holds a guide pixel; camera icons and NOVA readouts stay on top, cut to their own pixels. Guide pixels carry their own
  colour code (`HUD_UNDER_MARK`), so removing them never touches a camera pixel, and other NOVA elements treat them as
  empty. They are added to each finished frame in the swap hook; the frame on screen is written only after 150 ms
  without a swap. Writing it every tick (under1) fought the camera's redraws: flicker, ISO numerals covered.
- DISP: in the camera's "no info" views (0, 10, 11, and the G80-only 14 = no info + histogram) NOVA hides its
  information (chip, Open gate tag, ISO/EV tag, 100Hz label); guides, darkening, safe area and recording frame stay.
  Seen on the G80: 3 = info + histogram, 13 = info + level gauge + histogram (same values as the GX80).
- **A real layer between live view and UI: not usable.** The display block has video planes PIC1/PIC2 and graphics
  planes A, B, C, D (= UI, id 6), E (id 7, the UI on HDMI) and F (id 8). F is never sourced or enabled by the firmware.
  Test (pf1–pf4): plane F set up through `0x1984be` with the plane-E struct (bus address needs bit 0x10000000, like the
  UI plane's `0x1564ed00`), enabled through v[9] in the visibility hook. Registers read back correct (shadow block
  0x1db3c78 + 0x1e0..0x20c), but the strip never showed as a layer, also with the live picture off. Its colours only
  appeared inside NOVA's opaque white EV/ISO numerals, away from its position (red/yellow flashes). Dead end; test code
  removed. Planes A–C are above the UI (A = histogram/level gauge).

### Native-pass guides and darkening (19 Dec 2026, tested on the camera)

NOVA's frame guides and the darkening outside them are now drawn by the camera's own GUI pass, behind its icons:

- Hooks in postboot1 (base 0x920000):
  - The Guide Line dispatcher at 0x9f896e (entry `fe b5 04 46`, continue at 0x9f8972).
  - The clipped single-icon redraw call at 0xa2cfd0 (`bl 0xa2cdbc`, bytes `ff f7 f4 fe`).
- fill_rect at 0x9fb9f8 takes (y0, y1, x0, x1, palette index, mode 0).
  - Units are 360x240: 1 unit = 2 LCD px, ends exclusive.
- GUI palette at 0x3dec718: 512 RGBA words, premultiplied. Slots 0x10b..0x1ff are zero.
  - NOVA uses 0x1f0 for the lines and 0x1f1 for the darkening.
- Opaque colours are written exactly. A see-through colour loses its low channel bits: 0x00010066 came out as 0x00000066.
  - So the darkening's mark is plain black with the level's alpha.
- NOVA's readouts treat these mark pixels as free:
  - They blend their soft edges onto them and restore them when they move.
  - A readout the camera partly repainted with the band counts as still NOVA's (`only_ours`).
  - The dim of the camera's own EV/ISO digits leaves mark pixels alone.
- Black darkening is not offered on the G80: the NOVA readouts kept flickering on it. 20–80 % are steady.
- A new guide shape, darkening level or colour needs a full repaint. NOVA queues FW_REDRAW (0x1f67fc, UI task) once the
  NOVA menu is closed. Tested: shows at once, nothing else blinks.
  - The LV full repaint itself is pb1 0x9e7e26, reached from the GUI state handler 0xa0ebd8 (case 4).

## Known issues (open)

- **HDMI standby crop view in Full Sensor**: see "Picture shape on LCD / HDMI / EVF".

- **EV/ISO readout flashes yellow/red while the back wheel turns** (FIXED 21 Dec, 3ac307f: torn sprite read, see Roadmap; kept for history) (seen 19 Dec; also on build 7577696, so older than
  the frame guide work; more often with frame guides on). Yellow/red are the camera's own exposure-popup colours
  (value changing / out of range). Tried without effect: the readout on top of native UI pixels (`force`), and kept
  visible during the firmware's message state. Likely the camera draws that popup on an overlay plane above the UI
  plane (A/B/C, see "Frame guides on the G80"), which NOVA cannot cover from the UI plane. Next: find which plane
  carries it and mask it in `disp_vis_hook` while the readout shows, or move the readout.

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

## Beta install (path B: G80 in the installer app)

Goal: a beta tester installs without the command line, and no copyright-sensitive file is shared. Two tiers of
shareability: (1) the NOVA payload is the team's own code, freely shared; (2) Panasonic's official G80 firmware the
tester downloads themselves. The G80 AES content key is now built into the installer (`gx80inst/_modelkeys.py`,
MC361), a deliberate decision (14 Dec): the key is recoverable from any G80 over USB and upstream already ships the
GX80 key the same way, so a tester needs no separate code — they supply only Panasonic's own file.

| Phase | What | State |
|---|---|---|
| 1. Per-model key from a local file | A firmware profile with an `aes5` block builds packages with a content key. The G80 key is now built in (`_modelkeys.py`); other models can still supply a local `*.key`. Every later camera (TZ90/GX7/GF7) reuses this seam. | Done |
| 2. G80 firmware profile in targets.json | The G80 (MC361, v1.6) profile: version word, identity, packages (`key`, `loader6`), routes, settings/battery/block addresses. Block SHAs captured from live reads. | Done |
| 3. G80 install flow | The G80 writes the project pubkey into RAM at the update prompt in normal mode. The RAM-key apply locates the official key at either boot-layout offset (0x1ce/0x2ce). | Done, verified on a G80 (15 Dec) |
| 4. Uninstall / recovery | Back-to-Panasonic path (restore package). | Done, verified on a G80: a full install → boot → remove → stock cycle ran 15 Dec. Pull the card to disable instantly (no flash). |

G80 key: the MC361 content key is intentionally built into `_modelkeys.py` (14 Dec decision). The 32-hex strings in
targets.json are firmware SHA-256 hashes, not keys. See `installer/project/keys/README.md`.

## Open gate quality check (19 Dec)

Tripod, static scene, f/2, ISO 800, 1/30, 15 mm, 10 s per mode. Each clip is averaged over 60 frames (noise), aligned
to stock 4K 30p (SIFT), and the 4K frame is blurred until it best matches (SSIM). "Detail" = share of 4K's linear
detail on the same subject; the method's spread is about ±0.06 (stock 4K 24p scored 0.92).

| Mode | Bitrate | View (sensor W × H) | Detail vs 4K |
|---|---|---|---|
| 4K 30p / 24p stock | 94 Mbps | 90 % × 67 % | 1.00 / 0.92 |
| FHD 30p 20M / 60p 28M | 20 / 28 Mbps | 100 % × 75 % | 0.36 |
| Full Sensor 2.3K 30p | 94 Mbps | 100 % × 100 % | 0.42 |
| Crop 1.11x 4:3 24p | 94 Mbps | 90 % × 90 % | 0.98 |
| Crop 1.21x 3:2 30p | 94 Mbps | 83 % × 73 % | 0.92 |

- Crop modes keep 4K detail and add height: clearly useful.
- Full Sensor 2.3K: about 17 % more linear detail than FHD, at 42 % of 4K, with the widest view. FHD class, not 4K.
- Panning (single frames, rough): all modes keep 72–77 % of their static detail; no open-gate-specific artefacts.
- 4K bitrate is fixed at Camera on the G80 (feat.c br_apply, not ported).
