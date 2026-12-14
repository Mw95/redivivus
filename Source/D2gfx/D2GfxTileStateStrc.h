// What D2gfx's software tile renderer (D2GFXTiles.cpp) draws with, for a renderer that records
// tiles instead of drawing them (D2Uni with D2Gpu's compositor, docs/ios-port-plan.md stage 4.1b).
// Redivivus: not in the original helper table (D2GfxHelperStrc::nfpGetTileState).
#pragma once

#include <cstdint>

#ifndef D2_DEFINED_D2GfxTileStateStrc
#define D2_DEFINED_D2GfxTileStateStrc
struct D2GfxTileStateStrc {
    // The rectangle a tile's pixels are clipped to (end exclusive): the view without the control
    // panel, and without the half an open side panel covers.
    int nClipLeft;
    int nClipTop;
    int nClipRight;
    int nClipBottom;
    int bPerspective;              // the perspective renderer's flat-lit path (never on here)
    int bLowQuality;               // D2GfxSettingsStrc::bLowQuality: no light gradients
    const uint8_t * pLightTables;  // [49][256]: a pixel through light level n (copied at SetPaletteTable)
    const uint8_t * pLineBuffer;   // [32][32][32]: from level i to level j across a 32-pixel row
    uint8_t * const * ppBlendTables;  // [3] 256x256, for alpha 0xC0, 0x80, 0x40
    const int * pGroundRowOffsets;    // [15] the isometric block's rows: x offset,
    const int * pGroundRowWidths;     //      width,
    const int * pGroundRowSources;    //      and first byte in the block
};
#endif
