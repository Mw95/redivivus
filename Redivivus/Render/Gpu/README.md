# The GPU renderer

A D2gfx video driver on SDL3's GPU API: Vulkan, and Metal on the Mac. It is milestone M1 of the
[rendering plan](../../../docs/rendering-plan.md). It draws what the software renderer (D2Uni)
draws, from the same calls, but on the GPU and in RGB.

```sh
./diablo2 -gpu                                   # play with it (or D2_GPU=1 in the environment)
./diablo2 --replay town.d2rt --renderer gpu      # replay a render trace through it
```

The renderer takes the software renderer's row in D2gfx (mode 2) when `-gpu` is given and a GPU
device can be made. Without a device, D2gfx uses D2Uni as before. Taking the software row means the
game prepares the software inputs for it: an 8x8 light grid per floor tile, and the gamma argument
as a light-table index. That is what lets the replay compare it with D2Uni directly.

Win32Posix builds only (Linux, the modern Mac), for now.

## How it draws

Every draw becomes one instance: a screen rectangle, already clipped, plus what fills it. A frame's
instances are drawn in order, in batches that share a blend state. The fragment shader
(`shaders/draw.frag`) works out which texel a pixel shows from the pixel's position, in whole
pixels, so nothing is filtered and a sprite lands where the software blitter puts it.

- **Sprites and tile blocks** are decoded once into an atlas (4096x4096). Each texel holds a palette
  index, a covered flag and a light column. Entries are keyed by a hash of their content, and the
  atlas is emptied when it fills.
- **Palette tables** are rows of a table texture. Rows 0-71 are D2gfx's 72 tables as they are now:
  the sprite blitters read them live. Rows 72-120 are the light levels as D2gfx copied them at the
  last `SetPaletteTable`, because the tile blitters read that copy. Then come the remaps draws pass
  in, by content. The shader applies them in the software order: remap or shift, then the light
  level or gamma table, then the palette.
- **Light** on floors and walls follows D2gfx's tile blitters to the pixel: the flat or four-corner
  choice, the corner averages, and the 32x32x32 line buffer the light ramps are read from. The wall
  blitter's habit of reading the ramp at the run's gap rather than the pixel's column is kept.
- **Blends.** The 256x256 blend tables are not used. Draw modes 0, 1 and 2 are 25%, 50% and 75%
  alpha. Mode 3 is additive, 4 multiplicative, 6 keeps the larger component. Modes 5 and 7 are
  opaque. The translucent tiles and blended shadows use the same three alphas. This is the only
  place the result can differ from D2Uni: the 8-bit tables round each blend to the nearest palette
  colour.
- **Shadows** are drawn as `CELCMP_DrawCelFrameCentered` draws them: every other row, each one
  pixel further left.
- **Lines and outlines** are plotted on the CPU with D2Uni's two line algorithms. Neighbouring
  points are merged into runs.
- **The frame** is an RGBA8 target at the game's resolution. `EndScene2` scales it into the window
  (`Win32Posix_GetViewport`), with nearest-neighbour filtering unless the scale mode is smooth.
  `GetBackBuffer` reads it back, and so do the run script's screenshots.
- **Bink cutscenes** decode into a 640x480 frame that is presented on its own. **Smacker** frames
  and banners are drawn as images, through D2Uni's nearest-colour remap.

## Shaders

`shaders/draw.vert` and `shaders/draw.frag` are GLSL. `shaders/build-shaders.sh` compiles them to
SPIR-V (glslangValidator) and to MSL (spirv-cross), and writes `shaders/generated/*.h`. The headers
are committed, so the build needs neither tool. Run the script after changing a shader:

```sh
sh Redivivus/Render/Gpu/shaders/build-shaders.sh
```

The script also renumbers the MSL buffers, textures and samplers into the slots SDL's Metal back
end expects, because spirv-cross numbers them in order of use.

## Tests

`Redivivus/Render/Trace/test/run-tests.sh` replays the synthetic trace through this renderer and
compares it with D2Uni's golden frames. Every pixel must be within 40 of D2Uni's value. In the
synthetic trace, every pixel outside the alpha-blended draws matches exactly. The largest difference
is 37, from palette rounding in the blends. Linux CI runs this test on Mesa's software Vulkan
(lavapipe) and requires it to pass. On the Mac it only warns, until the Metal path has been checked
on one.

```sh
D2_GPU_TEST=require sh Redivivus/Render/Trace/test/run-tests.sh build-linux/diablo2
```

`D2_GPU_DEBUG=1` turns on the GPU API's validation.

## Not done yet

- **Direct3D 12 on a real Windows machine.** The DXIL shaders are built (`build-shaders.sh` with
  `DXC=`) and `d2.exe` links with them; the window comes from `Redivivus/Render/Host/RenderHostWin32.cpp`.
  CI replays the synthetic trace on a Windows runner, but only as a warning, and no one has played
  on Windows with `-gpu` yet.
- **Untested paths.** The Metal path has never run: the MSL is generated but no Mac has tried it.
  Bink, Smacker and a real game session have not been tried either, because this environment has no
  game data. Only the synthetic trace and a live window under Xvfb have run.
- **Gamma and contrast** are stored but not applied, as in D2Uni.
- **The sharp scale mode** (a whole-multiple prescale, then linear) is drawn nearest-neighbour.
- **Performance** has not been measured. Each sprite draw hashes the sprite's RLE data to find its
  atlas entry.
