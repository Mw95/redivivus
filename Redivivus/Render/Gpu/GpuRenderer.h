// GpuRenderer.h - the GPU renderer (rendering plan M1, docs/rendering-plan.md): a D2gfx video
// driver on SDL3's GPU API (Vulkan, Metal; Direct3D 12 once its shaders are built). It takes the
// software renderer's row (mode 2) when the player asks for it, so the game prepares the same
// inputs for it as for D2Uni (the 8x8 floor light grid, the gamma byte as a table index), and
// draws them as D2gfx's software blitters do, in RGB.
//
// Win32Posix builds (D2_BACKEND_POSIX) only, for now.
#pragma once

#if !defined(_WIN32) && D2_BACKEND_POSIX

struct D2RendererFunctionsStrc;

namespace Redivivus::Render::Gpu {

// "-gpu" on the command line, or D2_GPU=1 in the environment (D2_GPU=0 turns it off).
bool IsRequested();

// A GPU device can be made (made once, then kept for the renderer).
bool IsAvailable();

// The renderer's table, in the D2gfx order.
D2RendererFunctionsStrc * FunctionTable();

} // namespace Redivivus::Render::Gpu

#endif
