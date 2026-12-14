# Trying NOVA on the G80 / G85 (beta)

This is a free community project. It is not from Panasonic, and Panasonic does not support it. It changes the
camera's own software. There is a real risk: if the camera loses power while it is updating itself, it can stop
working for good, with no known way to fix it. Only try this if you are comfortable with that.

Right now this is a small test with a few G80 owners. It is not open to everyone yet.

## Before you start, you need

1. **Panasonic's own update file for your camera.** You download this yourself from Panasonic's website
   (search for "DMC-G80 firmware" or "DMC-G85 firmware") and unpack it to get the file. We never give you
   Panasonic's file — you get it straight from them.
2. **A full battery**, the camera's USB cable plugged **straight into the computer** (not through a hub or dock),
   and a memory card you have formatted in the camera.

That's it. There is no code to request and nothing to set up by hand — the app has everything else it needs.

## Installing

> The easy one-app version of these steps is still being finished. Until it is ready, installing is done by hand and
> is only for the people building the project. This page is the guide the finished app will follow.

1. Start the app. It looks at your camera and tells you what it found. It does not change anything yet.
2. It asks for the Panasonic file you downloaded. If you pick the wrong one, it tells you plainly and lets you try
   again.
3. It gets the update ready on your computer, then guides you through two updates on the camera, one screen at a
   time. **Never unplug or switch off the camera while it is updating.**
4. When it finishes, it copies NOVA onto the memory card. The camera starts up with NOVA.

## Going back to normal

Start the app and choose **"Remove NOVA"**. It checks the camera, asks for the same Panasonic file, and guides you
through one update on the camera. When it finishes, the camera starts with Panasonic's own software again, exactly as
it came. You can install NOVA again any time.

(Removing is built and rehearsed; we are doing a first real run on a G80 before the test opens to more people.)

## What works so far

The list of what is tested and working, and what is not ready yet, is kept by the developers here:
[../developer/docs/G80-STATUS.md](../developer/docs/G80-STATUS.md).
