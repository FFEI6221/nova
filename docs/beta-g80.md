# NOVA on the DMC-G80 / G85 — beta

Unofficial community project. No warranty. Not made or supported by Panasonic. Flashing camera firmware carries a
real risk: if the camera loses power while it writes firmware, it may never start again.

This beta is for a few technical G80 owners on firmware 1.6. It is not a public release yet.

## What you need

1. **Your camera's own firmware file** from Panasonic. Download the DMC-G80/G85 body firmware from Panasonic's
   support site and unpack it to get the `.bin`. NOVA never ships Panasonic's firmware; you bring your own.
2. **The content key for the G80.** The maintainer sends this to you privately (not here, not in the download).
   Save it as `installer/project/keys/g80_aes5.key` — one line, 32 hex characters.
3. A full battery, a USB cable straight into the computer (not a hub), and an SD card formatted in the camera.

The key never leaves your computer. The installer reads it only to rebuild the two bootstrap packages from your own
Panasonic firmware, on your machine.

## Install

> This phase of the installer is still being finished (the guided G80 flow and the tested uninstall path). Until it
> lands, installing means the manual runbooks in `installer/project/` and is for maintainers only. This page is the
> tester-facing guide it will follow.

1. Run the installer. It reads your camera (nothing is changed) and reports the firmware and battery.
2. It asks for your Panasonic firmware file and finds your key file. If the key is missing or wrong, it stops and
   tells you exactly what to do — it never guesses a key.
3. It builds the two bootstrap packages on your computer, then walks you through the two flashes. Follow the
   on-screen steps and never remove power during a write.
4. After the second flash it copies the NOVA payload to the card. The camera starts with NOVA.

## Remove NOVA

The installer's **Remove NOVA** option puts Panasonic's own firmware back. (Being proven on the G80 before the beta
opens.)

## What works today

See [../developer/docs/G80-STATUS.md](../developer/docs/G80-STATUS.md) for the current feature list: what is tested
on the camera, what is marked untested, and what is not ready yet.
