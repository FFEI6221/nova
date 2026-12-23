# Supported cameras and features per model

[Home](../README.md) · [First-time installation](installation-first-time.md) · [Using NOVA](using-nova.md) · [Features](features.md) · [Webcam](webcam.md) · [Languages](languages.md) · [Troubleshooting](troubleshooting.md)

NOVA runs on two Lumix camera families. They share one codebase, but each family has its own build, its own
firmware version and its own installer steps. Some features exist on only one family, because the cameras are
different inside or because a feature has not been ported yet.

## Cameras

| Family | Bodies | Firmware | Status |
|---|---|---|---|
| **GX80** | DMC-GX80, DMC-GX85, DMC-GX7 Mark II | 1.2 and 1.3 | Pre-release. Tested in full on a GX80 (region EG), firmware 1.2 and 1.3. |
| **G80** | DMC-G80, DMC-G85, DMC-G81, DMC-G8 | 1.6 | Beta. See below per body. |

G80 family, per body:

| Body | What has been done on it |
|---|---|
| DMC-G80 | Install, daily use and Remove NOVA, end to end. All features marked *Yes* below were tested on it. |
| DMC-G85 | Installed with the installer; NOVA runs. |
| DMC-G81 | The installer's read-only camera check passed. Install not reported yet. |
| DMC-G8 | Same camera inside; the installer accepts it. Not tried yet. |

How to install on each family: GX80 family, [first-time installation](installation-first-time.md); G80 family,
[G80 / G85 / G81 beta guide](beta-g80.md). The service-mode start differs: GX80 family **PLAYBACK + AF/AE LOCK +
RIGHT**; G80 family **DISP. + AF/AE LOCK + RIGHT** with the mode dial on **P** and the drive mode on **Single**.

## Features per model

The GX80 column describes the NOVA 1.0.0 release. The G80 column describes NOVA 1.0.12-g80-beta.

What the words mean:

- **Yes**: works, tested on that camera.
- **Experimental**: works, but new; check your clips before an important shoot.
- **Camera has its own**: the camera already has this setting, so NOVA leaves it out on this model.
- **Not yet**: can be added, but has not been yet. On the G80 the menu row is greyed out.
- **Not on this model**: not available on this model at the moment.
- **Not tested**: may work, but nobody has tried it on that camera yet.

### Looks

| Feature | GX80 / GX85 / GX7 II | G80 / G85 / G81 / G8 |
|---|---|---|
| Film simulations and Lumix looks | Yes | Yes |
| Film WB, WB warmth and tint | Yes | Yes |
| Film grain for photos, Rough grain | Yes | Yes |
| Film grain for photos, fine film grain (Grain type) | Yes | Not on this model (Rough grain only) |
| Real-Time LUTs (Live LUT), own `.cube` files | Yes | Yes |
| V-Log L | Yes | Yes |
| Cinelike D and Cinelike V | Yes (added to Photo Style) | Camera has its own |
| L.Monochrome D | Yes | Yes |
| Tone tuner and colour mixer | Yes | Yes |
| Texture (video and live view) | Experimental | Yes |
| Ultraviolet look | Yes | Not on this model |

### Video

| Feature | GX80 / GX85 / GX7 II | G80 / G85 / G81 / G8 |
|---|---|---|
| Open gate | 4:3 24p, 3328×2496 | 4:3 at 24p (crop) and 24/25/30p (full sensor), 3:2 30p (crop); see the [open gate guide](g80-open-gate.md) |
| Open gate clips play back in the camera | Not tested | Yes |
| True 4K 24.00p and full-width 24p | Yes | Camera has its own 4K 24p (full width not needed) |
| Higher 4K bitrates (125 / 150 / 200 Mbps) | Experimental | Not on this model |
| Hidden Full HD qualities (ALL-Intra 200 Mbps and more) | Yes | Yes (clips play on a computer, not in the camera) |
| No 29:59 recording limit | Yes | Yes |
| Synchro Scan in 0.1 Hz steps | Yes | Yes, plus presets for 50 / 60 Hz mains |
| Shutter angle and flicker-safe shutter steps | Not on this model | Yes |
| Frame rates: add 25p / 50p (PAL) or keep 30p / 60p | Through the [region unlock](region-unlock.md) | Yes, in the NOVA menu |
| Auto level control off (microphone) | Yes | Camera has its own (Mic Level Adj. / Limiter) |
| Red frame while recording | Yes | Yes |
| Frame guides, outside-the-frame darkening, safe areas | Yes | Yes, plus guide colour |

### Exposure and handling

| Feature | GX80 / GX85 / GX7 II | G80 / G85 / G81 / G8 |
|---|---|---|
| Exposure compensation in M | Yes | Yes |
| Auto ISO lower / upper limits | Yes | Yes |
| Minimum shutter speed | Yes | Camera has its own (Min. Shtr Speed) |
| Smooth ISO in Creative Video M (gain glides instead of jumping) | Not on this model | Yes |
| EC wheel (front or rear wheel sets exposure compensation) | Not on this model | Yes |
| Exposure offset per metering mode | Yes | Yes |
| AF point scope | Yes | Yes |
| Night mode (red screen) | Yes | Yes |
| NOVA Fn and operation lock | Yes | Yes |
| Save / restore camera settings | Yes | Not yet |

### Menus and display

| Feature | GX80 / GX85 / GX7 II | G80 / G85 / G81 / G8 |
|---|---|---|
| NOVA's touch menu | Yes | Yes |
| Lumix S9-style menu with My Menu | Yes | Yes |
| Camera menu theme | Yes | Not yet |
| HUD style (NOVA pills or camera-like tags) | Not on this model | Yes |
| Clean view: exposure readout while you change a value | Not on this model | Yes |
| Start-up indicator | Yes | Yes |
| Languages: English, Italian, German, French, Spanish and partial translations | Yes | Yes |
| Languages: Japanese, Chinese, Korean, Vietnamese (camera's own font) | Not on this model | Yes |

### Card and tools

| Feature | GX80 / GX85 / GX7 II | G80 / G85 / G81 / G8 |
|---|---|---|
| Update NOVA by copying the release zip to the card | Yes | Yes |
| Keep NOVA through a card swap or format, copy NOVA to another card | Not on this model | Yes |

### Connectivity

| Feature | GX80 / GX85 / GX7 II | G80 / G85 / G81 / G8 |
|---|---|---|
| USB webcam, 1080p 30 fps ([guide](webcam.md)) | Yes | Yes |
| Webcam camera HUD overlay | Experimental | Experimental |
| Webcam sound from the camera's microphone | Not tested | Yes (OBS Browser source) |

## Known issues

- **G80 family, NOVA 1.0.12 and earlier:** open gate with **E-Stabilization (Video)** on freezes the camera; only a
  battery pull gets it back. Set E-Stabilization off while you use open gate. A fix is ready for the next release.

Engineering detail for the G80 port, with what was tested and how:
[developer/docs/G80-STATUS.md](../developer/docs/G80-STATUS.md).
