# Render traces

Milestone M0 of the rendering plan ([docs/rendering-plan.md](../../../docs/rendering-plan.md)): record
what the game asks the renderer to draw, and draw it again later, without the game or its data,
through any renderer. Every renderer change is checked against frames drawn before it.

The game draws through one table of function pointers, `D2RendererFunctionsStrc`
(`Source/D2gfx/D2gfx.public.h`, 54 slots: scene begin and end, palette, sprites, tiles,
primitives, cutscenes). The recorder sits between D2gfx and the renderer it chose. It writes each
call with the data the call points at, then passes the call on. The replay opens a renderer the way
D2gfx does and makes the same calls again.

## Use

Both are built into the game executable (`diablo2` on Linux, `Diablo II` on the Mac) when
`D2_RENDER_TRACE=1` is defined, which the modern Linux and macOS builds do.

Record while playing:

```sh
D2_RENDER_TRACE=town.d2rt ./diablo2 -w                     # every frame
D2_RENDER_TRACE=fight.d2rt D2_RENDER_TRACE_START=1500 \
D2_RENDER_TRACE_FRAMES=250 ./diablo2 -w                    # frames 1500 to 1749 (one minute is 1500)
```

A trace can start at any frame: it opens with the renderer's state at that moment (the window, the
options, the settings, the palette, the palette tables, the light, the gamma), so it replays on its
own.

Replay, inspect, compare:

```sh
./diablo2 --replay town.d2rt --out frames/                 # each frame as frames/frame_NNNNN.png
./diablo2 --replay town.d2rt --compare golden/             # each frame against golden/frame_NNNNN.png
./diablo2 --replay town.d2rt --compare golden/ --tolerance 4 --max-bad 0.001
./diablo2 --replay town.d2rt --frames 100-120 --out frames/
./diablo2 --replay town.d2rt --renderer gl                 # D2OpenGL instead of the software renderer
./diablo2 --replay town.d2rt --renderer gpu                # the GPU renderer (Redivivus/Render/Gpu)
./diablo2 --replay town.d2rt --live 40                     # in a window, 40 ms a frame
./diablo2 --trace-dump town.d2rt                           # the records by kind (D2_TRACE_DUMP_ALL=1: each)
./diablo2 --synth-trace synth.d2rt                         # the test trace, no game data
```

The replay runs headless unless `--live` is given: SDL's dummy video driver, or its offscreen one
for the GPU renderer. With `--renderer gpu` and no GPU device, the replay stops with status 3
rather than fall back to D2Uni. Frames are read
back through the renderer's own screenshot slot, `GetBackBuffer`, so every renderer is captured the
same way. `--compare` reports, per frame, how many pixels differ by more than `--tolerance` in any
channel. A frame fails when that share is above `--max-bad` (default 0: every pixel within the
tolerance). The exit status is 0 if every frame passes and 2 if any fails.

Traces hold the game's graphics. They are for your own use: do not commit or share traces recorded
from the game's data. The tests below use a synthetic trace.

## Tests

```sh
sh Redivivus/Render/Trace/test/run-tests.sh build-linux/diablo2            # CI: linux.yml, build.yml (macOS)
sh Redivivus/Render/Trace/test/run-tests.sh build-linux/diablo2 --update   # new golden frames
```

`TraceSynth.cpp` writes a six-frame trace that reaches every drawing slot the software renderer
implements:

- isometric floor tiles, flat-lit and corner-lit;
- RLE wall tiles: plain, with sloped light, and translucent;
- a sprite in each of the eight draw modes, with gamma, a remap, a palette shift, a vertical crop,
  a clip rectangle and a shadow;
- the rectangles, the blended rectangles in each mode, the square and the lines.

Partway through, it changes the palette (a call) and the palette tables' contents (no call, as the
game does: the renderer reads the tables through the pointers it was given).

The palette is a colour cube and a grey ramp. The tables are built from it as the game's `.pl2`
files are: each blend or light-level entry is the palette colour nearest to the RGB result. That
makes the GPU renderer's RGB blends comparable with D2Uni's 8-bit ones.

The script checks four things:

1. The replay through D2Uni matches `test/golden/synth` exactly.
2. A trace recorded during that replay draws the same frames. That is the recorder's check: it
   misses nothing the software renderer uses.
3. A trace started at frame 3 replays on its own.
4. A wrong golden frame fails.
5. The GPU renderer draws the same frames, every pixel within 40 (the blends' rounding). With no
   GPU device this is skipped, unless `D2_GPU_TEST=require` (Linux CI). `D2_GPU_TEST=warn`
   (macOS CI) reports a difference without failing.

## Format

The format is little-endian, and the payloads hold no pointers. The authoritative description is
`TraceFormat.h`.

|Part|Content|
|-|-|
|header|`D2RTRACE`, u32 version (1), u32 flags (0)|
|record|u8 op, u32 payload length, payload|
|ops 0x02-0x35|the table's slots, op = slot offset / 4 in the 32-bit layout, with their arguments|
|`Blob` 0x40|u64 hash, u32 kind, bytes: data a call points at, written once and named by its FNV-1a hash|
|`PaletteTables` 0x41|u8 (1: a `SetPaletteTable` call, 0: the contents changed since), 72 blob hashes|
|`Settings` 0x42|the `D2GfxSettingsStrc` the renderer reads (perspective, low quality, gamma, vsync, blended shadows), when it changes|
|`Info` 0x43|the renderer mode and windowed flag the trace was recorded with|

The blobs are:

- **sprite frame:** the frame's header and its RLE rows exactly as the blitter reads them
  (`DC6Block`). The replay rebuilds a one-frame DC6 around it, and the hardware renderers' texture
  record with it.
- **tile:** the tile record's fields and each subtile with its pixel block (isometric or RLE).
- **palette:** the 256 `PALETTEENTRY`s.
- **palette table:** one of the 72, sized by index (`PaletteTableSize`).
- **remap:** 256 bytes passed with a sprite.
- **lights:** the ground tile's 8x8 light grid, the wall's column lights, and `DrawLight`'s light
  map and cells.

Sprite and tile draws also carry the game record's address, which identifies the same sprite
instance from frame to frame. The interpolation work (M4) will use it.

## What a trace depends on

**The renderer family.** The client prepares some inputs for the kind of renderer it runs:

- Floor tiles get an 8x8 grid of light intensities below mode 4 (software, DirectDraw, GDI), and a
  6x6 grid of lit screen-space vertices from mode 4 on (Glide, OpenGL, Direct3D)
  (`Source/D2Client/Draw/dFloor.cpp`).
- A sprite's "gamma" argument is a blend-table index for the software renderers and an RGB light
  for the hardware ones.

A trace therefore replays fully only through its own family; the replay warns when the families
differ.

**What is left out:**

- the cutscenes (Bink and Smacker play the game's files): written as markers, not replayed;
- `DrawString`'s text: the replay has not loaded the game's fonts, so it is skipped unless
  `D2_REPLAY_STRINGS` is set;
- `DebugFillBackBuffer`, which D2Uni halts in;
- the options that pass pointers (0-3, 10);
- the position queries (`AdjustPerspectivePosition`, `PerspectiveScalePosition`), which change
  nothing.

**Windows:** the mingw and Visual Studio builds do not define `D2_RENDER_TRACE` yet. The code is
portable C++ (only `mkdir` is POSIX); turning it on there comes with the GPU renderer (M1).
