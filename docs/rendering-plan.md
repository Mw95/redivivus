# Rendering plan

A modern rendering pipeline for this fork: a GPU renderer on current APIs, then widescreen, high
frame rates, HD art and text, and custom shaders. Byte-matching against 1.14d is not a goal on this
fork. Code that is no longer needed, such as the old renderers, is deleted.

## Decisions

|Question|Decision|
|-|-|
|Goal|Modernise the game: widescreen, higher frame rates, HD assets and text. Game code changes as needed.|
|Colour accuracy|Translucency is blended in RGB on the GPU. Small differences from the 8-bit palette blends are accepted, and the golden-frame tolerances measure them.|
|Graphics API|SDL3's GPU API: Vulkan on Windows and Linux, D3D12 where Vulkan drivers are poor, Metal on the Mac. M1's shaders are GLSL, compiled ahead of time to SPIR-V and MSL (glslangValidator, spirv-cross). D3D12 needs DXIL, from dxc or SDL_shadercross, which can also compile mods' shaders at run time.|
|Old renderers|D2Gdi, D2DDraw, D2Glide, D2Direct3D, D2OpenGL and D2Rave are deleted once the GPU renderer covers them. D2Uni (software) stays as the fallback and the test reference, ported to Windows.|
|Minimum hardware|Vulkan 1.1, D3D12 feature level 11_1 or Metal (roughly 2013 and later). Anything older runs the software renderer.|
|Multiplayer|Redivivus clients only. Server-side changes are allowed, such as how far out the map loads for widescreen.|
|Mods|Custom shaders: post-processing passes and parameters from Lua.|
|Fonts|A free font that looks like the original by default, rendered from outlines. The original look stays available as an override.|
|HD art|A loader for replacement art, plus batch tools to export every original frame and import upscaled art.|
|Tests|CI renders in software (lavapipe for Vulkan, WARP for D3D12) on synthetic traces. Traces made from game data are made locally and not committed.|
|Location|New code in `Redivivus/Render/`. The GPU renderer is chosen with `-gpu`, until it becomes the default. It takes the software renderer's row (mode 2), not a new mode 8, so the game gives it the software inputs without changes elsewhere.|

## Milestones

**M0: render traces (done).** A recorder for the renderer table's calls, a replay through any
renderer with golden-frame comparison, a synthetic trace and CI tests. See
[Redivivus/Render/Trace/README.md](../Redivivus/Render/Trace/README.md).

**M1: the GPU renderer, at parity (done on Linux; Metal unverified).** See
[Redivivus/Render/Gpu/README.md](../Redivivus/Render/Gpu/README.md).
- A renderer table in `Redivivus/Render/Gpu/`, chosen with `-gpu`.
- Each frame's draws are recorded in order, one instance each, and drawn in batches that share a
  blend state.
- Sprites and tiles are index textures in an atlas. The shader applies the remap, light and gamma
  tables, then the palette, as the software blitters do, including the floor and wall light ramps.
- Only the blends differ from D2Uni: they are RGB, not the 8-bit tables. On the synthetic trace,
  every other pixel is identical and no pixel is more than 37 out of 255 away.
- The frame is scaled into the window and read back for screenshots and traces. Bink is presented
  as its own frame; Smacker frames are drawn as images.
- The replay's `--compare` against D2Uni's golden frames is the acceptance test, in Linux CI on
  lavapipe.

Still open from M1: running Metal on a
Mac; gamma and contrast in the shader; the sharp scale mode; and trying Bink, Smacker and a real game
session, which need the game's data.

**M2: drop the old renderers (done; untested on real Windows hardware).**
- D2DDraw, D2Direct3D, D2Gdi, D2Glide, D2OpenGL and D2Rave are deleted, with their globals, their
  Lua override layouts, the Mac texture manager and the `-3dfx`/`-opengl`/`-d3d`/`-nogl` switches.
  The renderer selector has one filled row, mode 2 (D2Uni), on every client; `-gpu` swaps in the GPU
  renderer's table. The video setup tool (D2VidTst) was never reconstructed here, so it had nothing
  to remove.
- Every client build defines `D2_BACKEND_SDL` and links SDL3: Windows, Linux and the modern Mac.
  D2Uni's SDL back end and the GPU renderer build on Windows from the same sources.
- On Windows, `Redivivus/Render/Host/RenderHostWin32.cpp` wraps the game's own HWND in an SDL window,
  scales the picture into it (`-scale`, `D2_SCALE`) and maps the mouse back to game pixels;
  `D2GFX_SetCursorGamePos` maps the other way for the game's cursor warps. Full screen is a
  borderless window over the monitor; the 8-bit display mode change is gone.
- The GPU renderer's shaders are built for D3D12 too (DXIL, through DXC), so `-gpu` runs on
  Direct3D 12 on Windows.
- `d2.exe` records and replays render traces; CI runs the trace tests on a Windows runner against the
  mingw build.

Still open from M2: a session on real Windows (the trace tests only cover the renderer table);
the Visual Studio presets with SDL3; the 1.14d Mac (Carbon) build, which has no video mode left;
the byte-matching tooling, which still lists the deleted modules.

**M3: widescreen and any resolution.**
- A logical view size worked out from the window, replacing the three fixed resolution modes.
- UI panels anchored to screen edges or the centre, with their mouse hit tests moved with them.
- The client's view, the map loading range and the automap widened to match.

**M4: high frame rate.** The game logic stays at 25 updates a second. The renderer keeps the last
two game updates and interpolates positions and the camera between them, using the sprite identity
the traces already carry. Animations still step at the original rate. The cursor, the UI and
particles update every displayed frame.

**M5: HD text.** Text rendered from vector outlines at the game's text drawing call (`DRAW_text` in
D2Win), keeping the original metrics, colour codes and line wrapping.

**M6: HD art.**
- Replacement images keyed by sprite file, frame and direction, and by tile index.
- A mask image per replacement, so colour tints still apply to full-colour art.
- Export and import tools for producing upscaled art.

**M7: custom shaders.** A post-processing chain defined in a preset file, compiled at load time,
with Lua hooks for registering passes and setting parameters.

## Found during M0

**The client prepares inputs per renderer family.**
- Below mode 4 (software, DirectDraw, GDI), each floor tile gets an 8x8 grid of light
  intensities, and a sprite's gamma argument indexes a blend table.
- From mode 4 on (Glide, OpenGL, Direct3D), each floor tile gets a 6x6 grid of lit screen-space
  vertices, and the sprite argument is an RGB light (`Source/D2Client/Draw/dFloor.cpp`).

The GPU renderer starts on the software family's inputs, so it can be compared directly with D2Uni.
Coloured light, which only the hardware family carries, comes after parity, with the client
changed to send it.

**D2OpenGL replays the synthetic trace without crashing.** Against D2Uni, its floors and lit sprites
differ for the reason above, and its blended rectangles differ in colour. It has not been checked
against a trace recorded for its own family.
