# Trying NOVA on the G80 / G85 / G81 (beta)

This is a free community project. It is not from Panasonic, and Panasonic does not support it. It changes the
camera's own software. There is a real risk: if the camera loses power while it is updating itself, it can stop
working for good, with no known way to fix it. Only try this if you are comfortable with that.

NOVA runs on my own G80 and a G85 tester's camera. The G81 is the same camera inside; if you try it on one, please
tell me how it goes.

## What you need

1. **A computer with Windows, macOS or Linux.** On Windows the installer has been run on a G80. Linux was tested
   with the GX80 (the G80 uses the same installer). On an Apple Silicon Mac a tester ran the read-only camera check
   from the command line with a G85 (service mode and the checks work); the Mac app itself has not been run with a
   camera yet.
2. **Panasonic's own update file for your camera, version 1.6.** Download it from Panasonic's website (search for
   "DMC-G80 firmware", "DMC-G85 firmware" or "DMC-G81 firmware") and unpack it. You get `G80__V16.bin`,
   `G85__V16.bin` or `G81__V16.bin`. Any of the three works; you do not rename anything.
3. **A fully charged battery.**
4. **The camera's USB cable**, plugged straight into the computer (not through a hub or dock). If the camera keeps
   disconnecting, try another cable first.
5. **A memory card** formatted in the camera, and a card reader for your computer.

## Get the installer

1. Go to the [latest release](https://github.com/mockery903/nova/releases/latest).
2. Under **Assets**, download the installer for your computer:
   - Windows: `NOVA-Installer-...-windows-x64.zip`
   - Mac with Apple Silicon (M1 and later): `...-macos-arm64.zip`; Intel Mac: `...-macos-x64.zip` (untested)
   - Linux: `...-linux-x64.tar.gz` (untested on the G80)
3. Unpack it, then start it as below.

The NOVA files are already inside the installer. You do not need to download anything else from the release.

### Windows

1. Open the `NOVA-Installer` folder and double-click **`NOVA-Installer.exe`**.
2. Windows may show **"Windows protected your PC"**, because the program is not signed by a known publisher. Click
   **More info**, then **Run anyway**.
3. Once per computer, the camera's service connection needs the **WinUSB** driver. Start the camera in service mode
   and plug in the USB cable (see below). Then open [Zadig](https://zadig.akeo.ie/), choose
   *Options > List All Devices*, select the device with ID **04DA 2370**, choose **WinUSB** and click
   *Install Driver*.

### macOS (untested)

1. Double-click **`Fix-macOS.command`** once. It removes the download block macOS puts on apps from the internet. If
   macOS refuses to open it: right-click it and choose *Open*.
2. Open **NOVA Installer**.

### Linux (untested on the G80)

1. Run **`NOVA-Installer`** (double-click, or `./NOVA-Installer` in a terminal).
2. The first time, it asks to allow USB access to the camera. Press **Allow** and enter your password once.

## Prepare the camera

Do this once before you start:

1. Set **Setup > Economy > Sleep Mode** to **OFF**. Otherwise the camera switches itself off after a few minutes,
   also in the middle of a step.
2. Turn the mode dial to **P** and set the drive mode to **Single** (one photo per press). The button combination
   below does nothing in other modes.

## Start the camera in service mode

The installer talks to the camera in its service mode. You start it like this, with the **USB cable unplugged**:

1. Switch the camera off.
2. Hold **AF/AE LOCK + RIGHT arrow + DISP.** together.
3. Switch the camera on while holding them. Let go when the screen comes on.
4. Check: **MENU > Setup** now shows **ROM BACKUP** at the bottom of the list.
5. Now plug in the USB cable.

The installer shows these steps again every time the camera needs to be switched on, for example after you put
the card back.

## Install

Click **Install NOVA** and follow the screens:

1. The installer checks your camera and tells you what it found. Nothing is changed yet.
2. It asks for the Panasonic file you downloaded. If you pick the wrong one, it tells you and lets you try again.
3. It guides you through two updates on the camera, one screen at a time. Moving the card between camera and
   computer is part of this. **Never unplug or switch off the camera while it is updating.**
4. At the end it copies NOVA onto the memory card. Put the card back in the camera and switch it on: NOVA starts
   by itself.

**Updating NOVA later:** no installer and no USB cable needed. The camera part is already done; NOVA itself lives
on the memory card. From the new release, download `NOVA-<version>.zip` (under Assets), put the camera's card in
your computer, and copy everything in the zip to the top level of the card, replacing the old files. Your settings
(`NOVA.CFG`) and your `LUTS` folder stay. Put the card back in the camera and switch it on.

**The camera starts like a normal camera after installing?** Then the NOVA files are missing from the card. Run the
installer again: it sees that the camera is ready and only copies NOVA onto the card.

## Going back to normal

- **For a moment:** take the memory card out. The camera starts with Panasonic's own software.
- **For good:** start the installer and choose **Remove NOVA**. It asks for the same Panasonic file and guides you
  through one update on the camera. After that the camera is exactly as it came. You can install NOVA again any
  time.

Install and removal have both been run end to end on a real G80.

## Problems

See [troubleshooting](troubleshooting.md). The most common ones:

- **"We can't reach the camera":** it is not in service mode. Check for ROM BACKUP in MENU > Setup, and that the
  mode dial is on P and the drive mode on Single.
- **The camera keeps disconnecting:** try another USB cable, and a port directly on the computer.

## What works on the G80

[Features per camera](cameras.md) lists what works on the G80 family and how it differs from the GX80. Menu rows
that are not available yet are greyed out; please report what you find. The engineering detail is on the
[G80 status page](../developer/docs/G80-STATUS.md).

**Open gate** (4:3 and 3:2, from 1.0.8): see the [open gate guide](g80-open-gate.md).
