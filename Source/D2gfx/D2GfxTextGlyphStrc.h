// D2GfxTextGlyphStrc.h - the text glyph D2Win is about to draw (Redivivus, not in the original).
//
// D2Win's text loops draw each character as a frame of the font's DC6 through D2gfx's image calls.
// Just before each such draw, D2Win names the character here (D2gfx::SetTextGlyph), and a renderer
// that draws text itself, at the window's resolution from a TrueType font (D2Uni with D2Gpu,
// docs/ios-port-plan.md step 4.4), reads it through D2GfxHelperStrc::nfpGetTextGlyph. It applies to
// a draw only when the draw's DC6 and frame are the ones named here.
#pragma once

#include <stdint.h>

struct D2GfxTextGlyphStrc {
    void * pDC6;           // the font's image, as the draw's D2GfxDataStrc::pDC6
    int32_t nFrame;        // the glyph's frame in it
    int32_t nRefFrame;     // the frame of the font's "H" (its baseline and cap height), or -1
    uint16_t wChar;        // the character the text holds there
    uint8_t nAdvance;      // D2's width for it: where the next character starts
    uint8_t nFontSlot;     // D2Win's font (0 Font8 ... 13 FontInGameChat)
    uint8_t nLineHeight;   // the font table's line height
    uint8_t anUnused[3];
};
