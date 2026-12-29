# Changelog

All notable changes to NOVA are documented here.
The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and NOVA uses
[Semantic Versioning](https://semver.org/). Each release lists the archive's SHA-256 and the
loader API level it requires.

## [Unreleased]

## [1.0.18-g80-beta] - 2026-12-29

Lumix G80 / G85 / G81 / G8 (firmware 1.6; and factory firmware 1.61, experimental). Beta.

Archive: `NOVA-1.0.18-g80-beta.zip`, SHA-256 `f975d4d12c21527ea5631cc99c0397261b6feafe902bb8bc44b282a9ab4b8974`, loader API level `1`

### Changed

- G80: picking *V-Log L V-Gamut* or *V-Log L lift* in the Live LUT list now loads the matching V-Log L film. Before, the
  table went on top of the Photo Style curve, which gave neither V-Log nor the Photo Style. When another film is
  loaded, NOVA asks first. Stepping through the LUTs with left and right skips these two entries.

### Fixed

- G80: Strength no longer weakens V-Log L. A V-Log L film always uses the full V-Log curve.
- G80: the NOVA menu no longer flickers after switching from the viewfinder back to the rear screen. It now redraws
  at once for the new screen.

### Translations

- The S9-style menu values (quality, metering, shutter type, grid lines and others) can now be translated. Simplified
  and Traditional Chinese have them. Sizes, codes such as AFS or RAW, and Photo Style short names stay as the camera
  shows them.
- The new V-Log L texts in all 23 languages (machine-assisted).

## [1.0.17-g80-beta] - 2026-12-24

Lumix G80 / G85 / G81 / G8 (firmware 1.6; and factory firmware 1.61, experimental). Beta.

Archive: `NOVA-1.0.17-g80-beta.zip`, SHA-256 `942fafaacfd21eb007ddbaa6ca94ef7f1921cb25f041548be791190e8032e307`, loader API level `1`

### Changed

- Peek (DISP) in the Live LUT menu shows View Assist. Up and down turn View Assist on and off. Left and right step
  through the LUTs as before.

### Fixed

- The View Assist LUT stays the same after a card swap or format. NOVA finds it by name. When NOVA copies itself to
  a new card without Keep NOVA, it also copies the View Assist LUT. Before, View Assist could show another LUT or
  turn off.
- Keep NOVA for swap/format now also works when the new card has an older NOVA. The update writes the kept files
  too, so the full LUT pack comes back. Before, the update replaced only NOVA and the card kept its own LUT pack.

## [1.0.16-g80-beta] - 2026-12-24

Lumix G80 / G85 / G81 / G8 (firmware 1.6; and factory firmware 1.61, experimental). Beta.

Archive: `NOVA-1.0.16-g80-beta.zip`, SHA-256 `870dc307fb626351123d7a65f8778ca82fff3e89b28cc86e4d377c98ecf00b72`, loader API level `1`

### Added
- **16:9 full width 4K (24p and 25p).** Open Gate > 16:9 full width uses the whole sensor width, scaled to
  3840×2160 (about 11 % wider than the camera's 4K). Not at 30p. Pauses with 4K Photo or E-Stabilization.
- **View Assist.** A second LUT on the monitor and viewfinder only; the recording is not changed. PLAY on a Live
  LUT row sets or clears it. Option View Assist in playback, with a VIEW tag.
- **Rack focus.** One NOVA Fn button sets point A and point B, then glides between them (0.5 to 5 s, Smooth or
  Linear), also while recording and on a touch Fn.
- **AF speed in video.** Continuous AF speed while recording, from a quarter to three times normal.
- **A NOVA function on every Fn button** (Fn1 to Fn11, touch tabs and the rear dial press).

### Changed
- Power-off screen: when 30p / 60p are unlocked, a line under the camera's "!" says it is harmless.
- Open Gate and Image Area menus show a preview of every choice; 16:9 frame guide and GATE tag for full width.
- The S9-style menu uses the camera's own font. Frame guides stay in the idle standby screen.
- No more NEW or SOON labels; rows that do not work on the G80 are hidden.
- All new texts in 23 languages.

### Fixed
- Frame guide 16:9 + 9:16 showed nothing on a 16:9 picture (4K, FHD, 16:9 full width). It now shows the 9:16 lines there.
- In Creative Video the frame guide followed the photo Aspect Ratio (for example 3:2) instead of the 16:9 picture.

### Known issues
- View Assist also colours the camera's own icons and the red recording frame on screen. Recordings are fine.

## [1.0.15-g80-alpha] - 2026-12-23

Lumix G80 / G85 / G81 / G8 (firmware 1.6; and factory firmware 1.61, experimental). Alpha. Installer-only release.

Archive: `NOVA-1.0.13-g80-alpha.zip` (card files unchanged; About still shows 1.0.13), SHA-256 `fdda57141b62053e594012476cc59fe2850c0e1c508b8ec2926f2c32718357d7`, loader API level `1`

### Fixed
- **Reconnect after a firmware update.** If the computer could not find the camera after an update, the installer
  told the user to switch the camera off and on, even though it might still be writing its firmware. It now says to
  look at the camera first, wait while a progress bar is showing or the screen is busy, and only switch off and on
  once the camera has been on its normal screen for a while. Reported by FFEI6221 (mockery903/nova#1).
- **Update and Remove confirm screens.** They promised that the camera keeps its old firmware if the progress bar
  stops early. That is only known for an error before the bar starts. They now say so, and tell the user not to
  switch the camera off once the bar is moving, even if it seems stuck. Reported by FFEI6221 (mockery903/nova#1).

## [1.0.14-g80-alpha] - 2026-12-23

Lumix G80 / G85 / G81 / G8 (firmware 1.6; and factory firmware 1.61, experimental). Alpha. Installer-only release.

Archive: `NOVA-1.0.13-g80-alpha.zip` (card files unchanged; About still shows 1.0.13), SHA-256 `fdda57141b62053e594012476cc59fe2850c0e1c508b8ec2926f2c32718357d7`, loader API level `1`

### Fixed
- **Firmware 1.61 camera check.** The 1.61 profile in 1.0.13 still carried firmware 1.60's RAM block hashes and
  public-key offsets, so on a 1.61 body the installer stopped safely at the camera check and never wrote anything.
  It now uses the real 1.61 values: version block `0xa0000`, hook block `0x2c9c00`, and the update-verify public
  key at offsets `0x24e` / `0x34e` (shifted +0x80 from 1.60). Checked against read-only captures from two 1.61
  G85 bodies. Contributed by FFEI6221 (mockery903/nova#3).
- **Calibration backup check.** The installer skipped the calibration backup whenever the `.bin.json` sidecar
  existed. It now also requires `eep_area20.bin` itself at its full size (49,152 bytes). Contributed by
  FFEI6221 (mockery903/nova#2).

The 1.61 install is still experimental and has not been done on any 1.61 body.

## [1.0.13-g80-alpha] - 2026-12-23

Lumix G80 / G85 / G81 / G8 (firmware 1.6; and factory firmware 1.61, experimental). Alpha.

Archive: `NOVA-1.0.13-g80-alpha.zip`, SHA-256 `fdda57141b62053e594012476cc59fe2850c0e1c508b8ec2926f2c32718357d7`, loader API level `1`

### Experimental
- **Firmware 1.61 install support.** Some 2025 G80 / G85 bodies leave the factory on firmware 1.61, which
  Panasonic never published as a download. The installer can now install on them, behind an off-by-default
  "My camera is on factory firmware 1.61 (experimental)" checkbox on the welcome screen, followed by a
  separate risk screen. 1.61 is 1.60 recompiled (only a per-region Wi-Fi password and a settings-copy
  change); installing NOVA puts the 1.60-based firmware on the body, so the camera ends up on 1.60. This has
  not been done on any 1.61 body yet, and unlike every step so far it cannot be undone by removing the card:
  if the two earliest boot stages differ in a way that matters the camera may not start. For firmware 1.6,
  leave the checkbox off; nothing changes.

### Fixed
- **Open gate pauses while E-Stabilization (Video) is on.** With E-Stabilization the open-gate recording
  modes froze; NOVA now pauses open gate and says so, instead of locking up.
- **About shows the installed NOVA version.** The Camera menu theme placeholder row is hidden.

The card payload is otherwise unchanged from 1.0.12.

## [1.0.12-g80-beta] - 2026-12-22

Lumix G80 / G85 / G81 / G8 (firmware 1.6). Beta.

Archive: `NOVA-1.0.12-g80-beta.zip`, SHA-256 `680b43dab311db0056f674eaaf5ca44f0e97fc523f195463221c587b0dca909a`, loader API level `1`

### Added
- **Camera font for all NOVA text.** Menus, live-view tags and the EV/ISO readout use the camera's own font instead of
  Barlow. NOVA no longer carries its own font data, so the build is about 88 KB smaller; that memory is free for new
  features (NOVA has to fit in the camera's limited RAM). It is also what makes Japanese, Chinese and Korean possible:
  their characters come from the camera's own fonts, which would never fit in NOVA itself.
- **Japanese, Chinese (Simplified, Traditional), Korean, Vietnamese.** Need Language = Auto (camera), with the camera
  set to that language. Machine-assisted drafts using the camera's own menu terms; need review by native speakers.
- **Svenska, Dansk, Norsk, Čeština, Magyar, Română, Türkçe, Українська, Ελληνικά.** Machine-assisted, need review.
- **Exposure offset in live view and video.** The offset now also applies there; the EXPO tag in the left column shows
  when it acts. A saved offset applies from power-on.
- **Camera ISO icon shows the real ISO** while Smooth ISO runs.
- **Card keeper copies the language file.** A card NOVA fills by itself gets the language in use as NOVALANG.BIN.
- **Show Available / All** in the Live LUT list and the film shelf.
- **Lumix G8** (Japanese model of the G80) accepted by the installer.

### Fixed
- **Exposure offset had no effect in P with Multi metering.** It now follows the camera's Metering Mode.
- **EVF:** frame guide, darkening and safe area were drawn too small.
- **Frame guides disappeared** when the camera slimmed its recording screen.
- **After power-on,** the EV/ISO readout and the tag column flickered, and the guide lines had gaps.
- **Submenus** showed one dark frame when opening.

### Changed
- **Min. shutter speed removed on the G80.** Use the camera's own Min. Shtr Speed.
- **ISO Auto max. (video)** ends at 6400.

### Known issues
- **Lumix G8** is not tested on a real G8.
- **Menu style S9 is not available in Japanese, Chinese, Korean and Vietnamese.** The NOVA menu opens instead.
- **Thai, Arabic, Persian and Hindi** are not supported. With these camera languages NOVA stays in English.
- **Film canister lettering** is not translated.
- The other known issues of 1.0.11 still apply.

## [1.0.11-g80-beta] - 2026-12-21

Lumix G80 / G85 (firmware 1.6). Beta.

Archive: `NOVA-1.0.11-g80-beta.zip`, SHA-256 `79eb444f63702c119b4397baecc298d809b2c4558d398b12561403d29f7bcf14`, loader API level `1`

### Added
- **Shutter angle** (Video > Shutter > Shutter mode: Angle). Pick 45° to 360° once and NOVA keeps it in every frame
  rate: 180° is 1/50 at 25p and 1/100 at 50p, the film look without doing the maths. Flicker-safe (50 / 60 Hz mains)
  picks the nearest angle that doesn't flicker under lamps, e.g. 172.8° at 24p in Europe. The rear wheel steps through
  the angles and is locked while recording. MP4 only.
- **Flicker-safe Synchro Scan wheel.** With Synchro Scan and Flicker-safe on, the rear wheel steps only through shutter
  speeds that never flicker: 1/100, 1/50, 1/33, 1/25 (50 Hz mains) or 1/120, 1/60, 1/40, 1/30 (60 Hz mains).
- **Camera-style HUD** (Settings > HUD style: Native-like, the default). One slim column of white tags at the left edge
  (LOOK, LUT, GATE, SYNC/ANGL), styled like the camera's own labels. Nova keeps the previous pill style.
- **Smooth ISO: Auto transition speed** (Slow / Normal / Fast / Very fast). Every speed now starts and stops softly,
  with no abrupt end.
- **Your own LUTs are kept.** Keep NOVA for swap/format and Copy NOVA now also carry your own `.cube` files, LUT files
  and colour settings to a new or formatted card.

### Fixed
- **Synchro Scan is no longer limited to 1/60 in 30p.** NOVA cut the shutter to one sensor frame, so 50 Hz in FHD or
  4K 30p never worked. 1/50 and 1/33 now work, clean and flicker-free.
- **Half-pressing the shutter with Synchro Scan on** caused a broken frame and a wrong "Hz or more" message.
- **Translations didn't load on the G80/G85.** Choosing Deutsch etc. kept English. They load again.
- **Live view:** the tag column blinked after changing Rec Quality and could cover the camera's mode icon; the EV/ISO
  readout flashed yellow or red; messages could hide or duplicate the column.
- **Installer:** on some cameras the key check stopped with STOP; Linux no longer powers off the card reader; falls
  back to its own libusb when the system copy is broken.
- **G80 dump tool** (`g80_dump`): works on macOS with Homebrew's libusb (`brew install libusb`).

### Changed
- The Synchro Scan options moved into a new **Shutter** section with one Shutter mode switch: Camera / Angle / Synchro
  Scan. If you used Synchro Scan before, your setting carries over.
- Live-view messages (open gate reason, Shutter held, card keeper) all show in one place, below the centre, for 3 s.

### Known issues
- **Shutter angle in AVCHD:** not supported, because NOVA can't read the frame rate there. The tag shows outlined with
  "MP4 only".
- **Untested:** 360° at 50p/60p, and Synchro 1/33 or 1/25 in 60p. Reports welcome.
- **Some new texts stay English** in other languages (texts added since NOVA 1.3).
- **While recording,** the tag column moves to the top centre, because the left edge is taken by the recording timer.
- **Looks copied to a new card** (`LOOKnn.GXL`) are untested.
- The other known issues of 1.0.10 still apply, except "own LUTs are not supported".

## [1.0.10-g80-beta] - 2026-12-20

Lumix G80 / G85 (firmware 1.6). Beta.

Archive: `NOVA-1.0.10-g80-beta.zip`, SHA-256 `05da88b24c2fa949fe9300f6f2fd2ae73620cbae9d1801c0240a33b6a880c1f1`, loader API level `1`

### Fixed
- **Card swap bug**: if you took the memory card out and put it back in (the same card or another one) while the
  camera was on, the camera could restart by itself, or NOVA stopped responding: the NOVA menu no longer opened, while
  the LUT label stayed on screen. Only switching the camera off and on helped.
  Cause: the release zips up to 1.0.9 carried an old card loader (`GX80LDR.BIN`) that started NOVA a second time on
  every card insert. This release carries the fixed loader, which sees that NOVA is already running. The release tool
  now refuses a loader that does not match the NOVA build, so this cannot slip in again.
- **Installer, G80 / G85 / G81**: on a camera without NOVA, the installer stopped with "UNEXPECTED ERROR:
  FileNotFoundError" right after you chose Panasonic's firmware file: the downloadable installers lacked one file they
  need to build the loader update (all G80 installers up to and including the first 1.0.10 upload). Fixed; the
  installer build now ships every file the install steps name.

### Added
- **Keep NOVA for swap/format** (Tools). Does not format: it keeps NOVA's films, languages and themes in memory,
  including all film sims and LUTs that come with NOVA (your own LUTs are not supported yet, see Known issues). After
  you swap to a card without NOVA, or format this card with the camera's own Format, NOVA puts everything back without
  asking, once the camera is back on the shooting screen.
- **NOVA puts itself on new cards.** Put a card without NOVA in while NOVA runs and the camera asks "Copy NOVA to this
  card?". Yes copies NOVA, its loader and your settings. Without Keep NOVA for swap/format first, it only restores the
  film sim and LUT that are active at that moment (from memory, so also right after a format); the other films show
  as greyed out on that card. Cancel is selected first, so a stray button press writes nothing. Later: Tools > NOVA on
  this card.
- **Updates from card to card.** A card with an older NOVA gets "Update NOVA on this card?". Its settings and films stay.
  A card with a newer NOVA is never touched. Works for cards made with this release or later (see Known issues).
- Films that are not on the card (after a copy with only the active film) are greyed out in the film list and on the
  film shelf (dimmed roll, grey title, NOT ON CARD), and say why when you pick one.

### Known issues
- Cards that still hold the 1.0.9 (or older) loader cannot be updated in the camera: putting one in while NOVA runs
  hits the old card-swap bug. Update those cards once by copying this release's zip onto them.
- **Your own LUTs (the `.cube` files in the `LUTS` folder) are not supported yet**: they are not copied to a new card
  and do not come back after a format, also not with Keep NOVA for swap/format. NOVA's own films and LUTs are. Keep a
  copy of your `LUTS` folder on your computer and copy it back onto the new or formatted card. Planned for a later
  release.
- The other known issues of 1.0.9 still apply, except "formatting the card erases NOVA": use Keep NOVA for swap/format.

## [1.0.9-g80-beta] - 2026-12-20

Lumix G80 / G85 (firmware 1.6). Beta.

Archive: `NOVA-1.0.9-g80-beta.zip`, SHA-256 `6e8e425f3447f357a60b188eb68fa41fc800466c4bacd6832a090d2a512c0114`, loader API level `1`

### Fixed
- **Smooth ISO stutter** (known issue in 1.0.8): with a frame guide on, recordings with Smooth ISO (Auto, or Manual while
  the ISO glides) had single frames that were too bright or too dark, mostly in 4K. The cause was NOVA's own screen
  drawing, which held up the camera's gain update while the frame guide was drawn. Fixed: the glide is smooth again with
  the frame guide on.

### Changed
- While recording, NOVA's EV / ISO readout updates up to 10 times a second. The ISO itself still changes every frame.
- Installer: clearer service-mode steps (button combo per model, the ROM BACKUP check, mode dial P and drive mode
  Single, USB cable plugged in after starting service mode); the card screen says when NOVA is already installed and
  only the card is updated. The Windows and Linux installers are a single executable.
- The G80 guide starts from the ready-made installer download and covers SmartScreen, the WinUSB driver (Zadig) and the
  service-mode combo.

### Known issues
- **Rolling shutter** is a hardware limit of the sensor: it reads the picture row by row, so fast pans skew verticals.
  NOVA cannot remove it; the shutter speed does not change it.
- The other known issues of 1.0.8 still apply (Full Sensor 30p with HDMI at power-on, EVF label positions, formatting
  the card erases NOVA, open gate needs 4K 24p / 25p / 30p).

## [1.0.8-g80-beta] - 2026-12-19

Lumix G80 / G85 (firmware 1.6). Beta.

Archive: `NOVA-1.0.8-g80-beta.zip`, SHA-256 `22b441f7af168e50a24ba5eafec115e5afab703f19949163795897ec2e890e91`, loader API level `1`

### Added
- **Open gate menu**: rows **Open Gate** (Off / 4:3 / 3:2) and **Image Area** (Auto / Crop / Full Sensor 2.3K). The help panel
  draws the sensor with the area that is read, and lists the real detail and the file size. The live-view tag and the
  toast say the same, for example `OPEN GATE 4:3 · FULL SENSOR 2.3K › 4K · 30p` over `2×2 READ 2296×1722 › 3328×2496 · UPSCALED`.
- **Open gate 4:3 at 25p and 30p** with **Full Sensor 2.3K**: the whole sensor, every 2nd pixel read (2296×1722 real
  pixels), upscaled to 3328×2496. The widest view, with FHD-class detail (measured: a little more than FHD, under half of 4K). Also **3:2 Crop 30p** (3792×2528 read,
  3504×2336 file, 1.21×). 4:3 Crop stays 24p (1.11×, 4K detail; the file is 24.00 fps).
- **Open gate clips play back on the camera**: NOVA marks each new open gate clip so the camera's playback accepts it
  (a couple of seconds after recording, on the shooting screen). Clips recorded with 1.0.7 or earlier still play only on
  a computer. If the camera was switched off before the mark was written, NOVA marks that clip at the next start.
- **Open gate tag**: new row **Open gate tag** (Full / Compact / Auto / Off, default Auto). Compact is one short line at
  the left edge; Auto shows the full tag for 3 s after a change, then the compact one. A paused (amber) open gate always
  shows in full.
- **EC wheel** (Off / Rear / Front, default Off): with Smooth ISO the chosen wheel sets exposure compensation (1/3 EV a
  click) and shutter (rear) or aperture (front) stays put; also with Synchro Scan. The rows "Shutter wheel EC direction /
  range" are now **EC wheel direction / range**.
- **Clean view** (DISP without info): NOVA's EV / ISO readout and Hz tag show while you change a value and until the ISO
  has settled; when Auto ISO is at its limit, the ISO alone blinks at the bottom.
- **Safe area** sits inside the frame guide when one is on (16:9 + 9:16: inside the 16:9), and is drawn under the
  camera's icons like the frame guide.
- **Open gate guide**: an interactive page that shows what each setting records: https://mockery903.github.io/nova/g80-open-gate.html
- **Viewfinder**: the NOVA menu and NOVA's live-view elements (tag, recording frame, readouts, guides) now fill the EVF
  like they fill the monitor.

### Changed
- The amber **"No limit"** pill no longer shows in live view (all models). The 29:59 limit setting itself is unchanged.
- No "NEW" badges on Frame guide, Guide colour, Outside the frame and Safe area (all models). Frame guide and Safe area
  are no longer marked Untested. "4K 24p full width" is hidden on the G80: its native 4K 24p already has that view.
- Installer and guide: set **Sleep Mode OFF** before installing (the camera otherwise switches off after about five
  minutes on USB), and the G80 / G85 / G81 service-mode buttons (**DISP. + AF/AE LOCK + RIGHT**) are shown everywhere.
  Both found by a G81 tester.

### Fixed
- **Auto ISO jumped at record start** in Creative Video M (for example 2200 → 1000 with the camera ISO set to 6400): the
  ISO now holds through record start and stop. After power-on NOVA's Auto ISO reaches the right value within about a
  second, so the camera ISO can stay at 800.

### Known issues
- **Full Sensor 30p with HDMI connected at power-on**: standby shows the narrower crop view until the first recording.
  Plug HDMI in after power-on, or switch Rec Quality away and back once.
- On the EVF a few NOVA labels sit slightly off the camera's icons (for example the 100Hz label).
- Formatting the card in the camera erases NOVA, `NOVA.CFG` and `LUTS`. Back them up, format, then run the installer
  again. A "format but keep NOVA" option is planned.
- Open gate needs Rec Quality 4K 24p / 25p / 30p (MP4). With FHD (including 50p / 60p) it pauses: the tag turns amber,
  says which Rec Quality to set, and the camera records normal 16:9.
- EC/ISO numbers can flash yellow or red for a moment when changed (already in 1.0.6).
- With a frame guide or Safe area on, the NOVA menu was sometimes not drawn when opened (half-press and open again).
  Not seen in the last tests; please report it if it happens.

### Questions for testers
1. Could you tell from the tag and the help panel what would be recorded before you pressed record?
2. Image Area Auto, Crop or Full Sensor: which did you use, and was the choice clear?
3. Did anything look different in the viewfinder compared with the monitor?
4. Open gate tag: which mode did you keep (Full / Compact / Auto / Off)?
5. EC wheel: Rear or Front, and does the direction feel right?

## [1.0.7-g80-beta] - 2026-12-19

Lumix G80 / G85 (firmware 1.6). Beta.

Archive: `NOVA-1.0.7-g80-beta.zip`, SHA-256 `d39d3c47a84764440ee3d548dc3f918298e67ab0a405cf7f3798f3882044d950`, loader API level `1`

### Added
- **Open gate 4:3 24p** (beta): 4128×3096 read, 3328×2496 file (oversampled, 1.11× crop), true 4:3 live view also while
  recording, an on-screen tag with the size path, and a pause with a message in modes open gate cannot use.
- **Frame guides drawn by the camera**: behind its icons, no flicker or gaps, also in the clean DISP view. New guide
  16:9 + 9:16. **Outside the frame** darkening to the screen edge (20–80 %). New **Guide colour** row (White, Amber,
  Red, Green, Blue, Grey). NOVA's readouts stay on top. A change shows as soon as the NOVA menu closes.

### Known issues
- EC/ISO numbers can flash yellow or red for a moment when changed (already in 1.0.6).
- Open gate clips cannot be played back on the camera yet; 24p only.
- No Black level for Outside the frame on the G80.

## [1.0.6-g80] - 2026-12-18

Lumix G80 / G85 (firmware 1.6).

Archive: `NOVA-1.0.6-g80.zip`, SHA-256 `bfc81dfe268b8c1691490028eda6860c15a04b047455e989ae589fdda930dc32`, loader API level `1`

### Added
- **Auto ISO in Creative Video M** (Exposure > Smooth ISO): Auto (NOVA meters, ISO 200 up to ISO Auto max. (video)) and
  Manual (your ISO plus exposure compensation). ISO changes follow a smooth curve with a settable transition time.
  Readout of exposure compensation and actual ISO above the meter. The camera's own ISO is dimmed and tagged SET.
- **Exposure compensation on the rear wheel** with Synchro Scan on: 1/3 EV a click, range ±1 to ±5 EV, direction option.
- **Synchro Scan** presets (100 / 50 / 120 / 60 Hz), a frequency tag on the shutter value, and a too-low warning.
- **False colour** as a NOVA Fn action.

### Fixed
- Synchro Scan at 1/120 did not match the camera's value, and the shutter could shift while the dial turned.
- Status text could show stray characters (probable cause of a false "Memory card full" message).

## [1.0.0] - 2026-12-02

Initial public release.

Archive: `NOVA-1.0.0.zip`, SHA-256 `844a89cff973cfb0728ef96784239b20aaf9ec9bffdf9740c5217d0f8461cc8c`, loader API level `1`

### Added
- **Film simulations, LUTs & V-Log L**: real-time film looks with fine grain, user `.cube` 3D LUTs (`LUTS\*.CUB`),
  V-Log L, and **Film WB** (`Film WB`, `WB warmth`, `WB tint`) for characteristic per-film linear white-balance shifts
  before the 3D LUT so Auto WB does not wash out warm/tungsten stocks
- **Video & handling**: 4K 24.00p, open gate 4:3 24p, higher 4K bitrates, hidden Full HD qualities, 29:59 recording
  limit removal, Synchro Scan, Lumix-S9-style settings menu with My Menu, touch menu, and exposure/handling features
  ported from the Lumix G9
- **NOVA Installer**: native app for Windows, macOS and Linux – guided first-time installation for firmware 1.2 and 1.3,
  one screen at a time; builds the update files on the user's computer from Panasonic's own file; **Remove NOVA** puts
  Panasonic's firmware back (same version), verified on a Lumix GX80 (region EG) for firmware 1.2 and 1.3
- **NOVA Webcam**: standalone native app (`webcam/`, GPL-2.0) and camera-side 1080p 30 fps virtual HDMI MJPEG mode over
  USB (OBS Virtual Camera on Windows/macOS via `pyvirtualcam`, `v4l2loopback` on Linux, plus local HTTP MJPEG stream;
  verified on real GX80 hardware on firmware 1.2 and 1.3 on Linux and Windows)
- **Dual-firmware SD card packaging** (`CARD=1`: `GX80LDR.BIN` dispatcher + `NOVA12.BIN` + `NOVA13.BIN`), warm-restart
  unhook journal (`src/unhook.h`, `tools/mksites.py`), `nova_card.py` install / verify / status / remove helper, and
  five UI languages (`NOVALANG.BIN`: English, Italian, German, French, Spanish)
- **Quick calibration backup** (~2 s instead of a slow word-by-word read), safe card flush/re-mount/verify/eject flow,
  automatic repair of the SD loader test file, bundled Python and libusb inside the installer engine, and published
  project signing key
- Documentation and website (`docs/webcam.md`, `docs/region-unlock.md`, `developer/INSTALLER.md`,
  `tools/release/build_installers.py`, `tools/release/build_webcam.py`, `site/`)
