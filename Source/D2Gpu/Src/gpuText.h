// D2Gpu's HD text (docs/ios-port-plan.md, step 4.4): D2's text drawn from TrueType or OpenType
// fonts at the window's own resolution, over the scaled frame.
//
// D2Win draws text a character at a time, each a frame of the font's DC6, and names the character
// before each draw (Source/D2gfx/D2GfxTextGlyphStrc.h). With D2_GPU_DRAW=on and a font set for the
// slot (Win32Posix_TextFont), D2Uni's recorder (uniGpu.cpp) turns such a draw into a GpuTextGlyph
// instead of a sprite: the DC6 glyph is not drawn into the frame. D2's own layout stays (where each
// character starts, its width, wrapping, centring): only the letter's picture changes. Each glyph
// is placed in D2's cell: the font is scaled so its "H" is as tall as the DC6 font's, on the DC6
// font's baseline, centred in D2's advance.
//
// The presenter draws the frame's glyphs after the frame, from an atlas rasterised at the window's
// scale (stb_truetype), in the palette colour the glyph's palette shift gives the font's main
// colour. A glyph is hidden where a command recorded after it drew (composite.comp's writer
// buffer), so a cursor or a panel drawn over text still covers it.
//
// Win32Posix build only.
#pragma once
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdint.h>

// One glyph, in the frame's pixels.
struct GpuTextGlyph {
    uint32_t nSeq;         // the frame's commands recorded before it
    uint16_t wChar;
    uint8_t nFontSlot;     // D2Win's font slot (Win32Posix_TextFont)
    uint8_t nColor;        // palette index
    float fAlpha;          // 1, or 0.25, 0.5, 0.75 for D2's transparent modes
    float fCellX;          // where D2's glyph starts
    float fAdvance;        // D2's width for it
    float fBaseline;       // the y of the line the letters stand on (the bottom edge of "H")
    float fCapHeight;      // the height of the DC6 font's "H"
    int32_t nClipX0, nClipY0, nClipX1, nClipY1;  // inside the frame, the ends exclusive
};

// Whether a font draws this slot, and whether it has the character.
bool GpuTextHasGlyph(int nFontSlot, uint16_t wChar);
// The frame's glyphs (copied), with the frame the compositor made.
void GpuTextSetFrame(const GpuTextGlyph * pGlyphs, int nGlyphs);
// Forgets the fonts, so the settings are read again (tests).
void GpuTextReset();

// The presenter's side (gpuPresent.cpp): made and dropped with its device; each composited frame,
// GpuTextPrepare during its copy pass (new glyphs into the atlas, the frame's quads up), then
// GpuTextRender over the target once the frame is in it. rcView is where the frame is in the
// target, which is nTargetW x nTargetH. GpuTextPrepare returns whether there is text to render.
bool GpuTextCreate(SDL_GPUDevice * pDevice, SDL_GPUTextureFormat nTargetFormat);
void GpuTextDestroy();
bool GpuTextPrepare(SDL_GPUCopyPass * pCopy, const SDL_Rect & rcView, int nFrameW, int nFrameH, Uint32 nTargetW,
                    Uint32 nTargetH);
void GpuTextRender(SDL_GPUCommandBuffer * pCommands, SDL_GPUTexture * pTarget, SDL_GPUTexture * pPalette);

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
