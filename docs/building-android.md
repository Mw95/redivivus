# Building for Android

An Android build of Redivivus for your own phone or tablet, to install from the APK. It isn't
for Google Play. The plan and its status are in [ios-port-plan.md](ios-port-plan.md), phase 7.

**State:** the APK builds, and so do all of its native code and FFmpeg, but it hasn't yet been
run on a device or an emulator. Expect to fix a few things the first time. The game draws through
the SDL3 GPU API on Vulkan, or through SDL's renderer if there is no Vulkan. Touch and the settings
work as on iOS ([building-ios.md](building-ios.md)).

## You need

- Linux or macOS, with JDK 17 or later, CMake 3.28 or later, and Ninja.
- The Android SDK with platform 35 and build tools 35.0.0. Android Studio installs these. The
  command-line tools also work: `sdkmanager "platforms;android-35" "build-tools;35.0.0"`.
- NDK 27.2.12479018 (r27c): `sdkmanager "ndk;27.2.12479018"`.
- Nothing for Gradle itself: `android/gradlew` (the Gradle wrapper) downloads Gradle 8.14.3 the
  first time. Android Studio works too: open the `android/` folder.
- An SDL3 source tree of the release `cmake/sdl3-source.cmake` pins (3.4.12). The Java side of
  the app comes from it: `SDLActivity` and the rest of `android-project/app/src/main/java`.
- The MPQ files from your own Diablo II: Lord of Destruction 1.14 install (see
  [building.md](building.md#you-need)). The repository has no game data.
- A device running Android 9 or later, arm64.

## Build

```sh
curl -LO https://github.com/libsdl-org/SDL/releases/download/release-3.4.12/SDL3-3.4.12.tar.gz
tar xzf SDL3-3.4.12.tar.gz
cd android
cat > local.properties <<EOF
sdk.dir=$HOME/Android/Sdk
cmake.dir=/usr
sdl3.dir=$PWD/../SDL3-3.4.12
EOF
./gradlew assembleDebug
```

- `cmake.dir` is the folder that contains `bin/cmake`; Ninja must be on the `PATH` or next to it.
- The APK is `app/build/outputs/apk/debug/app-debug.apk`. `./gradlew assembleRelease` builds a
  release APK signed with the debug key, which is fine for sideloading.
- Gradle runs the tree's own CMake build (`CMakeLists.txt`, then `cmake/linux-modern.cmake`,
  which sees `ANDROID`). It builds `libmain.so`, which holds the game, and `libSDL3.so`.
- `d2.abis=arm64-v8a,x86_64` in `local.properties` adds the emulator's ABI.

You can also build the native part without Gradle, to check it:

```sh
cmake -S . -B build-android -G Ninja \
  -DCMAKE_TOOLCHAIN_FILE=$ANDROID_NDK_HOME/build/cmake/android.toolchain.cmake \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-28 -DANDROID_STL=c++_static \
  -DD2_SDL3_SOURCE_DIR=$PWD/SDL3-3.4.12
ninja -C build-android d2_modern
```

## Optimised build

By default the game's code is built without optimisation, as on every other platform. To try it
optimised (`-O2`), add `d2.optimize=true` to `local.properties`, or build with
`./gradlew assembleRelease -Pd2.optimize=true`. Without Gradle, pass `-DREDIVIVUS_OPTIMIZE=ON`.

An optimised Linux build passes the same tests as the unoptimised one, but the game hasn't been
played optimised yet. If something behaves differently, compare with a build without the option.
SDL3 and FFmpeg are optimised either way.

## Install

Turn on USB debugging (Settings, About phone: tap Build number seven times, then Developer
options), connect the device, and run:

```sh
adb install -r app/build/outputs/apk/debug/app-debug.apk
adb logcat -s "Diablo II" SDL
```

The game's log goes to logcat with the tag `Diablo II`.

Or copy the APK to the device and open it. Android then asks to allow installs from the app you
opened it with.

## Game data

On first start, the game checks its folder for the 11 archives, as on iOS. If any are missing it
offers to import them: **Choose Files** opens the system's file picker. Select every .mpq file
(press and hold one, then tap the others). You can pick them from the device, an SD card, a USB
drive, or a cloud drive. The game then copies them into its folder.

The game's folder is `Android/data/org.redivivus.diablo2/files` on the shared storage. You can
also copy the MPQs there yourself, from a computer over USB (in file transfer mode) or with
`adb push d2data.mpq /sdcard/Android/data/org.redivivus.diablo2/files/`. Saves (`Save/`),
`Win32Posix.ini` and the HD packs are in the same folder.

Android removes this folder when you uninstall the app. Before it does, Android asks whether to
keep the app's data. To be safe, copy `Save/` out before you uninstall.

## Controls

- Touch works as on iOS: see [Touch](building-ios.md#touch).
- The back button or back gesture is Esc. It opens the game menu, or closes a panel.
- A Bluetooth or USB mouse and keyboard work as on a desktop. The on-screen buttons hide while
  you use them.
- A Bluetooth or USB gamepad works: see [gamepad.md](gamepad.md).
- The game runs full screen in landscape. Swipe in from an edge to see the system bars.

## Settings

Settings go in `Win32Posix.ini` in the game's folder: the same keys as on iOS, listed under
[Graphics settings](building-ios.md#graphics-settings). An Android app can't be started with
environment variables, so put any variable the documentation names under `[Environment]`
instead. The game sets them when it starts:

```ini
[Environment]
D2_GPU_DRAW=on
D2_HD=HD

[Video]
Wide=1
HighFrameRate=1
```

A variable that the process already has keeps its own value. The same section works on iOS,
macOS and Linux.

## Videos

The Bink and Smacker videos need FFmpeg, built as static libraries with only those decoders
(LGPL; no GPL parts). Without it, the videos are skipped.

```sh
curl -LO https://ffmpeg.org/releases/ffmpeg-6.1.1.tar.xz && tar xf ffmpeg-6.1.1.tar.xz
ANDROID_NDK_HOME=$HOME/Android/Sdk/ndk/27.2.12479018 \
  cmake/ffmpeg-static.sh ffmpeg-6.1.1 android ~/ffmpeg-android
```

Then add `ffmpeg.dir=/home/you/ffmpeg-android` to `android/local.properties`. Without Gradle,
pass `-DREDIVIVUS_ANDROID_FFMPEG=` instead. FFmpeg is linked into `libmain.so`. The LGPL lets
anyone relink it with another FFmpeg, and the script and this tree are what that takes.

## Joining a TCP/IP game

Multiplayer, TCP/IP, Join Game: type the host's IP address. The app has the network permission.
Hosting a game on the device is untested: run `d2host` or the desktop game as the host.

## What is left out on Android

- The OpenGL renderer: Android has OpenGL ES, not OpenGL 2.1.
- The dedicated server.
- The videos, unless FFmpeg is built as above.
- Spawning other programs.
- Gamepads: SDL sees them, but the game has no gamepad controls.
