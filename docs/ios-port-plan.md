# Plan: iOS / iPadOS port with touch input, and the SDL3 GPU renderer

Status: plan, nothing implemented. Written 2026-12-14 from an interview with the maintainer.

## Decisions taken

|Question|Decision|
|-|-|
|First mobile platform|iOS / iPadOS. Android follows on the same SDL3 layer (last phase).|
|Devices|iPhone and iPad, one adaptive layout.|
|Input|Hybrid touch: tap the world to move or attack, on-screen buttons for the rest. Hardware keyboard and mouse or trackpad on iPad as on desktop. No game controller for now (added later, on every SDL3 build: [gamepad.md](gamepad.md)).|
|Game data and distribution|Personal builds only, never a store release. The user imports their own 1.14d MPQs on the device.|
|Toolchain|A Mac with Xcode and a **free** Apple ID (personal team). The app must be re-signed every 7 days, with at most 3 sideloaded apps and no TestFlight.|
|Networking|Single player, plus joining a TCP/IP game (a `d2host` or desktop host) by IP. No hosting on the device.|
|Renderer|New renderer on the **SDL3 GPU API**: Metal on Apple, Vulkan on Linux and Android, D3D12 on Windows. It is part of this plan.|
|Renderer v1 features|Widescreen at any resolution, high frame rate, HD text and UI scaling, shaders and HD asset packs.|
|Old renderers|Deleted on every platform once the new one works: D2Uni, D2OpenGL, D2DDraw, D2Direct3D, D2Gdi, D2Glide, D2Rave.|

## Where the code stands (starting point)

- `Source/StormMac/Win32Posix` is a Win32 API on SDL3 that already runs the game on macOS arm64 and Linux.
  Input arrives as SDL events and is translated into `WM_*` messages
  (`UserMessages.cpp`, `TranslateSdlEvent`), so D2Client sees a mouse and keyboard.
- Renderers plug into D2gfx through `D2RendererFunctionsStrc` (`Source/D2gfx/D2gfx.public.h`, about 55
  slots: tiles, sprites, palette, lighting, perspective, cutscenes, text). The new renderer
  implements this table.
- D2Uni (`Source/D2Uni/Src/sdlCore.cpp`) presents an 8-bit 800x600 buffer through `SDL_Renderer`.
  It runs on iOS unchanged, so it is used only as **bring-up scaffolding** (phase 2) and is deleted
  in phase 5.
- D2OpenGL is OpenGL 2.1 immediate mode and can't run on iOS.
- iOS is arm64 only. The open 64-bit bugs of the macOS arm64 build ("some 64-bit bugs left") block
  iOS too. The Mac is the test bed for them.
- Things iOS forbids, to keep out of the iOS build:
  - runtime code patching: `Redivivus/d2_patch.cpp` rewrites `.text`, and iOS code signing does not
    allow that;
  - `posix_spawn` (`Win32Posix/Shell.cpp`);
  - AppKit (`MacMenu.mm`, `UserMac.cpp`);
  - dylibs loaded from Homebrew paths (FFmpeg).
- `D2Arch.h` knows only Windows, Mac and Linux. iOS also defines `__APPLE__`/`__MACH__` and would be
  taken as `D2_OS_MAC`.

## Phases

The renderer work (phases 4 and 5) runs on the desktop and needs no device, so it can run in
parallel with phases 1 to 3.

### Phase 1: groundwork on macOS arm64

1. Fix the remaining 64-bit bugs on the macOS arm64 build until a playthrough of Act 1 to Act 2
   works. Every one of them would also be an iOS bug, and the Mac is far easier to debug.
2. Add a platform sub-axis. In `D2Arch.h`, detect `TARGET_OS_IPHONE` (from
   `<TargetConditionals.h>`) and define `D2_OS_IOS 1` alongside `D2_OS_MAC`, so iOS keeps the shared
   Mac behaviour (paths, Mac data quirks) but can opt out of desktop-only parts.
3. Split Win32Posix's macOS-only units behind `D2_OS_IOS == 0`: `MacMenu.mm`, `UserMac.cpp`, the
   folder picker in `GameData.cpp`, `posix_spawn` in `Shell.cpp` (on iOS, opening a URL goes through
   `SDL_OpenURL` and launching a process fails cleanly).
4. Make sure `d2_patch.cpp` and anything else that writes executable memory is out of the
   Win32Posix builds, or turned into source changes.
5. Text input: Win32Posix calls `SDL_StartTextInput` whenever the window gets focus
   (`UserMessages.cpp`, `UserWindow.cpp`). On iOS that would keep the on-screen keyboard up
   permanently. Start text input only while a D2Win edit box has focus (character name, chat, game
   name, IP), through a small hook from D2Win's edit-box focus into Win32Posix. Desktop behaviour
   stays the same.

**Done when:** the macOS build plays through Act 1 and Act 2 on arm64, and the iOS-forbidden code is
behind the new axis.

**Status (2026-12-14):**

- Done:
  - Items 2 to 5.
  - `D2_OS_IOS` is in `D2Arch.h`.
  - The menu bar, Hide, the folder picker and `posix_spawn` are fenced off.
  - On iOS the install directory is the app's `Documents` folder (saves, `Win32Posix.ini`, and the
    MPQs the player copies in).
  - `d2_patch.cpp` builds only on Windows, and the POSIX layer maps nothing executable.
  - Text input is on demand through `Win32Posix_SetTextInputQuery`. The query (in `Game/Main.cpp`)
    returns true while D2Win's focused control is an edit box, or while the in-game chat line is
    open.
  - `D2_POSIX_TEXT_INPUT=demand` turns the iOS behaviour on for a desktop build.
  - `d2_user_test --text-on-demand` tests it. `d2_user_test` now also builds and runs on Linux.
- Open:
  - Item 1, the 64-bit playthrough. It needs the game data and a Mac.
  - Still to check on the first iOS build: whether `<mach/mach_vm.h>` (`KernelMemory.cpp`) and
    `posix_spawn`'s header compile against the iOS SDK.

### Phase 2: iOS bring-up (simulator first, then a device)

1. **Toolchain:** add `cmake/ios.cmake` (`CMAKE_SYSTEM_NAME=iOS`, arm64, deployment target iOS 16,
   to be confirmed) and `cmake/ios-modern.cmake`, modelled on `mac-modern.cmake`. Use the Xcode
   generator so a free personal team can sign (`-DD2_IOS_TEAM=<team id>` sets
   `XCODE_ATTRIBUTE_DEVELOPMENT_TEAM`).
2. **SDL3:** Homebrew has no iOS SDL3, so build SDL3 from source at a pinned release, as a static
   library through FetchContent or a `3rdparty/` submodule. The same pin should then serve
   Android.
3. **App bundle:** `Diablo II.app` for iOS with an `Info.plist` carrying:
   - landscape only, `UIRequiresFullScreen`, status bar hidden;
   - `UIFileSharingEnabled` and `LSSupportsOpeningDocumentsInPlace`, so the app's Documents folder
     shows in Files and in Finder;
   - `NSLocalNetworkUsageDescription`, for joining a LAN game;
   - an icon of our own: no Blizzard artwork.
4. **Game data import:**
   - Search order on iOS: `Documents/` (dropped in through Finder or Files), then
     `Library/Application Support/Diablo II/`.
   - If no `d2data.mpq` is found, show a first-run screen that explains what is needed and opens a
     `UIDocumentPickerViewController` for a folder or a set of MPQs (a small Objective-C++ file). The
     chosen MPQs are copied into `Application Support`.
   - Check that the required archives are present (`d2data`, `d2exp`, `d2char`, `d2sfx`, `d2music`,
     `d2speech`, `d2video`, `d2xmusic`, `d2xtalk`, `d2xvideo`, `patch_d2`) and that the patch is
     1.14, with a clear message otherwise.
   - Mark the MPQs `NSURLIsExcludedFromBackupKey` so about 2 GB is not backed up to iCloud.
   - Saves and the ini go to `Documents/Save/` so the user can copy them out through Files.
5. **Paths:** in `KernelPaths.cpp`, map the Mac `~/Library/Application Support/Diablo II` onto the
   app container.
6. **Lifecycle** (SDL's `SDL_EVENT_WILL_ENTER_BACKGROUND`, `DID_ENTER_FOREGROUND`, `LOW_MEMORY`):
   - Going to the background stops all presenting (iOS kills apps that submit GPU work in the
     background), pauses audio, and in single player opens the game menu, which pauses the game.
   - iOS may kill a backgrounded app at any time, which would lose progress since the last save.
     Find a safe save point in single player (the code path the server uses to save a character
     without removing it) and call it on entering the background. **Needs investigation.**
   - `LOW_MEMORY` calls the renderer's `nfpClearCaches`.
7. **Interim renderer:** D2Uni through `SDL_Renderer` (Metal) at 800x600, pillarboxed. This is only
   for testing phases 2 and 3 before the GPU renderer exists.
8. **Audio:** set `SDL_HINT_AUDIO_CATEGORY` to `ambient` or `playback` (to be decided: should the
   silent switch mute the game?).

**Done when:** on an iPhone and an iPad (free signing), the app imports MPQs, reaches the main menu,
creates a character and enters Act 1, and survives going to the background and coming back.

**Status (2026-12-14):** written and checked on Linux; nothing has been built for iOS yet.
- Toolchain: done as `cmake/ios-appleclang.cmake`. `mac-modern.cmake` takes `D2_IOS`, and
  `D2_IOS_SIMULATOR` targets the simulator.
- SDL3: done as `cmake/ios-sdl3.cmake` (now `cmake/sdl3-source.cmake`, shared with Android), which pins 3.4.12 as a static FetchContent build.
- App bundle: done as `cmake/ios-Info.plist.in`. The icon is still to come.
- Game data import: done, with one change from the plan.
  - `MissingGameArchives` checks all 11 archives. The 1.14 patch-version check is not done yet.
  - `IosImport.mm` runs the document picker and copies the files with a progress alert.
  - The MPQs are excluded from backups.
  - The change: the copies go to `Documents/` (the install directory), not `Application Support`.
    That way one folder holds them, whether they came through the picker or through Files.
- Lifecycle: done.
  - Presenting stops while the app is in the background.
  - `SrvSaveAllGamesNow` saves every player on Background and Terminating.
  - `LowMemory` clears the renderer caches.
  - Opening the game menu in single player is moved to phase 3.
- Text input: done. SDL text input runs only while an edit box or chat has focus.
- Audio: done. The session is "ambient", so the silent switch mutes the game. The
  `SDL_AUDIO_CATEGORY` environment variable overrides it.
- Build doc: done, in [building-ios.md](building-ios.md).
- CI: the `ios-simulator` job in `.github/workflows/build.yml` builds the app for the simulator.
  It may fail without failing the workflow until it has passed once.
- To check on a Mac:
  - the build in Xcode;
  - that `IosImport.mm` compiles;
  - that `mach_vm.h`, `spawn.h` and `-no_fixup_chains` work with the iOS SDK.

### Phase 3: hybrid touch input

The touch layer lives in Win32Posix (`UserTouch.cpp`). It turns `SDL_EVENT_FINGER_*` into the same
`WM_*` mouse and key messages the game already handles, so D2Client stays mostly unchanged.
Turn off SDL's touch-to-mouse synthesis (`SDL_HINT_TOUCH_MOUSE_EVENTS=0`) and do the mapping
ourselves. The on-screen buttons are an **overlay**: drawn by the platform layer above the game
(in the new renderer, at native resolution and inside the safe area), not through D2's UI code.

|Gesture or button|Becomes|
|-|-|
|Tap on the world|Left click at that point (move, attack, pick up, talk)|
|Hold or drag on the world|Left button held, cursor follows the finger (keep walking or attacking)|
|Right-skill button, then tap or hold on a target|Right click at the target, or held (casting, Teleport)|
|Two-finger tap|Right click at the midpoint|
|Swipe up on the right-skill button|Opens the skill picker (S), tapping a skill selects it|
|Skill hotbar (up to 8 slots)|F1 to F8|
|Belt buttons 1 to 4|1 to 4 (potions)|
|Stand-still toggle|Shift held|
|Show-items toggle|Alt held, so item labels stay visible and tappable|
|Panel buttons|I (inventory), C (character), T (skills), Q (quests), Tab (map), Esc (menu), Enter (chat)|
|In panels and inventory: tap|Left click (pick up or place an item)|
|In panels: press and hold|Cursor stays there without clicking, so the game shows its hover tooltip|
|In panels: two-finger tap, or right-skill button and tap|Right click (use, equip, sell)|
|Pinch|Reserved for a later zoom setting, once the renderer supports scaling the view|

- The cursor is hidden in touch mode. Its position is the last touch.
- **Last input wins:** a mouse, trackpad or hardware keyboard event hides the overlay and gives
  desktop behaviour (iPad Magic Keyboard). The next touch brings the overlay back.
- Button size and placement scale with the screen's physical size: at least 44 pt targets on iPhone,
  smaller and more spread out on iPad. A settings screen offers left-handed mirroring and button
  opacity.
- Touch tests: a headless test feeds scripted finger events and checks the resulting `WM_*` stream.

**Done when:** a character can be played from Act 1 through killing Andariel on an iPhone using only
touch, including trading, the stash, the cube, and casting skills on a target.

**Status (2026-12-14):** written and tested on Linux with scripted fingers. Not yet tried on a
device.
- `UserTouch.cpp` turns fingers into the mouse.
  - The game says whether a point is on its UI with `Win32Posix_SetTouchUiQuery`: menus, open
    panels, the control panel, and every screen outside a game.
  - On the world, the button goes down after 90 ms, or as soon as the finger moves, and is held.
  - On the UI, a tap clicks when the finger lifts. A finger held for 350 ms or dragged only moves
    the cursor, which shows the tooltip.
  - Two-finger tap: right click. Double tap: double click. Last input wins.
  - Tests: `d2_user_test --touch`.
- `UserOverlay.cpp` provides the buttons from the table above, with these changes:
  - The skill picker is a swipe up from the right-skill button.
  - The right-skill button works held (while another finger taps) or tapped to arm the next touch.
  - The buttons send keys through the same path as a hardware keyboard.
- D2Uni draws the buttons over the picture with SDL's debug font. Proper icons come with D2Gpu in
  phase 4.
- In touch mode the hand cursor is hidden, both in a game and in the menus. An item held on the
  cursor is still drawn.
- Settings are `[Touch] LeftHanded` and `Opacity` in `Win32Posix.ini`, which the Files app can
  reach. An in-game settings screen is still to come.
- Going to the background opens the Esc menu, which pauses the game, when this process serves the
  game. A joined TCP/IP game runs on.
- To do on a device:
  - Tune the timings (90, 350 and 350 ms) and the 10-point tap distance.
  - Tune the layout. On an iPhone the game's 4:3 picture leaves bars at the sides, and the hotbar
    still covers the picture's lower right corner. Use the bars better.
  - Tune the UI regions in `POSIX_TouchOverUi`, which assume 320-point side panels at 800x600.

### Phase 4: the SDL3 GPU renderer (`D2Gpu`)

A new module, `Source/D2Gpu`, implementing `D2RendererFunctionsStrc` on `SDL_GPUDevice`. Developed and
tested on macOS (Metal) and Linux (Vulkan), then on iOS.

1. **Core (parity with D2Uni at 800x600):**
   - Sprites and tiles uploaded as 8-bit index textures (R8) into frame atlases. Palettes and
     palette shifts (`nfpSetPaletteTable`) become a small lookup texture, so a palette change costs
     no re-upload.
   - Lighting (`D2GfxLightStrc` corners, `nfpSetGlobalLight`) as vertex colours.
   - The draw modes (`DRAWMODE`: trans 25/50/75, additive, multiply, black-out ...) map to GPU
     blend states. A fixed table, checked mode by mode against D2Uni's output.
   - Perspective mode (`nfpSetPerspectiveScale` and related) as a vertex transform.
   - Batching: one buffer of sprite quads per frame, sorted only where D2's draw order requires it.
     The aim is fewer than about 50 draw calls per frame.
   - Shaders written once in HLSL and cross-compiled offline with SDL_shadercross to MSL, SPIR-V
     and DXIL. The compiled blobs are checked in, so builds need no shader compiler.
   - Cutscenes: Bink and Smacker frames (through FFmpeg) uploaded as RGBA textures.
   - Screenshots through a GPU readback.
2. **Widescreen and any resolution.** This affects D2Client and D2Win, not only the renderer:
   - Replace the fixed 640x480 and 800x600 assumptions (screen size globals, panel and HUD
     positions, automap, cursor bounds, how far the game draws the world) with values computed from
     the window size.
   - UI anchoring: control panel to the bottom centre, panels to the left and right edges, all
     inside the device's safe area (notch, home indicator).
   - A UI scale separate from the world zoom.
   - The server's visibility range: single player and the TCP/IP join both run against a 1.14d-style
     server. Check how far a wider view can go before units pop in at the edges. **Needs
     investigation.**
3. **High frame rate:** the game keeps its 25 Hz tick. Rendering runs at the display rate (60 or
   120 Hz ProMotion) and interpolates unit and camera positions between the last two ticks. That
   needs D2Client to keep each drawn unit's previous position. Missiles and animation frames
   advance with the tick.
4. **HD text and UI scaling:** D2Win's text calls (`D2WinFontDrawText` and related) go to a TTF path
   (SDL_ttf, a new dependency), drawn at native resolution. Each D2 font slot maps to a TTF face and
   size. User-supplied fonts are allowed. The DC6 fonts stay as a fallback.
5. **Shaders and HD assets:**
   - A post-process chain (sharpening, CRT, colour grading) as optional passes.
   - A texture replacement pack format: replacement images keyed by archive path and frame index,
     loaded from a folder (`Documents/HD/` on iOS). No assets are shipped: users bring their own.

**Status (2026-12-14), stage 4.1a, a GPU presenter:** done and tested on Linux, on Vulkan through
Mesa's lavapipe.
- How it works:
  - `Source/D2Gpu/Src/gpuPresent.cpp` shows D2Uni's 8-bit frame through the SDL3 GPU API. The frame
    and its palette go up as they are, and `index.frag` does the palette lookup.
  - Sharp, integer and smooth scaling are done with GPU blits, as the SDL_Renderer path does them.
  - The touch buttons are composited on the GPU.
  - The presented picture can be read back, for screenshots and tests.
- D2Uni's SDL back end uses it by default. It falls back to SDL_Renderer when there is no GPU
  device, and `D2_RENDERER=sdl` forces that path.
- `d2_uni_test --gpu` passes the same checks as the SDL_Renderer path, pixel for pixel at 1:1 and 2x.
  CI installs lavapipe so it runs there.
- Changes from the plan above:
  - The game's drawing is still D2Uni's software code. Sprites and tiles as GPU textures, with
    blend states and batching, are stage 4.1b. They're needed for HD assets and for drawing the
    world at native resolution; the presenter already gives exact output and the shader setup.
  - The shaders are GLSL, compiled to SPIR-V with glslang and translated to MSL with spirv-cross
    (`Source/D2Gpu/Shaders/build.sh`). The output is checked in as `gpuShaders.h`. DXIL is left for
    the Windows step in phase 5, and SDL_shadercross can produce it from the same SPIR-V.
- To check on a Mac: the Metal path (MSL entry point `main0`, resource indices in declaration
  order) and an iOS window.

**Design for stage 4.1b, GPU sprites and tiles (2026-12-14).** Survey of what the software
renderer does per pixel (`D2CMP/Src/FastCmp.cpp` `DecompressRLEDispatcher`, `D2Uni/Src`):
- A sprite pixel `s` goes through up to two 256-entry remaps (a palette shift, then a light level)
  and then, for the transparent modes, a 256x256 table indexed by the pixel already on screen:
  `out = blend[dst * 256 + remap(s)]`. Modes 0-2 and 3, 4, 6 all work that way, with the tables
  from the act's `.pl2` (alpha 25/50/75, additive, multiply, and so on).
- Solid rectangles in those modes remap or blend the screen's pixel; lines and outlines plot
  indices.
- Tiles go through D2gfx's own software blitters (`gpUniHelpers`), with light per corner or per
  32-pixel column, also through the light tables.

So the result depends on the destination pixel, which fixed-function GPU blending can't read,
and fixed blend states would only approximate D2's look (as its Direct3D and Glide modes did).
The design that keeps the software output exactly:
- **Record, then composite.** D2Uni's draw slots record commands (rectangle, source, tables) in
  place of drawing. A compute shader composites them per 8x8 tile of the screen: each thread is a
  pixel, walks its tile's commands in order and applies the same tables, in palette indices. The
  CPU sorts commands into tiles; the GPU does the pixels.
- **Sources** are decoded once into a GPU buffer, index plus coverage, keyed by the cel. Tables are
  uploaded when they change (they are rewritten in place on an act change, so their contents are
  hashed); a unit's own palette shift goes into a per-frame table area.
- **The frame stays on the GPU**, as an index texture that `index.frag` presents as today. It is
  read back only for screenshots and tests.
- **Checking:** a shadow mode draws both ways and counts the pixels that differ, in
  `d2_uni_test` and, with game data, in a real run. The software path stays as the fallback.
- This is the palette mode the "done when" line asks for. An RGB mode, for HD art and shaders,
  later uses the same command list and compositor, with arithmetic blends where the tables are.

Steps: (b1) the recorder, the source cache and the compositor for sprites, rectangles and lines,
checked in `d2_uni_test`; (b2) the tiles and their lights; (b3) the shadow check in a real run,
then the GPU path as the default.

**Status of 4.1b (2026-12-14).** Step b1 is done:
- `Source/D2Uni/Src/uniGpu.cpp` records D2Uni's sprite draws (DrawImage, Perspective, Shifted,
  VerticalCrop, Clipped, Shadow), solid rectangles in every table kind, lines and outlines. The
  recorder repeats CelCmp's clipping, and a cel's RLE is decoded once into the source cache.
- `Source/D2Gpu/Src/gpuComposite.cpp` bins the commands into 8x8 tiles; `composite.comp` runs them
  in order, one thread per pixel, into a frame buffer that stays on the GPU; `index_frame.frag`
  presents it.
- `D2_GPU_DRAW=off` (the default), `shadow` (both draw, the GPU's frame is read back and compared;
  the first 20 differing frames are logged) or `on` (the GPU alone; the back buffer is read back
  only for `GetBackBuffer` and screenshots).
- `d2_uni_test --gpu-draw` (ctest `d2_uni_test_gpu_draw`, on lavapipe) draws every draw mode with
  and without a light, a palette shift and a unit palette, flipped, cropped and clipped sprites,
  shadows and sprites off each edge, over a background of many colours, with all 72 tables filled
  with distinct values. The GPU's frames match the software renderer's pixel for pixel, in both
  modes; a deliberately wrong table offset is caught.

Step b2 is done too: the tiles.
- D2gfx's software tile blitters moved, unchanged, from `D2GFX.cpp` to `D2GFXTiles.cpp`, so that
  `d2_uni_test` links the real ones as its reference.
- D2gfx hands a renderer its tile state through a new helper slot,
  `D2GfxHelperStrc::nfpGetTileState` (`Source/D2gfx/D2GfxTileStateStrc.h`): the tile clip
  rectangle, the 49 light tables, the line buffer, the blend tables, the isometric block's row
  layout, and the low-quality and perspective flags.
- D2Uni records floors (isometric and run-length blocks), walls, roofs and shadow tiles as one
  command kind. A block is decoded once into the source cache. Its light is none, one table, or
  a gradient through the line buffer, as D2gfx picks it; roofs and blended shadows go through a
  blend table (roofs with the lit pixel as the row).
- Two quirks of D2gfx's clipped paths are copied, since the frame must match: a run clipped on the
  left reads its light from the run's start, not from the first pixel drawn; and an isometric floor
  block clipped at the top starts its light gradient at the first row it draws.
- `d2_uni_test --gpu-draw` now also draws floors, walls, roofs (each alpha band) and shadow tiles
  (blended and not) under flat, steep and full lights, across every edge and under the control
  panel's band, with no side panel, the left one and the right one, and in low quality. Every
  frame matches the software renderer pixel for pixel, in shadow mode and in `on` mode.

Left for b3: the shadow check in a real game run (it needs the game's MPQs), then `on` as the
default; and the Metal path on a Mac. The source cache hashes each block's and cel's data on every
draw. It still does, but with a four-lane hash (xxHash64's round) that runs at about 11 GB/s here
against 3.7 for the old single chain. A key by address alone is not safe: DCC frames are decoded
into LRU buffers that are reused at the same address for other frames of the same size.

**Survey for step 2, widescreen (2026-12-14).** What fixes the size today:
- **D2gfx:**
  - `gnD2GFXResolutionMode` holds the mode: 0 is 640x480; 1 is 800x600 in the menus; 2 is 800x600
    in a game.
  - A mode 3 (1344x700) already exists in `GetWindowSizeByResolutionMode`, the only table that
    turns a mode into pixels, but nothing ever sets it.
  - `Game/Main.cpp` picks the starting mode, D2Launch forces mode 1 in the menus, and D2Win keeps a
    copy of the mode.
- **D2Uni:**
  - `sdlCore.cpp` has its own {640, 800} x {480, 600} table and accepts only index 0 or 1.
  - Everything after surface creation reads `gnUniScreenWidth` and `gnUniScreenHeight`.
  - `UniSpriteSetResolution` sets the sprite clip to 640 or 800 from a boolean.
- **D2Client, sizes:**
  - `ClientModeInGame::SetScreenResolution` is the only place that writes `ScreenSizeX`,
    `ScreenSizeY` and `nScreenMode`.
  - `nScreenMode` picks the 640 or 800 rows of `Inventory.txt`.
- **D2Client, what already follows the screen size:**
  - The world view (`Path::TypeOfUiOverlayOverWorld`, then `View::SetViewRectangleSize`, from
    `WindowSizeX/Y`) and the tile grid (`Wall2.cpp`).
  - Culling, weather, the cursor and the automap clip.
  - The control panel, which is drawn relative to the screen size.
- **D2Client, what doesn't:**
  - About 15 places test `GetResolutionMode() == 2` rather than a size: floor edges, the Ancients
    sky, help, level-up, the quest log, the panels and list boxes.
  - The side panels are 640 layouts moved by one offset, `gnPanelOffsetX/Y`: (80, -60) at
    800x600. That offset is used about 324 times in 11 files.

The approach that follows from this:
1. **A size, not an index.** Use mode 3 as "the window's shape": the height stays 600 and the
   width follows the window's aspect ratio (about 1300x600 on a 19.5:9 iPhone, 1066x600 at 16:9).
   D2gfx asks Win32Posix for it.
   - D2Uni's table goes. Surfaces take the size D2gfx gives.
   - The sprite clip becomes the width.
2. **Treat mode 3 as large.** Every `GetResolutionMode() == 2` test becomes "800x600 or larger".
   `nScreenMode` stays 1, so the 800 rows of `Inventory.txt` apply.
3. **Anchor the panels.** Split `gnPanelOffsetX` into a left and a right offset:
   - left panels keep the 800x600 position, anchored to the left edge;
   - right panels are anchored to the right edge;
   - the control panel art is centred.
   That is one change in `ui.cpp` and then the right-side uses of the offset, not all 324.
4. **Turn it on behind a setting** (`[Video] Wide=1` in `Win32Posix.ini`), off by default, until the
   panels are checked. Test it with reference screenshots from a scripted run (`D2_POSIX_SCRIPT`)
   once game data is available.
5. **Still open:** the server's visibility range at about 1300 pixels wide.

**Status of step 2 (2026-12-14): built, behind the setting, not yet seen with game data.**
- Size: `Win32Posix_WideWidth(600)` gives the width from the primary display's shape (even, 800
  to 1600; `D2_WIDE=16:9` names a shape). D2gfx's `GetWindowSizeByResolutionMode(3)` returns it,
  and D2Uni builds its surface at it, with the sprite clip at its right edge.
- Mode: D2Client's `SetScreenResolution` asks for mode 3 wherever it would ask for 2 (in a game),
  with `nScreenMode` 1. `D2gfx::GetLayoutResolutionMode()` reports 3 as 2, and the D2Client
  layout tests use it; window sizing and the cutscene restore keep the real mode.
- Panels: one change from step 3 above. They stay against the centre line, as at 800x600, at
  `gnPanelOffsetX = (width - 640) / 2`. The game already draws no world in an open panel's half
  of the screen, so anchoring them to the edges would have moved the split as well. The
  `800BorderFrame` art moves with them, and D2Uni's floor and roof culling follows the centre
  line when wider than 800.
- Window: on POSIX, D2gfx's `ResizeWindow` sets the client to the mode's size every time, in
  full screen too: the client is the game's logical size, scaled into the real window.
- Touch: an open panel's half of the screen counts as UI.
- Checked: `d2_uni_test` and `d2_uni_test --gpu` draw and present a 1066x600 frame, with a
  sprite right of x 800.
- Leftovers, done the same day:
  - the control panel: on wide screens its strip is filled black under the 800-wide art, so the
    pieces at the edges and in the centre read as one bar;
  - the Ancients' sky repeats its four columns across any width; the end-game art is centred;
  - the safe area: the picture is fitted inside the window's safe area (an iPhone's notch and
    home indicator, a Mac's camera housing in full screen), and the wide width follows the safe
    area's shape when the window covers its display, so it still fills it.
- Known gaps, to look at with game data:
  - how the control panel looks wider than 800 (its art may want a proper filler piece);
  - anything else that assumed 800, once a scripted run gives reference screenshots;
  - the server's visibility range (point 5).
- Not checked here: the safe-area fit needs a device or the simulator (SDL's dummy and offscreen
  drivers report none).

**Status of step 3, high frame rate (2026-12-14): built, behind the setting, not yet seen with
game data.**
- Setting: `[Video] HighFrameRate=1` in `Win32Posix.ini`, or `D2_HIGH_FPS=1`. Off by default.
- Loop (`D2Client/Game/Game.cpp` `GameLoopFrame`): the game still updates at 25 Hz. With the
  setting on, the client draws on every pass of the loop, not only after an update, as long as it
  keeps up (the same rule, above 22 frames per second, that the original already uses between
  updates in a network game). Below that, the original frame skipping takes over. The loop yields
  1 ms instead of 10, and the display's vsync paces it. `CADisableMinimumFrameDurationOnPhone` in
  the iOS Info.plist lets ProMotion iPhones go above 60 Hz.
- Interpolation (`D2Client/Game/Smooth.cpp`): after each client update it notes the screen
  position (`pDynamicPath->ScreenPos`) of every player, monster and missile. Just before a frame
  is drawn it moves each one to the point between its last two positions that matches the time
  since the update, and it puts the real positions back right after the draw. Game logic never
  sees the drawn positions. The camera follows the player's drawn position, so it is smooth too.
- What it leaves alone:
  - jumps of more than 96 pixels (teleports, town portals, a unit placed anew);
  - units new since the last update, or out of sight for one;
  - units moved since the update (by a packet);
  - memory reused by another unit;
  - frames drawn 40 ms or more after the update (a late update shows the real position, never
    beyond it).
- The cost: what is drawn is up to one update (40 ms) behind the game, as with any interpolation
  between two known positions. Animation frames still step with the 25 Hz update.
- Checked: `d2_smooth_test` (ctest) on fake units, covering each case above.
- To check with game data: that walking, running and missiles look smooth; that nothing jitters at
  the transition into a new room; how the mouse feels (clicks map against the real positions, the
  picture is up to 40 ms behind); and the frame rate an iPhone and an iPad hold.

**Status of step 4, HD text (2026-12-14): built and tested in `d2_uni_test`, not yet seen with game
data. UI scaling is not done.**
- Turning it on: it needs `D2_GPU_DRAW=on` (the GPU compositor) and a font: `[Text] Font=<file>`
  in `Win32Posix.ini` for every slot, or `[Text] Font<slot>=` for one (0 Font8 ... 13
  FontInGameChat; `0` keeps D2's font for that slot), or `D2_FONT=<file>`. A relative path is
  relative to the install folder (Documents on iOS). `[Text] Scale=` (or `D2_FONT_SCALE`) sizes the
  letters against D2's. No font is shipped: the player brings their own TrueType or OpenType file.
- How it works:
  - D2Win still lays text out (where each character goes, widths, wrapping, centring). Just
    before drawing each character's DC6 frame, it names the character to D2gfx
    (`D2gfx::SetTextGlyph`, `D2GfxTextGlyphStrc.h`). The renderer reads that through a new helper
    slot, `D2GfxHelperStrc::nfpGetTextGlyph`, and uses it only for a draw of the same DC6 and
    frame.
  - D2Uni's recorder (`uniGpu.cpp`) turns such a draw into a text glyph instead of a sprite. That
    needs: the font has the character, no light, and a solid draw or one of the 25, 50 and 75%
    modes. Otherwise D2's glyph is drawn as before.
  - Each font is measured once from its own "H": the baseline, the cap height, and its main
    colour index, which the glyph's palette shift recolours.
  - `composite.comp` also writes, per pixel, the last command that changed it.
  - The presenter draws the glyphs after the frame, at the window's own resolution
    (`gpuText.cpp`, `text.vert`, `text.frag`). They come from an atlas that stb_truetype
    (`3rdparty/stb`) rasterises at the current scale, in the palette's colour. A glyph is hidden
    where a later command drew, so the cursor, an item on it, or a panel still covers text.
- Changes from the plan above: stb_truetype instead of SDL_ttf (one header, no FreeType to build
  for iOS). The fonts are picked per D2 font slot rather than mapped to sizes: the size comes from
  D2's own glyphs.
- Checked: `d2_uni_test --gpu-draw` (ctest `d2_uni_test_gpu_draw`) with DejaVu Sans:
  - an HD glyph is not drawn into the 8-bit frame;
  - it stands on D2's baseline, as tall as D2's "H";
  - it is in the font's colour, and in the shifted colour under a palette shift;
  - it is half blended at 50%;
  - a rectangle drawn after it covers it;
  - at 2x it is drawn at 2x, not scaled up.

  A character the font lacks, or a glyph with no hint, keeps D2's DC6 glyph. Breaking the
  covering or the palette shift on purpose fails the test.
- Known limits, to check with game data:
  - Text exists only in the presented picture: screenshots through `GetBackBuffer` and the
    shadow comparison do not see it.
  - A frame that does not redraw some text (if the game ever leaves part of the screen as it
    was) loses it, since the list is rebuilt every frame.
  - Glyphs that are not letters (the monster indicators, D2's coloured "image" characters) stay
    D2's.
  - The look: fonts per slot, sizes, and centring a TrueType letter in D2's advance.
- UI scaling: see the status of the large layout below.

**Status of step 4, UI scaling: the large layout (2026-12-14): built, behind the setting, not yet
seen with game data.**
- Setting: `[Video] LargeUi=1` or `D2_LARGE_UI=1`, with widescreen on. The wide mode then has 480
  rows instead of 600 and is laid out as D2's own 640x480 screen (`nScreenMode` 0, its
  Inventory.txt rows and control panel art), as wide as the display's shape (854 on 16:9).
  Everything on screen is a quarter larger: panels, the control panel, the orbs, text (HD text
  follows), and the world too.
- Why not a UI scale separate from the world: D2Client has one screen size, used both to lay the
  UI out and to map the mouse into the world, and the UI is drawn into the same frame as the
  world. Scaling the UI alone would mean a second frame for the UI, two mouse spaces, and every
  panel's hit tests in the UI's; too much to change without game data to check it against. The
  large layout uses a layout D2 already has.
- Changes: `Win32Posix_WideHeight()`; D2gfx's mode 3 size and `GetLayoutResolutionMode()` (mode
  3 reports 0 then); D2Client's `SetScreenResolution` asks for mode 3 in place of 0 or 2; the panels
  sit against the centre line at `(width - 640) / 2`; the 640 control panel's strip is filled when
  wider; D2Uni's floor and roof culling follows the centre line for either layout; the wide width's
  minimum is 640 at 480 rows.
- Checked: `d2_uni_test --gpu` with `D2_LARGE_UI=1` (ctest `d2_uni_test_large_ui`): an 854x480
  frame, drawn to its right edge and presented whole.
- To check with game data: the 640 layout's panels, belt and buttons on a wide screen (it has had
  no widescreen pass of its own, unlike the 800 layout), and whether text stays readable on a
  phone at this size.

**Status of step 5a, post-processing (2026-12-14): built and tested in `d2_uni_test --gpu`.**
- Turning it on: `[Post]` in `Win32Posix.ini` with `Preset=` (`none`, `sharp`, `crt`, `vivid`) and
  any of `Sharpen=`, `Scanlines=`, `Mask=`, `Vignette=`, `Brightness=`, `Contrast=`, `Saturation=`,
  `Gamma=` over it; or `D2_POST=` with the same as a list, e.g. `D2_POST=crt,vignette=0`.
  `D2_POST=0` turns it off whatever the file says. Neutral values skip the pass.
- How it works: `post.frag` is one pass after the frame and the HD text and before the touch
  buttons, so the buttons stay sharp. It reads the window-sized picture and writes a second
  texture, which is what is shown and read back.
  - Sharpen: an unsharp mask over the four neighbours one game pixel away.
  - Grading: gamma, then contrast about mid grey, brightness, then saturation.
  - Scanlines: each game row is darker toward its edges (a sine across the row).
  - Mask: an aperture grille, by window pixel column.
  - Vignette: darker toward the picture's corners.
  - The black bars around the picture are left alone.
- Checked: grading, sharpening and scanlines at 2x, each sampled pixel against the same maths on
  the CPU (within 2 of 255); off again gives the game's picture back; the settings list (presets,
  values over them, clamping, unknown names). Swapping two parameters fails the test.
- To check by eye: the presets with game data on a phone and on a large screen. The mask is meant
  for a window at 3x or more.

**Status of step 5b, HD asset packs (2026-12-14): built and tested in `d2_uni_test --gpu-draw`.
No pictures are shipped.**
- A pack is a folder of PNGs, each named after the sprite frame (DC6 cel) it replaces: the 16 hex
  digits of the hash of the frame's header and pixel data, e.g. `0123456789abcdef.png`. That is the
  key the source cache already computes, so finding a replacement costs nothing extra. A picture
  may be any size; it is stretched over the frame's rectangle (4x is the natural choice).
- Making one: `D2_HD_DUMP=<folder>` (or `[HD] Dump=`) writes every frame the game draws, the first
  time it is drawn, as such a PNG in the palette of the moment, with clear pixels where D2 draws
  none. Upscale or repaint the ones you want and put them in the pack. Dumping needs the recorder:
  `D2_GPU_DRAW=shadow` or `on`.
- Using one: `[HD] Pack=` or `D2_HD=` (default `HD`, relative to the install folder: `Documents/HD`
  on iOS; `0` for none), with `D2_GPU_DRAW=on`.
- How it works (`gpuHd.cpp`, `hd.frag`, reusing `text.vert`): the recorder turns the draw of a
  frame the pack has into a picture over the frame instead of a sprite command, as HD text does.
  It is drawn at the window's resolution, hidden where a later command drew (the writer buffer),
  in an RGBA atlas of 2048x2048. A light table becomes a tint: each channel's average through the
  table against the palette's own. D2's 25, 50 and 75% modes become alpha.
- Changes from the plan above: keyed by content hash, not by archive path and frame index. The
  renderer never sees archive paths (a cel arrives as pixels), the hash needs no new plumbing
  through D2CMP, and the dump gives artists the names. A frame that changes between patches gets
  a new name, which is what a replacement for it should do too.
- Checked: the dump is one PNG per frame, the right way up, in the palette's colours, clear around
  the drawn pixels; a 2x picture replaces its frame texel for texel at 2x; the frame is not drawn
  into the 8-bit frame; a rectangle drawn after it covers it; 50% blends it; a light table tints
  it; a draw with a palette shift keeps D2's frame. Leaving the dump bottom-up, or never hiding the
  picture under later draws, fails the test.
- Known limits:
  - Draws with a palette shift (unit colours, item colours) and the other blend modes (additive,
    multiply, the shadow tables) keep D2's frames.
  - Tiles (floors, walls, roofs) are not replaced: only frames drawn as cels. That covers the UI,
    items, the cursor and objects. DCC animations (monsters, players) are decoded into cels in
    the sprite cache before they are drawn, so their frames should dump and replace the same way;
    not yet seen with game data.
  - HD pictures are drawn before HD text, so a picture drawn over text in game order still shows the
    text on top.

**Done when:** `D2Gpu` is the default on macOS, Linux and iOS. It matches D2Uni pixel for pixel on a
set of reference frames at 800x600 (palette mode, no extras). It runs Act 1 at the native
resolution and refresh rate of an iPhone and an iPad.

### Phase 5: one renderer everywhere, delete the rest

1. **Windows:** the Windows build uses native Win32, not Win32Posix. Create the SDL window around the
   game's `HWND` (`SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER`) and run `D2Gpu` on D3D12, or Vulkan as
   a fallback. Check that the SDL3 GPU API works in the **32-bit** reference build. **Risk:** if it
   doesn't, the 32-bit build needs the 64-bit Windows build to become the reference first.
2. **Delete** D2Uni, D2OpenGL, D2DDraw, D2Direct3D, D2Gdi, D2Glide, D2Rave, the D2gfx mode table rows
   for them, `-opengl`, `-nogl` and the `REDIVIVUS_OPENGL` option. Update `README.md`,
   `docs/build-targets.md` and `project.json`.
3. **Tests:** `d2_uni_test` goes with D2Uni. Replace it with `d2_gpu_test`: it renders the reference
   frames headless and compares them with stored PNGs. CI runs it on Linux with Mesa lavapipe
   (software Vulkan) and on the macOS runner with Metal. `d2host` and the other headless tests need
   no renderer.

**Status of phase 5 (2026-12-14): not started, on purpose.** Each step waits on something this
environment cannot give:
- Windows on D2Gpu needs a Windows machine (or at least MinGW and Wine) to build and run the
  32-bit reference build, and the risk above is exactly what such a run would answer.
- Deleting the old renderers waits on D2Gpu being seen to work: with game data (the b3 shadow
  run, then `D2_GPU_DRAW=on` as the default) and on Metal. Until then D2OpenGL is the fallback on
  the Mac, and the Windows build still draws through D2DDraw, D2Direct3D, D2Gdi and D2Glide.
  D2Uni stays in any case for now: it is where the GPU recorder sits, and the software renderer is
  the reference the shadow mode compares against.
- `d2_gpu_test`: `d2_uni_test --gpu` and `--gpu-draw` already render headless on lavapipe and
  check the presented pixels (against the software frame, which is exact, rather than stored
  PNGs). Splitting it out belongs with deleting D2Uni.

### Phase 6: finishing the iOS build

- **Videos:** FFmpeg built as static libraries for iOS with only the Bink and Smacker decoders (LGPL,
  no GPL parts), linked rather than loaded at run time. Until then the videos are skipped, as on a
  Mac without FFmpeg.
- **Joining a TCP/IP game:** an IP entry field through the on-screen keyboard, the local network
  permission prompt the first time, and a test against `d2host` on Linux.
- **iPad keyboard and mouse:** check hotkeys, Cmd-key behaviour and right click on the trackpad.
- **CI:** a GitHub macOS job that builds the iOS simulator app and an unsigned device build, and runs
  the headless tests in the simulator. Signing stays on the developer's Mac (free team).
- **Docs:** `docs/building-ios.md` covering building, signing with a free Apple ID, the 7-day
  re-signing, and importing the MPQs.

**Status of phase 6 (2026-12-14):**
- Videos: `cmake/ffmpeg-static.sh <source> <iphoneos|iphonesimulator|android|host> <prefix>` builds FFmpeg
  6.1.1 as static libraries with only the Bink and Smacker decoders and demuxers, LGPL, nothing
  autodetected (17 MB of `.a` on Linux). `-DREDIVIVUS_IOS_FFMPEG=<prefix>` links them into the
  app; `d2_ffmpeg.cpp` then fills its table with the functions' own addresses
  (`D2_FFMPEG_STATIC`) instead of opening dylibs. Checked on Linux with the `host` build: the
  static table links, has all five decoders and both demuxers, and no others (H.264 absent);
  the libraries say "LGPL version 2.1 or later". The iOS cross-compile itself needs the Mac.
- TCP/IP join: the IP field is D2's own edit box, so the on-screen keyboard already comes up for
  it (phase 1). The keyboard now neither capitalises nor autocorrects (any of D2's fields: names,
  IPs, chat). `NSLocalNetworkUsageDescription` was already in the Info.plist. Not done: the run
  against `d2host`, which needs the game data on both ends.
- CI: the iOS job is a matrix of the simulator build and an unsigned device build
  (`CODE_SIGNING_ALLOWED=NO`) that also builds and links FFmpeg and checks it is in the binary.
  Running the headless tests in the simulator is not done: they are Linux and macOS executables,
  not app bundles. The workflows are still off, as asked.
- Docs: `docs/building-ios.md` has the videos, the graphics settings and joining a game.
- Not done here (needs a device): iPad keyboard and mouse (hotkeys, Cmd keys, right click on the
  trackpad).

### Phase 7: Android

Reuse everything that is SDL3: Win32Posix, the touch layer, D2Gpu on Vulkan. What is new: NDK and
Gradle packaging through SDL3's Android project template, MPQ import through the Storage Access
Framework, the activity lifecycle, and the different safe-area and back-button behaviour. Not
planned in detail until iOS is done.

**Status (2026-12-14): built, not yet run.** The APK builds here (NDK r27c, SDK platform 35,
Gradle with AGP 8.7.3): `libmain.so` and `libSDL3.so` for arm64-v8a, every symbol resolved
against API 28, FFmpeg linked in. No emulator could run here (no KVM), and no device was at
hand, so nothing has started yet. How to build and install it: [building-android.md](building-android.md).
What was done, step by step:
1. `D2_OS_ANDROID` in `D2Arch.h`, set with `D2_OS_LINUX` (bionic is a Linux libc, and the game
   keeps the Linux build's behaviour), and `D2_OS_MOBILE` (iOS or Android) for the defaults that
   suit a phone: touch on, text input on demand, no process spawning (`UserTouch.cpp`,
   `UserMessages.cpp`, `Shell.cpp`). The audio session stays iOS only.
2. The build is `cmake/linux-modern.cmake` itself, which `CMakeLists.txt` takes for `ANDROID`
   (no separate `cmake/android.cmake`): no D2OpenGL, SDL3 from source as `libSDL3.so`
   (`cmake/ios-sdl3.cmake` became `cmake/sdl3-source.cmake`, shared), and `d2_modern` a shared
   library named `main`, linked `-z max-page-size=16384` (16 KB-page devices) and `-Bsymbolic`
   (FFmpeg's NEON code addresses its tables PC-relative). Two bionic gaps: `backtrace` (API 33)
   is the unwinder's walk plus `dladdr` in `Shell.cpp`; `dlopen(nullptr)` does not reach
   `libmain.so`'s symbols, so the main module is found through `dladdr` (`KernelProcess.cpp`).
3. `android/`: a Gradle project after SDL3's template. `DiabloActivity` extends `SDLActivity`,
   whose Java sources come from the SDL3 tree named by `sdl3.dir`; Gradle runs the tree's CMake
   for `d2_modern` and `SDL3-shared`. Landscape (`sensorLandscape`), full screen with the system
   bars hidden until a swipe.
4. The install folder is the app's folder on the shared storage
   (`SDL_GetAndroidExternalStoragePath`, `Android/data/org.redivivus.diablo2/files`), reachable
   over USB; HOME and TMPDIR are the app's internal and cache folders; stdout and stderr go to
   logcat (`Android.cpp`, `Win32Posix_AndroidStart`, the first thing `main` does). The import is
   the activity's own (`importGameData`, called through JNI from `GameData.cpp`'s mobile branch,
   shared with iOS): `ACTION_OPEN_DOCUMENT` with multiple selection, each `.mpq` copied in
   through a `.part` file under a progress dialog. Not `SDL_ShowOpenFileDialog`: it returns
   `content://` URIs without the file names.
5. Lifecycle: SDL 3.4 handles Android's pause and resume on the thread that pumps events (the
   game's), so the phase 2 watch runs there as on iOS, and the characters are saved on the way
   to the background. Nothing new was needed.
6. The back button is Esc (`SDL_HINT_ANDROID_TRAP_BACK_BUTTON`, `SDL_SCANCODE_AC_BACK` in
   `UserKeys.cpp`).
7. FFmpeg: `cmake/ios-ffmpeg.sh` became `cmake/ffmpeg-static.sh`, with an `android` target (NDK
   clang for API 28). `d2_media.h` now reads `d2_platform.h` before FFmpeg's headers, which
   matters wherever `<sys/types.h>` has a `u_long` (Linux and Android).

Also new, for every POSIX build: `[Environment]` in `Win32Posix.ini` sets the variables the
documentation names (`D2_GPU_DRAW=on`, ...) unless the process has them
(`POSIX_ApplySettingsEnvironment`), since an app on a phone starts with none. `d2_user_test`
checks it. CI: an `android` job in `build.yml` builds the release APK with FFmpeg and keeps it.

Left to do on a device: the first start, the import, Vulkan through SDL3's GPU API (the shaders
are the SPIR-V Linux uses), the safe area on a phone with a cut-out, and the frame rate.

## Risks and open questions

|#|Topic|What we need to find out or decide|
|-|-|-|
|1|Saving when iOS kills the app|Is there a safe way to save a single-player character without exiting the game? If not, autosave on entering the background is a new feature, and save corruption has to be ruled out.|
|2|Widescreen and the server|How far can the view widen before the server's unit visibility shows units appearing at the edges? Is changing the server's range acceptable for single player only?|
|3|SDL3 GPU on 32-bit Windows|If it doesn't work, the 64-bit Windows build becomes the reference before the old renderers can be deleted.|
|4|Interpolation and game logic|High frame rate must not change game behaviour. Only drawn positions may be interpolated, never logic state.|
|5|Minimum iOS version|iOS 16 is proposed (SDL3 GPU needs Metal on iOS 13 or later). Are older devices needed?|
|6|Free signing|Builds expire after 7 days. Is that acceptable long-term, or is a paid account planned (TestFlight, year-long signing)?|
|7|Memory|The game reserves 96 MB at start (`WINMAIN.cpp`) plus the MPQ caches and the new texture atlases. Measure on the smallest supported iPhone.|
|8|Silent switch|Should the iPhone's silent switch mute the game (`ambient`) or not (`playback`)?|
|9|Legal|Personal builds only. No MPQs, game art or icons in the repository or in any build that is passed on.|

## Order of work (summary)

1. Phase 1: 64-bit fixes and the platform split, on macOS.
2. Phase 2: iOS bring-up on D2Uni, in parallel with phase 4.
3. Phase 3: touch.
4. Phase 4: D2Gpu core, then widescreen, then high frame rate, then HD text, then shaders and HD
   assets.
5. Phase 5: Windows on D2Gpu, delete the old renderers.
6. Phase 6: videos, networking, CI and docs for iOS.
7. Phase 7: Android.
