# Rendering plan

A modern rendering pipeline for this fork: a GPU renderer on current APIs, then widescreen, high
frame rates, HD art and text, and custom shaders. Byte-matching against 1.14d is not a goal on this
fork. Code that is no longer needed, such as the old renderers, is deleted.

## Decisions

|Question|Decision|
|-|-|
|Goal|Modernise the game: widescreen, higher frame rates, HD assets and text. Game code changes as needed.|
|Colour accuracy|Translucency is blended in RGB on the GPU. Small differences from the 8-bit palette blends are accepted, and the golden-frame tolerances measure them.|
|Graphics API|SDL3's GPU API: Vulkan on Windows and Linux, D3D12 where Vulkan drivers are poor, Metal on the Mac. Shaders are HLSL, compiled with SDL_shadercross, also at run time for mods.|
|Old renderers|D2Gdi, D2DDraw, D2Glide, D2Direct3D, D2OpenGL and D2Rave are deleted once the GPU renderer covers them. D2Uni (software) stays as the fallback and the test reference, ported to Windows.|
|Minimum hardware|Vulkan 1.1, D3D12 feature level 11_1 or Metal (roughly 2013 and later). Anything older runs the software renderer.|
|Multiplayer|Redivivus clients only. Server-side changes are allowed, such as how far out the map loads for widescreen.|
|Mods|Custom shaders: post-processing passes and parameters from Lua.|
|Fonts|A free font that looks like the original by default, rendered from outlines. The original look stays available as an override.|
|HD art|A loader for replacement art, plus batch tools to export every original frame and import upscaled art.|
|Tests|CI renders in software (lavapipe for Vulkan, WARP for D3D12) on synthetic traces. Traces made from game data are made locally and not committed.|
|Location|New code in `Redivivus/Render/`. The GPU renderer is video mode 8, `-gpu`, until it becomes the default.|

## Milestones

**M0: render traces (done).** A recorder for the renderer table's calls, a replay through any
renderer with golden-frame comparison, a synthetic trace and CI tests. See
[Redivivus/Render/Trace/README.md](../Redivivus/Render/Trace/README.md).

**M1: the GPU renderer, at parity.**
- A new renderer table in `Redivivus/Render/Gpu/`.
- Each frame's draws are recorded in order and merged into batches where neighbouring draws share
  state.
- Sprites and tiles are stored as 8-bit index textures in atlases. The shader applies the remap
  table, then the palette, so lighting and colour tints stay exact.
- The final pass scales the image to the window. Gamma is a shader setting, and the screenshot slot
  reads the frame back from the GPU.
- The Bink and Smacker videos become GPU textures.
- The replay's `--compare` against D2Uni is the acceptance test.

**M2: drop the old renderers.** Delete the six modules, the original video setup tool's renderer
choices and the switches that select them. Port D2Uni's SDL back end to Windows as the fallback.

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
