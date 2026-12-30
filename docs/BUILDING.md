# Building the port

Paths below start at the top folder of this repository. Files uploaded through the GitHub website lose their executable mark, so run `chmod +x build.sh build-public.sh` once before you build.

- `upstream/`: game code from github.com/dtwnkhung/chaos-legion-vita-port (Dec 25 2026 snapshot), changed for Android (changes are marked `__ANDROID__` or described beside them). Unit tests, Vita packaging and Vita store pictures left out. See `upstream/LICENSE`; the code is decompiled from Capcom's PC game.
- `native/`: Android platform layer and the bridge to the app.
- `app/`: the Android app (plain Java, no Gradle).
- `build.sh`: builds and signs `build/legion-port-dev.apk`. A throwaway development key is made on the first run.
- `build-public.sh`: builds the app for players, without the test player and its launch options (`app/players` instead of `app/testing`, `-DTESTING=OFF`), with its own app id and a release key that is not part of this source. It stops if anything of the test player is left in the result.

No game data is included. The app looks in its own `Android/data/<app id>/files/` folder and in a `ChaosLegion` folder, on phone storage and on every SD card, and uses the most complete one. Saves stay in the app's private storage.

Status (0.38): all 14 missions start and play on arm64 with Android 12 and OpenGL ES 3; built for Android 7 and newer. Not tested on other phones.

## PS2 converter (native/ps2)
`mesh.cpp` rebuilds PS2 packet meshes as the PC game's prebuilt CPC mesh blocks; `disc.cpp` reads the .iso (or LEGION.IDX + LEGION.DAT);
`names_slus20695.inc` maps PC names to entry numbers. `tool.cpp` is a host tool: `g++ -std=c++17 native/ps2/*.cpp -o ps2conv`, then
`ps2conv model|stage|disc IN OUT`. Pictures, sound, music, English texts and videos are converted too.

## Stage viewer (native/render)
`stage_view.cpp` draws a converted BG/STxx.PAC with OpenGL ES 3; `StageActivity.java` is the touch screen. It is a data check and a base for
the real renderer, not the game's own Direct3D path. World Y points down.
