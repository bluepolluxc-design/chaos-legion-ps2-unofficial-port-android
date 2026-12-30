# Chaos Legion for Android (unofficial port)

An unofficial, fan-made port of Chaos Legion that runs natively on Android phones. It is not an emulator. You bring your own copy of the USA PlayStation 2 disc, and the app converts it once on your phone.

**No game files are included, here or in the download.** This project is not affiliated with or endorsed by Capcom.

[**Download the newest version**](https://github.com/bluepolluxc-design/chaos-legion-ps2-unofficial-port-android/releases)

<a href="https://recomplauncher.com"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

![The first stage running at 60 FPS on a phone](docs/images/stage-1.jpg)

## What you need

- An Android phone with a 64-bit ARM processor (arm64), Android 7 or newer, and OpenGL ES 3.
- Your own copy of the USA PS2 disc (SLUS-20695) as an `.iso` file. `LEGION.IDX` and `LEGION.DAT` from the disc also work. Other regions are not supported.
- About 2.2 GB of free space for the converted files, on top of the `.iso` (about 4.4 GB).

## How to play

1. Download `legion-port-0.38.apk` from the [releases page](https://github.com/bluepolluxc-design/chaos-legion-ps2-unofficial-port-android/releases) and install it.
2. Open **Legion Port** once, so that it makes its folder.
3. Copy your `.iso` to one of these places, on the phone or on the SD card:
   - `Android/data/chaosport.legion.unofficial/files/`. This is easiest from a computer with a USB cable.
   - A folder named `ChaosLegion`. For this one, press **Allow a ChaosLegion folder on phone storage or SD card** in the app first.
4. Open the app again and press **Convert my PS2 copy**. Keep the app open until it is done. You only do this once.
5. Press **Start the game**.

Uninstalling the app also deletes its `Android/data` folder, with the converted files and saves in it.

## Features

- Runs at 60 FPS, or at 30 FPS for slower phones
- Resolution from 360p up to the full resolution of your screen
- Full screen, 16:9 or 4:3 picture
- Touch controls with a stick, a d-pad and all PS2 buttons
- Gamepad support
- FPS counter
- The videos, music, sounds and English texts come from your own disc

![The start screen of the app](docs/images/start-screen.jpg)

## What to expect

This is an early public test.

- All 14 missions start and play.
- It has been tested on one phone: a Redmi Note 9 Pro with Android 12. Other phones may behave differently.
- Real gamepads and the `ChaosLegion` folder have not been tested on a phone yet. If the folder does not work for you, use the `Android/data` folder from step 3.

If something goes wrong, please [open an issue](https://github.com/bluepolluxc-design/chaos-legion-ps2-unofficial-port-android/issues) with your phone model, your Android version and what you were doing. Please don't attach game files.

## Building it yourself

The full source of the released app is in this repository. See [docs/BUILDING.md](docs/BUILDING.md).

## Credits and licences

- Game code: [chaos-legion-vita-port](https://github.com/dtwnkhung/chaos-legion-vita-port) by dtwnkhung, decompiled from the PC version of the game. MIT licence, see [upstream/LICENSE](upstream/LICENSE).
- Video decoding: libmpeg2, from the Android Open Source Project. Apache License 2.0, see [LICENSE](upstream/libmpeg2/LICENSE) and [NOTICE](upstream/libmpeg2/NOTICE).
- Sound decoding: stb_vorbis by Sean Barrett. Public domain or MIT.
- Android port and PS2 disc converter: bluepolluxc-design. AI tools (Claude) were used to help write the code.

Chaos Legion, its name, characters and artwork belong to Capcom. Please support the original game.
