// Render traces: record the renderer table's calls to a file, replay them through any renderer.
// Redivivus/Render/Trace/README.md.
#pragma once

#include "Source/D2gfx/D2gfx.public.h"

struct D2GfxSettingsStrc;

namespace Redivivus::Render::Trace {

// D2GFX_Initialize hands the chosen renderer's table here. With D2_RENDER_TRACE set in the
// environment (or during a replay) it returns a table that records each call and passes it on;
// otherwise the table itself.
D2RendererFunctionsStrc * WrapRenderer(D2RendererFunctionsStrc * pInner, int nRendererMode, BOOL bWindowed);

// The recording table WrapRenderer returned (null when it returned the renderer's own).
D2RendererFunctionsStrc * GetWrappedRenderer();

// The settings record InitPerspective was given (null before it is called).
D2GfxSettingsStrc * GetRendererSettings();

// The trace tools, run from the game's entry before anything else: --replay, --synth-trace,
// --trace-dump. Returns -1 when argv names none of them, otherwise the exit status.
int ToolMain(int argc, char ** argv);

} // namespace Redivivus::Render::Trace
