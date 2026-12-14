// The text glyph D2Win is about to draw, for a renderer that draws text itself
// (D2GfxTextGlyphStrc.h). Redivivus.
#include "Source/D2gfx/D2gfx.public.h"
#include "Source/D2gfx/D2GfxTextGlyphStrc.h"

namespace {
D2GfxTextGlyphStrc s_tGlyph = {};
bool s_bGlyph = false;
}  // namespace

namespace D2gfx {

void __fastcall SetTextGlyph(const D2GfxTextGlyphStrc * pGlyph) {
    s_bGlyph = pGlyph != nullptr;
    if (pGlyph) {
        s_tGlyph = *pGlyph;
    }
}

BOOL __fastcall GetTextGlyph(D2GfxTextGlyphStrc * pGlyph) {
    if (!s_bGlyph) {
        return 0;
    }
    *pGlyph = s_tGlyph;
    return 1;
}

}  // namespace D2gfx
