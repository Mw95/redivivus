# Building for iPhone and iPad

An iOS build of Redivivus for your own devices. It is not for the App Store. The plan and its
status are in [ios-port-plan.md](ios-port-plan.md).

**State:** the build files are written but have not yet been run on a Mac. Expect to fix a few
things the first time. Until the GPU renderer arrives (phase 4 of the plan), the game draws with
D2Uni at 800x600.

## You need

- A Mac with Xcode 16 or later. In Xcode, open Settings, then Components, and install the iOS
  platform.
- CMake 3.28 or later: `brew install cmake`.
- An Apple ID. A free account is enough: Xcode makes a "Personal Team" for it. An app signed by a
  free team runs for 7 days; after that, build and install it again. Your saves are kept.
- The MPQ files from your own Diablo II: Lord of Destruction 1.14 install (see
  [building.md](building.md#you-need)). The repository has no game data.

SDL3 is fetched and built from source. The pinned version is in `cmake/ios-sdl3.cmake`. To use a
checkout of your own, pass `-DD2_SDL3_SOURCE_DIR=<path>`.

## Simulator

```sh
cmake -G Xcode -S . -B build-ios-sim \
  -DCMAKE_TOOLCHAIN_FILE=cmake/ios-appleclang.cmake -DD2_IOS_SIMULATOR=ON
cmake --build build-ios-sim --config Debug --target d2_modern
xcrun simctl boot "iPad Pro 13-inch (M4)"   # any simulator from: xcrun simctl list devices
open -a Simulator
xcrun simctl install booted "build-ios-sim/Debug-iphonesimulator/Diablo II.app"
xcrun simctl launch --console booted app.redivivus.diablo2
```

The simulator runs the build unsigned. Only Apple silicon Macs are supported, because the
simulator build is arm64 only.

## A device

1. Find your team ID. In Xcode, go to Settings, then Accounts, and add your Apple ID. Your
   Personal Team is listed there. Another way to see the ID: make any new project, pick the team
   under Signing & Capabilities, and read `DEVELOPMENT_TEAM` in its build settings.
2. Configure with that team, and with a bundle identifier of your own. A free team can't use an
   identifier that someone else has already registered.

   ```sh
   cmake -G Xcode -S . -B build-ios \
     -DCMAKE_TOOLCHAIN_FILE=cmake/ios-appleclang.cmake \
     -DD2_IOS_TEAM=ABCDE12345 -DD2_BUNDLE_ID=com.yourname.diablo2
   open build-ios/*.xcodeproj
   ```

3. In Xcode:
   - choose the `d2_modern` scheme and your connected iPhone or iPad;
   - press Run.
4. The first time, iOS refuses to open the app. Trust it under Settings, General, VPN & Device
   Management. Developer Mode must also be on (Settings, Privacy & Security, Developer Mode).

`D2_XCODE` selects another Xcode, as it does for the macOS build. Its default is
`/Applications/Xcode.app/Contents/Developer`.

## Game data

On first start, the game checks its folder for the 11 archives:
- d2data, d2exp, d2sfx, d2speech, d2char, d2music, d2xmusic, d2xtalk, d2video, d2xvideo;
- patch_d2.

If any are missing, it offers to import them. **Choose Files** opens the document picker. Pick
the .mpq files themselves, or the folder that holds them. The game copies them into its folder
and keeps them out of iCloud and device backups.

You can also copy them in yourself:
- from a Mac, through the device's Files tab in the Finder;
- on the device, with the Files app (On My iPhone or On My iPad, then Diablo II).

Saves (in `Save/`) and `Win32Posix.ini` are in the same folder, so you can copy them out the same way.

## Touch

| On the world | Does |
|-|-|
| Tap | Click there: walk, attack, pick up, talk |
| Hold or drag | Hold the button: keep walking or attacking toward the finger |
| Two-finger tap | Right click |

| On a panel, menu or the bottom bar | Does |
|-|-|
| Tap | Click |
| Press and hold, or drag | Move the pointer without clicking, to see a tooltip |
| Two-finger tap | Right click: use, equip, sell |

In a game, buttons appear around the edges:
- **Right**: the next touch is a right click. Hold it while you tap with another finger, or tap
  it once to arm the next touch. Swipe up from it to open the skill picker.
- **F1 to F8**: the skill hotkeys.
- **1 to 4**: the belt.
- **I, C, T, Q**: inventory, character, skills, quests.
- **Stand** and **Alt** stay on until tapped again: Stand holds Shift (attack in place), Alt keeps
  the item labels shown.
- **Map**, **Chat** and **Esc**.

A mouse, trackpad or keyboard hides the buttons. The next touch brings them back.

Two settings are in `Win32Posix.ini`, in the app's folder, under `[Touch]`:
- `LeftHanded=1` mirrors the buttons;
- `Opacity=10` to `100` sets how strongly they're drawn.

On a Mac or Linux PC, `D2_POSIX_TOUCH=1` turns touch input on, for a touch screen.

## Sound

The game uses the "ambient" audio session: the silent switch mutes it, and it plays alongside your
own music. To keep the sound with the switch on, set the environment variable
`SDL_AUDIO_CATEGORY=playback`. In Xcode, that's under Product, Scheme, Edit Scheme, Run,
Arguments.

## What is left out on iOS

- The OpenGL renderer: iOS has no OpenGL 2.1.
- The dedicated server.
- The FFmpeg videos (phase 6).
- The Mac menu bar.
- Spawning other programs.
