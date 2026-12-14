// D2Uni's draws recorded for D2Gpu's compositor (Source/D2Gpu/Src/gpuComposite.h,
// docs/ios-port-plan.md stage 4.1b).
//
// D2_GPU_DRAW picks what happens to a frame (SDL back end, 8 bits, with a GPU device):
//   off (the default)  the software renderer draws, as before;
//   shadow             both: the software frame is presented, and the GPU's, made from the same
//                      starting frame, is read back and compared with it pixel for pixel; the
//                      differences are logged and counted (UniGpuShadowStats);
//   on                 only the GPU draws, and its frame is presented.
//
// The recorder repeats the software blitters' own clipping (D2CMP CelCmp DrawCelFrame,
// DrawCelFrameFromGfxData, DrawCelFrameCentered; D2gfx's tile blitters in D2GFXTiles.cpp, whose
// state D2gfx hands over through D2GfxHelperStrc::nfpGetTileState), so a command touches exactly
// the pixels the blitter would, and composite.comp applies the same tables in the same order.
// Without that state (another D2gfx), a frame with tiles is left out of the comparison.
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include "Source/D2Uni/Src/uniInternal.h"

#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <unordered_map>
#include <vector>

#include "Source/D2Gpu/Src/gpuComposite.h"
#include "Source/D2Gpu/Src/gpuHd.h"
#include "Source/D2Gpu/Src/gpuText.h"
#include "Source/D2gfx/D2GfxTextGlyphStrc.h"
#include "Source/D2Win/DC6Block.h"
#include "Source/D2Client/Game/Draw.h"
#include "Source/D2gfx/D2GfxTileStateStrc.h"

namespace {

// The palette tables' sizes, by slot (D2Win LoadPalettes): the three blend planes and the three
// tables the transparent modes 3, 4 and 6 use are 256x256, the rest 256 entries.
uint32_t TableSize(int nSlot) {
    return (nSlot <= 2 || (nSlot >= 0x41 && nSlot <= 0x43)) ? 0x10000u : 0x100u;
}

constexpr uint32_t kSourceBudget = 24u << 20;  // pixels kept on the GPU before the cache starts over

struct Recorder {
    int nMode = -1;  // 0 off, 1 shadow, 2 on; -1 not read yet
    std::vector<GpuCommand> aCommands;
    std::vector<uint8_t> aSeed;  // shadow: the software frame as this one began
    bool bSeeded = false;
    bool bUnsupported = false;   // something the recorder does not do yet was drawn
    const char * szUnsupported = nullptr;

    // The palette tables as last uploaded: their pointers, their offsets in the block, its hash.
    BYTE * apTables[72] = {};
    uint32_t anTableOffset[72] = {};
    uint64_t nTablesHash = 0;
    std::vector<uint8_t> aTableBlock;
    std::unordered_map<const void *, uint32_t> tInline;  // this frame's other tables

    std::vector<uint16_t> aDecode;

    // D2gfx's tile state (D2GfxHelperStrc::nfpGetTileState), this frame's; and where its light
    // tables and line buffer are in the tables' block.
    D2GfxTileStateStrc tTiles = {};
    bool bTiles = false;
    uint32_t nLightTables = kGpuNone, nLineBuffer = kGpuNone;

    // HD text (gpuText.h): this frame's glyphs, and each font's measurements from its "H".
    struct TextFont {
        bool bOk = false;
        int nBaseline = 0;   // the bottom edge of "H", from the draw's y
        int nCapHeight = 0;
        uint8_t nMain = 0;   // the font's most used colour index
    };
    std::vector<GpuTextGlyph> aText;
    std::vector<GpuHdSprite> aHd;
    std::unordered_map<uint64_t, TextFont> tTextFonts;
    std::vector<uint16_t> aTextDecode;

    // Shadow mode's counts.
    UniGpuShadowStats tStats;
    int nLogged = 0;
};

Recorder r;

// Sources are found again by their contents, hashed on every draw, so the hash is the cost of a
// cache hit: four independent lanes of 8 bytes (xxHash64's round), about three times the speed of
// one multiply chain, then the tail and a final mix.
inline uint64_t Rotl(uint64_t x, int r) {
    return (x << r) | (x >> (64 - r));
}

inline uint64_t HashRound(uint64_t a, uint64_t w) {
    return Rotl(a + w * 0xC2B2AE3D27D4EB4Full, 31) * 0x9E3779B185EBCA87ull;
}

uint64_t Hash(const void * p, size_t n, uint64_t h = 1469598103934665603ull) {
    const uint8_t * b = (const uint8_t *)p;
    size_t i = 0;
    if (n >= 32) {
        uint64_t a0 = h + 0x9E3779B185EBCA87ull + 0xC2B2AE3D27D4EB4Full, a1 = h + 0xC2B2AE3D27D4EB4Full, a2 = h,
                 a3 = h - 0x9E3779B185EBCA87ull;
        for (; i + 32 <= n; i += 32) {
            uint64_t w[4];
            memcpy(w, b + i, 32);
            a0 = HashRound(a0, w[0]);
            a1 = HashRound(a1, w[1]);
            a2 = HashRound(a2, w[2]);
            a3 = HashRound(a3, w[3]);
        }
        h = Rotl(a0, 1) + Rotl(a1, 7) + Rotl(a2, 12) + Rotl(a3, 18);
    }
    h += n;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, b + i, 8);
        h = Rotl(h ^ HashRound(0, w), 27) * 0x9E3779B185EBCA87ull + 0x85EBCA77C2B2AE63ull;
    }
    for (; i < n; i++) {
        h = Rotl(h ^ (b[i] * 0x27D4EB2F165667C5ull), 11) * 0x9E3779B185EBCA87ull;
    }
    h ^= h >> 33;
    h *= 0xC2B2AE3D27D4EB4Full;
    h ^= h >> 29;
    h *= 0x165667B19E3779F9ull;
    return h ^ (h >> 32);
}

int Mode() {
    if (r.nMode < 0) {
        const char * sz = getenv("D2_GPU_DRAW");
        r.nMode = !sz ? 0 : strcmp(sz, "shadow") == 0 ? 1 : strcmp(sz, "on") == 0 ? 2 : 0;
        if (r.nMode) {
            LogPrintf("D2_GPU_DRAW=%s: the GPU compositor %s.", sz,
                      r.nMode == 1 ? "draws beside the software renderer, compared" : "draws");
        }
    }
    return r.nMode;
}

// The tables' block, built again (and uploaded) when a pointer or a byte changed: D2 rewrites
// them in place when the act changes.
constexpr uint32_t kLightTablesSize = 49 * 256, kLineBufferSize = 32 * 32 * 32;

void SyncTables() {
    r.bTiles = gpUniHelpers && gpUniHelpers->nfpGetTileState;
    if (r.bTiles) {
        gpUniHelpers->nfpGetTileState(&r.tTiles);
    }
    uint64_t h = Hash(gapUniPaletteTables, sizeof(gapUniPaletteTables));
    for (int i = 0; i < 72; i++) {
        if (gapUniPaletteTables[i]) {
            h = Hash(gapUniPaletteTables[i], TableSize(i), h);
        }
    }
    if (r.bTiles) {
        h = Hash(r.tTiles.pLightTables, kLightTablesSize, h);
        h = Hash(r.tTiles.pLineBuffer, kLineBufferSize, h);
    }
    if (h == r.nTablesHash && !r.aTableBlock.empty()) {
        return;
    }
    r.nTablesHash = h;
    r.aTableBlock.clear();
    for (int i = 0; i < 72; i++) {
        r.apTables[i] = gapUniPaletteTables[i];
        r.anTableOffset[i] = kGpuNone;
        if (gapUniPaletteTables[i]) {
            r.anTableOffset[i] = (uint32_t)r.aTableBlock.size();
            r.aTableBlock.insert(r.aTableBlock.end(), gapUniPaletteTables[i], gapUniPaletteTables[i] + TableSize(i));
        }
    }
    r.nLightTables = r.nLineBuffer = kGpuNone;
    if (r.bTiles) {
        r.nLightTables = (uint32_t)r.aTableBlock.size();
        r.aTableBlock.insert(r.aTableBlock.end(), r.tTiles.pLightTables, r.tTiles.pLightTables + kLightTablesSize);
        r.nLineBuffer = (uint32_t)r.aTableBlock.size();
        r.aTableBlock.insert(r.aTableBlock.end(), r.tTiles.pLineBuffer, r.tTiles.pLineBuffer + kLineBufferSize);
    }
    GpuTablesSet(r.aTableBlock.data(), (uint32_t)r.aTableBlock.size());
}

// A table's offset: one of the 72 by its pointer, else copied in for this frame (nSize bytes).
uint32_t TableOffset(const BYTE * p, uint32_t nSize) {
    if (!p) {
        return kGpuNone;
    }
    for (int i = 0; i < 72; i++) {
        if (r.apTables[i] == p && TableSize(i) >= nSize) {
            return r.anTableOffset[i];
        }
    }
    auto it = r.tInline.find(p);
    if (it != r.tInline.end()) {
        return it->second;
    }
    uint32_t nOffset = GpuTablesInline(p, nSize);
    r.tInline[p] = nOffset;
    return nOffset;
}

// The cel's pixels on the GPU: decoded once (row by row as stored, index | 0x100 where drawn),
// found again by the hash of its header and data.
// A cel's pixels, row by row as stored (bottom up unless flipped), index | 0x100 where drawn.
void DecodeCel(const DC6Block * pCel, std::vector<uint16_t> & aOut) {
    const int nWidth = pCel->nWidth, nHeight = pCel->nHeight;
    aOut.assign((size_t)(nWidth > 0 ? nWidth : 0) * (size_t)(nHeight > 0 ? nHeight : 0), 0);
    const uint8_t * p = (const uint8_t *)pCel->data;
    const uint8_t * pEnd = pCel->nLength > 0 ? p + pCel->nLength : nullptr;
    int nRow = 0, nX = 0;
    while (nRow < nHeight && (!pEnd || p < pEnd)) {
        int8_t nToken = (int8_t)*p++;
        if (nToken < 0) {
            int nSkip = nToken & 0x7F;
            if (!nSkip) {
                nRow++;
                nX = 0;
            } else {
                nX += nSkip;
            }
            continue;
        }
        for (int i = 0; i < nToken; i++, nX++) {
            if (nX >= 0 && nX < nWidth) {
                aOut[(size_t)nRow * nWidth + nX] = (uint16_t)(0x100 | p[i]);
            }
        }
        p += nToken;
    }
}

// A cel's key: the hash of its header and data (the source cache's, and an HD picture's name).
uint64_t CelKey(const DC6Block * pCel) {
    uint64_t nKey = Hash(pCel, offsetof(DC6Block, nAllocSize));
    return Hash(pCel->data, (size_t)(pCel->nLength > 0 ? pCel->nLength : 0), nKey);
}

// D2_HD_DUMP: the cel as a picture, rows top down, the first time it is drawn.
void DumpCel(const DC6Block * pCel, uint64_t nKey) {
    if (!GpuHdShouldDump(nKey) || pCel->nWidth <= 0 || pCel->nHeight <= 0) {
        return;
    }
    DecodeCel(pCel, r.aDecode);
    const size_t nWidth = (size_t)pCel->nWidth, nHeight = (size_t)pCel->nHeight;
    if (!(pCel->nFlip & 1)) {
        for (size_t y = 0; y < nHeight / 2; y++) {
            std::swap_ranges(r.aDecode.begin() + (ptrdiff_t)(y * nWidth), r.aDecode.begin() + (ptrdiff_t)((y + 1) * nWidth),
                             r.aDecode.begin() + (ptrdiff_t)((nHeight - 1 - y) * nWidth));
        }
    }
    GpuHdDump(nKey, r.aDecode.data(), pCel->nWidth, pCel->nHeight, UniSdlPalette());
}

uint32_t CelSource(DC6Block * pCel, uint64_t nKey) {
    uint32_t nSource = GpuSourceFind(nKey);
    if (nSource != kGpuNone) {
        return nSource;
    }
    DecodeCel(pCel, r.aDecode);
    return GpuSourceAdd(nKey, r.aDecode.data(), (uint32_t)r.aDecode.size());
}

// The colour a light table gives on average, per channel, as a tint (0x00BBGGRR): each palette
// colour's channel through the table against the colour's own.
uint32_t LightTint(const BYTE * pLight) {
    if (!pLight) {
        return 0x00FFFFFFu;
    }
    const uint32_t * pPalette = UniSdlPalette();
    uint32_t anLit[3] = {}, anBase[3] = {};
    for (int i = 1; i < 256; i++) {
        for (int c = 0; c < 3; c++) {
            anBase[c] += (pPalette[i] >> (16 - 8 * c)) & 0xFF;
            anLit[c] += (pPalette[pLight[i]] >> (16 - 8 * c)) & 0xFF;
        }
    }
    uint32_t nTint = 0;
    for (int c = 0; c < 3; c++) {
        uint32_t n = anBase[c] ? (anLit[c] * 255u + anBase[c] / 2) / anBase[c] : 255u;
        nTint |= (n > 255u ? 255u : n) << (8 * c);
    }
    return nTint;
}

// The alpha of D2's 25, 50 and 75% tables (1 for none); 0 for any other blend.
float BlendAlpha(const BYTE * pBlend) {
    return !pBlend                              ? 1.0f
           : pBlend == gapUniPaletteTables[2] ? 0.25f
           : pBlend == gapUniPaletteTables[1] ? 0.5f
           : pBlend == gapUniPaletteTables[0] ? 0.75f
                                              : 0.0f;
}

// "on": a cel the HD pack has, as a picture over the frame instead of a sprite command. nX and nTop
// are its top left; the clip is in the frame's pixels.
bool RecordHd(const DC6Block * pCel, uint64_t nKey, int nX, int nTop, int nClipX0, int nClipX1, int nClipY0,
              int nClipY1, const BYTE * pLight, const BYTE * pBlend, const BYTE * pShift) {
    if (r.nMode != 2 || pShift || !GpuHdHas(nKey)) {
        return false;
    }
    const float fAlpha = BlendAlpha(pBlend);
    if (fAlpha == 0.0f) {
        return false;
    }
    GpuHdSprite s;
    memset(&s, 0, sizeof(s));
    s.nKey = nKey;
    s.nSeq = (uint32_t)r.aCommands.size();
    s.nTint = LightTint(pLight);
    s.fAlpha = fAlpha;
    s.nX = nX;
    s.nY = nTop;
    s.nW = pCel->nWidth;
    s.nH = pCel->nHeight;
    s.nClipX0 = nClipX0 > nX ? nClipX0 : nX;
    s.nClipX1 = nClipX1 < nX + s.nW ? nClipX1 : nX + s.nW;
    s.nClipY0 = nClipY0 > nTop ? nClipY0 : nTop;
    s.nClipY1 = nClipY1 < nTop + s.nH ? nClipY1 : nTop + s.nH;
    s.nClipX0 = s.nClipX0 > 0 ? s.nClipX0 : 0;
    s.nClipY0 = s.nClipY0 > 0 ? s.nClipY0 : 0;
    s.nClipX1 = s.nClipX1 < gnUniBackBufferWidth ? s.nClipX1 : gnUniBackBufferWidth;
    s.nClipY1 = s.nClipY1 < gnUniBackBufferHeight ? s.nClipY1 : gnUniBackBufferHeight;
    if (s.nClipX0 < s.nClipX1 && s.nClipY0 < s.nClipY1) {
        r.aHd.push_back(s);
    }
    return true;
}

// A font's measurements, from its "H" (the frame D2Win names in its hint): where the letters stand
// and how tall they are, and the colour most of its pixels have (the one a palette shift colours).
const Recorder::TextFont & TextFontFor(const D2GfxDataStrc * pData, const D2GfxTextGlyphStrc & tHint) {
    const uint64_t nKey = (uint64_t)(uintptr_t)pData->pDC6 ^ ((uint64_t)(uint32_t)tHint.nRefFrame << 40) ^
                          ((uint64_t)tHint.nFontSlot << 56);
    auto it = r.tTextFonts.find(nKey);
    if (it != r.tTextFonts.end()) {
        return it->second;
    }
    Recorder::TextFont & f = r.tTextFonts[nKey];
    if (tHint.nRefFrame < 0) {
        return f;
    }
    D2GfxDataStrc tRef;
    memset(&tRef, 0, sizeof(tRef));
    tRef.pDC6 = pData->pDC6;
    tRef.nFrameNumber = tHint.nRefFrame;
    DC6Block * pCel = D2CMP::SRC::CelCmp::GetDC6BlockFromGfxData(&tRef);
    if (!pCel || pCel->nWidth <= 0 || pCel->nHeight <= 0) {
        return f;
    }
    DecodeCel(pCel, r.aTextDecode);
    int nLow = -1, nHigh = -1;
    uint32_t anCount[256] = {};
    for (int nRow = 0; nRow < pCel->nHeight; nRow++) {
        for (int x = 0; x < pCel->nWidth; x++) {
            uint16_t nPixel = r.aTextDecode[(size_t)nRow * pCel->nWidth + x];
            if (nPixel & 0x100) {
                nLow = nLow < 0 ? nRow : nLow;
                nHigh = nRow;
                anCount[nPixel & 0xFF]++;
            }
        }
    }
    if (nLow < 0) {
        return f;
    }
    // Stored rows go up from the draw's y (down when flipped).
    f.nBaseline = (pCel->nFlip & 1) ? pCel->nOffsetY + nHigh + 1 : pCel->nOffsetY - nLow + 1;
    f.nCapHeight = nHigh - nLow + 1;
    int nMain = 0;
    for (int i = 1; i < 256; i++) {
        nMain = anCount[i] > anCount[nMain] ? i : nMain;
    }
    f.nMain = (uint8_t)nMain;
    f.bOk = true;
    return f;
}

// A glyph of D2Win's text drawn from a TrueType font instead (gpuText.h): when only the GPU draws,
// D2Win named this draw's character, the font has it, and the draw is plain or one of the three
// transparent modes, without a light. Returns whether it was taken; the rows nY0 to nY1 (end
// exclusive) are the ones the cel may show.
bool RecordText(const D2GfxDataStrc * pData, int nAnchorX, int nAnchorY, int nClipLeft, int nClipRight, int nY0,
                int nY1, const BYTE * pLight, const BYTE * pBlend, const BYTE * pShift) {
    if (r.nMode != 2 || pLight || !gpUniHelpers || !gpUniHelpers->nfpGetTextGlyph) {
        return false;
    }
    D2GfxTextGlyphStrc tHint;
    if (!gpUniHelpers->nfpGetTextGlyph(&tHint) || tHint.pDC6 != (void *)pData->pDC6 ||
        tHint.nFrame != pData->nFrameNumber) {
        return false;
    }
    const float fAlpha = BlendAlpha(pBlend);
    if (fAlpha == 0.0f) {
        return false;
    }
    if (!GpuTextHasGlyph(tHint.nFontSlot, tHint.wChar)) {
        return false;
    }
    const Recorder::TextFont & f = TextFontFor(pData, tHint);
    if (!f.bOk) {
        return false;
    }
    GpuTextGlyph t;
    memset(&t, 0, sizeof(t));
    t.nSeq = (uint32_t)r.aCommands.size();
    t.wChar = tHint.wChar;
    t.nFontSlot = tHint.nFontSlot;
    t.nColor = pShift ? pShift[f.nMain] : f.nMain;
    t.fAlpha = fAlpha;
    t.fCellX = (float)nAnchorX;
    t.fAdvance = (float)tHint.nAdvance;
    t.fBaseline = (float)(nAnchorY + f.nBaseline);
    t.fCapHeight = (float)f.nCapHeight;
    t.nClipX0 = (nClipLeft || nClipRight) && nClipLeft > 0 ? nClipLeft : 0;
    t.nClipX1 = (nClipLeft || nClipRight) && nClipRight < gnUniBackBufferWidth ? nClipRight : gnUniBackBufferWidth;
    t.nClipY0 = nY0 > 0 ? nY0 : 0;
    t.nClipY1 = nY1 < gnUniBackBufferHeight ? nY1 : gnUniBackBufferHeight;
    if (t.nClipX0 < t.nClipX1 && t.nClipY0 < t.nClipY1) {
        r.aText.push_back(t);
    }
    return true;
}

// The rows' and columns' rectangle of a sprite command, inside the frame and the clip.
bool Bound(GpuCommand & c, int nDrawX, int nWidth, int nClipLeft, int nClipRight) {
    c.nX0 = nDrawX;
    c.nX1 = nDrawX + nWidth;
    if (nClipLeft || nClipRight) {
        c.nX0 = c.nX0 > nClipLeft ? c.nX0 : nClipLeft;
        c.nX1 = c.nX1 < nClipRight ? c.nX1 : nClipRight;
    }
    if (c.nDirY < 0) {
        c.nY0 = c.nStartY - c.nRows + 1;
        c.nY1 = c.nStartY + 1;
    } else {
        c.nY0 = c.nStartY;
        c.nY1 = c.nStartY + c.nRows;
    }
    c.nX0 = c.nX0 > 0 ? c.nX0 : 0;
    c.nY0 = c.nY0 > 0 ? c.nY0 : 0;
    c.nX1 = c.nX1 < gnUniBackBufferWidth ? c.nX1 : gnUniBackBufferWidth;
    c.nY1 = c.nY1 < gnUniBackBufferHeight ? c.nY1 : gnUniBackBufferHeight;
    return c.nX0 < c.nX1 && c.nY0 < c.nY1;
}

void Push(const GpuCommand & c) {
    r.aCommands.push_back(c);
}

}  // namespace

// The tests switch between "shadow" and "on" in one run; between frames only.
void UniGpuSetMode(int nMode) {
    r.nMode = nMode;
    r.aCommands.clear();
    r.aText.clear();
    r.aHd.clear();
    r.bSeeded = false;
    r.bUnsupported = false;
}

bool UniGpuRecording() {
    return gnUniBackBufferDepth == 8 && Mode() != 0 && GpuCompositeAvailable();
}

bool UniGpuOnly() {
    return UniGpuRecording() && r.nMode == 2;
}

void UniGpuUnsupported(const char * szWhat) {
    if (UniGpuRecording() && !r.bUnsupported) {
        r.bUnsupported = true;
        r.szUnsupported = szWhat;
    }
}

// "on": the software back buffer holds no draws, so whoever reads it gets the GPU's last frame.
void UniGpuSyncBackBuffer() {
    if (UniGpuOnly() && gpUniBackBuffer) {
        GpuCompositeRead(gpUniBackBuffer);
    }
}

const UniGpuShadowStats * UniGpuShadow() {
    return &r.tStats;
}

void UniGpuBeginFrame() {
    if (!UniGpuRecording()) {
        return;
    }
    if (r.nMode == 1 && !r.bSeeded && gpUniBackBuffer) {
        r.aSeed.assign(gpUniBackBuffer, gpUniBackBuffer + (size_t)gnUniBackBufferWidth * gnUniBackBufferHeight);
        r.bSeeded = true;
    }
}

// The frame's commands run on the GPU. Returns true when the GPU's frame is the one to present.
bool UniGpuEndFrame() {
    if (!UniGpuRecording()) {
        r.aCommands.clear();
        r.aText.clear();
        r.aHd.clear();
        return false;
    }
    const int nWidth = gnUniBackBufferWidth, nHeight = gnUniBackBufferHeight;
    const uint8_t * pSeed = nullptr;
    if (r.nMode == 1) {
        if (!r.bSeeded) {
            // Drawn outside StartDraw, so the frame it started from was never kept: the GPU starts
            // from the finished software frame and the frame is left out of the comparison.
            r.aSeed.assign(gpUniBackBuffer, gpUniBackBuffer + (size_t)nWidth * nHeight);
            r.bUnsupported = true;
            r.szUnsupported = "no StartDraw";
        }
        pSeed = r.aSeed.data();
    }
    bool bOk = GpuCompositeFrame(nWidth, nHeight, r.aCommands.data(), (int)r.aCommands.size(), pSeed);
    if (bOk && r.nMode == 1) {
        r.tStats.nFrames++;
        if (r.bUnsupported) {
            r.tStats.nSkipped++;
        } else {
            static std::vector<uint8_t> s_aGpu;
            s_aGpu.resize((size_t)nWidth * nHeight);
            if (GpuCompositeRead(s_aGpu.data())) {
                int nDiffer = 0, nFirst = -1;
                for (size_t i = 0; i < s_aGpu.size(); i++) {
                    if (s_aGpu[i] != gpUniBackBuffer[i]) {
                        if (nFirst < 0) {
                            nFirst = (int)i;
                        }
                        nDiffer++;
                    }
                }
                r.tStats.nCompared++;
                r.tStats.nLastDiffering = nDiffer;
                if (nDiffer) {
                    r.tStats.nDiffering++;
                    if (r.nLogged < 20) {
                        r.nLogged++;
                        LogPrintf("GPU frame %d: %d of %d pixels differ, the first at %d,%d (GPU %u, software %u),"
                                  " %d commands.",
                                  r.tStats.nFrames, nDiffer, nWidth * nHeight, nFirst % nWidth, nFirst / nWidth,
                                  s_aGpu[(size_t)nFirst], gpUniBackBuffer[(size_t)nFirst], (int)r.aCommands.size());
                    }
                }
            }
        }
    }
    r.tStats.nLastCommands = (int)r.aCommands.size();
    if (r.nMode == 2) {
        GpuTextSetFrame(r.aText.data(), bOk ? (int)r.aText.size() : 0);
        GpuHdSetFrame(r.aHd.data(), bOk ? (int)r.aHd.size() : 0);
    }
    r.aText.clear();
    r.aHd.clear();
    r.aCommands.clear();
    r.tInline.clear();
    r.bSeeded = false;
    r.bUnsupported = false;
    // Between frames: start the source cache over when it has grown past its budget.
    if (GpuSourcePixels() > kSourceBudget) {
        GpuSourceReset();
    }
    return bOk && r.nMode == 2;
}

// Once per frame, before the first recorded draw needs them.
static void UniGpuPrepare() {
    if (r.aCommands.empty()) {
        SyncTables();
    }
}

void UniGpuRecordFill(int nX0, int nY0, int nX1, int nY1, BYTE nColor, int nKind, const BYTE * pTable) {
    if (nX0 >= nX1 || nY0 >= nY1) {
        return;
    }
    UniGpuPrepare();
    GpuCommand c;
    memset(&c, 0, sizeof(c));
    c.nKind = (uint32_t)nKind;
    c.nX0 = nX0, c.nY0 = nY0, c.nX1 = nX1, c.nY1 = nY1;
    c.nColor = nColor;
    c.nShift = c.nLight = kGpuNone;
    c.nBlend = nKind == kGpuFill ? kGpuNone : TableOffset(pTable, nKind == kGpuRemap ? 0x100u : 0x10000u);
    Push(c);
}

void UniGpuRecordPlot(int nX, int nY, BYTE nColor) {
    if (!r.aCommands.empty()) {
        GpuCommand & c = r.aCommands.back();
        if (c.nKind == kGpuFill && c.nColor == nColor && c.nY0 == nY && c.nY1 == nY + 1) {
            if (nX == c.nX1) {
                c.nX1++;
                return;
            }
            if (nX == c.nX0 - 1) {
                c.nX0--;
                return;
            }
            if (nX >= c.nX0 && nX < c.nX1) {
                return;
            }
        }
    }
    UniGpuRecordFill(nX, nY, nX + 1, nY + 1, nColor, kGpuFill, nullptr);
}

// CelCmp::DrawCelFrame's clipping: the cel's rows up from its anchor (down when flipped).
void UniGpuRecordCel(D2GfxDataStrc * pData, int nDrawX, int nDrawY, int nClipLeft, int nClipRight, const BYTE * pLight,
                     const BYTE * pBlend, const BYTE * pShift) {
    DC6Block * pCel = (DC6Block *)pData->pDC6Block;
    if (!pCel) {
        return;
    }
    if (RecordText(pData, nDrawX, nDrawY, nClipLeft, nClipRight, 0, gnUniBackBufferHeight, pLight, pBlend, pShift)) {
        return;
    }
    nDrawY += pCel->nOffsetY;
    nDrawX += pCel->nOffsetX;
    int nRows = pCel->nHeight, nSkipped = 0;
    const int nDstHeight = gnUniBackBufferHeight;
    if (nDrawY - nRows < 0) {
        nRows = nDrawY + 1;
    }
    if (nRows <= 0) {
        return;
    }
    if (nDrawY >= nDstHeight) {
        nSkipped = nDrawY - nDstHeight + 1;
        nRows -= nSkipped;
        if (nRows <= 0) {
            return;
        }
        nDrawY = nDstHeight - 1;
    }
    if (!nClipLeft && !nClipRight && (nDrawX < 0 || nDrawY < 0)) {
        return;
    }
    UniGpuPrepare();
    GpuCommand c;
    memset(&c, 0, sizeof(c));
    c.nKind = kGpuSprite;
    c.nOriginX = nDrawX;
    c.nStartY = nDrawY;
    c.nDirY = (pCel->nFlip & 1) ? 1 : -1;
    c.nFirstRow = nSkipped;
    c.nRows = nRows;
    c.nSourceWidth = (uint32_t)pCel->nWidth;
    if (!Bound(c, nDrawX, pCel->nWidth, nClipLeft, nClipRight)) {
        return;
    }
    const uint64_t nKey = CelKey(pCel);
    DumpCel(pCel, nKey);
    // Its top left: stored rows go up from the draw's y, or down when flipped.
    const int nTop = c.nDirY < 0 ? nDrawY + nSkipped - pCel->nHeight + 1 : nDrawY + nSkipped;
    if (RecordHd(pCel, nKey, nDrawX, nTop, c.nX0, c.nX1, c.nY0, c.nY1, pLight, pBlend, pShift)) {
        return;
    }
    c.nSource = CelSource(pCel, nKey);
    c.nLight = TableOffset(pLight, 0x100);
    c.nBlend = TableOffset(pBlend, 0x10000);
    c.nShift = TableOffset(pShift, 0x100);
    Push(c);
}

// CelCmp::DrawCelFrameFromGfxData: the rows between a crop's top and bottom.
void UniGpuRecordCelCrop(D2GfxDataStrc * pData, int nDrawX, int nDrawY, int nClipLeft, int nClipRight, const BYTE * pLight,
                         const BYTE * pBlend, int nClipTop, int nClipBottom, const BYTE * pShift) {
    DC6Block * pCel = (DC6Block *)pData->pDC6Block;
    if (!pCel) {
        return;
    }
    nDrawY += pCel->nOffsetY;
    int nBottom = nDrawY - nClipTop;
    nDrawX += pCel->nOffsetX;
    int nTop = nBottom - nClipBottom;
    const int nDstHeight = gnUniBackBufferHeight;
    if (nBottom < 0 || nTop >= nDstHeight) {
        return;
    }
    if (nTop < 0) {
        nTop = 0;
    }
    if (nBottom >= nDstHeight) {
        nBottom = nDstHeight - 1;
    }
    int nRows = nBottom - nTop;
    if (!nRows) {
        return;
    }
    if (RecordText(pData, nDrawX - pCel->nOffsetX, nDrawY - pCel->nOffsetY, nClipLeft, nClipRight, nBottom - nRows + 1,
                   nBottom + 1, pLight, pBlend, pShift)) {
        return;
    }
    UniGpuPrepare();
    GpuCommand c;
    memset(&c, 0, sizeof(c));
    c.nKind = kGpuSprite;
    c.nOriginX = nDrawX;
    c.nStartY = nBottom;
    c.nDirY = (pCel->nFlip & 1) ? 1 : -1;
    c.nFirstRow = nDrawY - nBottom;
    c.nRows = nRows;
    c.nSourceWidth = (uint32_t)pCel->nWidth;
    if (c.nFirstRow < 0 || c.nFirstRow + nRows > pCel->nHeight ||
        !Bound(c, nDrawX, pCel->nWidth, nClipLeft, nClipRight)) {
        return;
    }
    const uint64_t nKey = CelKey(pCel);
    DumpCel(pCel, nKey);
    const int nCelTop = c.nDirY < 0 ? nDrawY - pCel->nHeight + 1 : nDrawY;
    if (RecordHd(pCel, nKey, nDrawX, nCelTop, c.nX0, c.nX1, c.nY0, c.nY1, pLight, pBlend, pShift)) {
        return;
    }
    c.nSource = CelSource(pCel, nKey);
    c.nLight = TableOffset(pLight, 0x100);
    c.nBlend = TableOffset(pBlend, 0x10000);
    c.nShift = TableOffset(pShift, 0x100);
    Push(c);
}

// CelCmp::DrawCelFrameCentered: the shadow, half the cel's height, sheared one pixel a row.
void UniGpuRecordShadow(D2GfxDataStrc * pData, int nDrawX, int nDrawY, int nClipLeft, int nClipRight, const BYTE * pBlend,
                        BYTE nColor) {
    DC6Block * pCel = (DC6Block *)pData->pDC6Block;
    if (!pCel) {
        return;
    }
    int nCentredY = pCel->nOffsetY / 2;
    nDrawX += pCel->nOffsetX + nCentredY;
    nDrawY += nCentredY;
    int nRows = (int)((uint32_t)pCel->nHeight >> 1), nClipRows = 0;
    const int nDstHeight = gnUniBackBufferHeight;
    if (nDrawY - pCel->nHeight / 2 < 0) {
        nRows = nDrawY + 1;
    }
    if (nRows <= 0) {
        return;
    }
    if (nDrawY >= nDstHeight) {
        nClipRows = nDrawY - nDstHeight + 1;
        nRows -= nClipRows;
        if (nRows <= 0) {
            return;
        }
        nDrawY = nDstHeight - 1;
    }
    nDrawX -= nClipRows;
    UniGpuPrepare();
    GpuCommand c;
    memset(&c, 0, sizeof(c));
    c.nKind = kGpuShadow;
    c.nOriginX = nDrawX;
    c.nStartY = nDrawY;
    c.nDirY = -1;
    c.nFirstRow = nClipRows * 2;
    c.nRows = nRows;
    c.nSourceWidth = (uint32_t)pCel->nWidth;
    c.nColor = nColor;
    // Row k starts k pixels left of the first: the rectangle widens by the rows to the left.
    if (!Bound(c, nDrawX - (nRows - 1), pCel->nWidth + nRows - 1, nClipLeft, nClipRight)) {
        return;
    }
    c.nSource = CelSource(pCel, CelKey(pCel));
    c.nShift = c.nLight = kGpuNone;
    c.nBlend = TableOffset(pBlend, 0x10000);
    Push(c);
}


// ---- tiles (D2gfx/Src/D2GFXTiles.cpp) ----

namespace {

// The column a pixel's run starts at, in the source's bits 9-15: D2gfx's clipped gradient paths
// read the light from the run's start, not from the first pixel the clip leaves (see PushTile).
uint16_t RunStart(int nColumn) {
    return (uint16_t)((nColumn < 0x7F ? nColumn : 0x7F) << 9);
}

// A block's pixels on the GPU, rows down from its top-left, found again by the hash of its data.
// Run-length blocks (walls, roofs, and floors with format bit 2) are pairs of a gap and a count,
// then the count's bytes; a zero pair ends a row. Isometric floor blocks are 15 rows at fixed
// offsets and widths.
uint32_t TileSource(const uint8_t * pData, bool bRunLength, int nRows, uint32_t * pnWidth) {
    const D2GfxTileStateStrc & t = r.tTiles;
    size_t nLength = 0;
    int nWidth = 32;
    if (bRunLength) {
        const uint8_t * p = pData;
        int nRow = 0, nX = 0;
        while (nRow < nRows) {
            int nGap = p[0], nCount = p[1];
            p += 2;
            if (!nGap && !nCount) {
                nRow++;
                nX = 0;
                continue;
            }
            nX += nGap + nCount;
            nWidth = nX > nWidth ? nX : nWidth;
            p += nCount;
        }
        nLength = (size_t)(p - pData);
    } else {
        for (int i = 0; i < 15; i++) {
            size_t nEnd = (size_t)t.pGroundRowSources[i] + (size_t)t.pGroundRowWidths[i];
            nLength = nEnd > nLength ? nEnd : nLength;
        }
    }
    uint64_t nKey = Hash(pData, nLength, bRunLength ? 0x7469'6c65'726c'6531ull : 0x7469'6c65'6973'6f31ull);
    nKey = Hash(&nRows, sizeof(nRows), nKey);
    *pnWidth = (uint32_t)nWidth;
    uint32_t nSource = GpuSourceFind(nKey);
    if (nSource != kGpuNone) {
        return nSource;
    }
    r.aDecode.assign((size_t)nWidth * (size_t)nRows, 0);
    if (bRunLength) {
        const uint8_t * p = pData;
        int nRow = 0, nX = 0;
        while (nRow < nRows) {
            int nGap = p[0], nCount = p[1];
            p += 2;
            if (!nGap && !nCount) {
                nRow++;
                nX = 0;
                continue;
            }
            nX += nGap;
            for (int i = 0; i < nCount; i++) {
                r.aDecode[(size_t)nRow * nWidth + nX + i] = (uint16_t)(0x100 | p[i] | RunStart(nX));
            }
            nX += nCount;
            p += nCount;
        }
    } else {
        for (int nRow = 0; nRow < 15; nRow++) {
            const uint8_t * p = pData + t.pGroundRowSources[nRow];
            for (int i = 0; i < t.pGroundRowWidths[nRow]; i++) {
                r.aDecode[(size_t)nRow * nWidth + t.pGroundRowOffsets[nRow] + i] =
                    (uint16_t)(0x100 | p[i] | RunStart(t.pGroundRowOffsets[nRow]));
            }
        }
    }
    return GpuSourceAdd(nKey, r.aDecode.data(), (uint32_t)r.aDecode.size());
}

// How the block's pixels are lit: none, one light table, or a gradient through the line buffer
// (the light at the left and right ends of row 0 as x and y, each with its step a row).
struct TileLight {
    int nShift = 0;  // 0: flat (nTable) or none
    uint32_t nTable = kGpuNone;
    int nX = 0, nStepX = 0, nY = 0, nStepY = 0;
};

TileLight FlatLight(uint8_t nLevel) {
    TileLight l;
    l.nTable = r.nLightTables + (uint32_t)(nLevel >> 3) * 256u;
    return l;
}

TileLight GradientLight(int nX, int nStepX, int nY, int nStepY, int nShift) {
    TileLight l;
    l.nShift = nShift;
    l.nTable = r.nLightTables;
    l.nX = nX, l.nStepX = nStepX, l.nY = nY, l.nStepY = nStepY;
    return l;
}

// A blend table for an alpha, as DrawBlendedVisTile and DrawRoofTile pick it; null below 0x40
// (nothing is drawn).
const BYTE * TileBlend(uint8_t nAlpha) {
    if (!r.tTiles.ppBlendTables) {
        return nullptr;
    }
    return nAlpha >= 0xC0 ? r.tTiles.ppBlendTables[0]
         : nAlpha >= 0x80 ? r.tTiles.ppBlendTables[1]
         : nAlpha >= 0x40 ? r.tTiles.ppBlendTables[2]
                          : nullptr;
}

void PushTile(const uint8_t * pData, bool bRunLength, int nRows, int nX, int nY, const TileLight & tLight,
              const BYTE * pBlend, bool bSourceMajor) {
    const D2GfxTileStateStrc & t = r.tTiles;
    GpuCommand c;
    memset(&c, 0, sizeof(c));
    c.nKind = kGpuTile;
    c.nOriginX = nX;
    c.nStartY = nY;
    c.nRows = nRows;
    c.nSource = TileSource(pData, bRunLength, nRows, &c.nSourceWidth);
    // D2gfx's blitters clip to the tile rectangle (their whole-block rejections and unclipped
    // paths are inside it).
    c.nX0 = nX > t.nClipLeft ? nX : t.nClipLeft;
    c.nY0 = nY > t.nClipTop ? nY : t.nClipTop;
    c.nX1 = nX + (int)c.nSourceWidth < t.nClipRight ? nX + (int)c.nSourceWidth : t.nClipRight;
    c.nY1 = nY + nRows < t.nClipBottom ? nY + nRows : t.nClipBottom;
    c.nX0 = c.nX0 > 0 ? c.nX0 : 0;
    c.nY0 = c.nY0 > 0 ? c.nY0 : 0;
    c.nX1 = c.nX1 < gnUniBackBufferWidth ? c.nX1 : gnUniBackBufferWidth;
    c.nY1 = c.nY1 < gnUniBackBufferHeight ? c.nY1 : gnUniBackBufferHeight;
    if (c.nX0 >= c.nX1 || c.nY0 >= c.nY1) {
        return;
    }
    c.nDirY = tLight.nShift | (bSourceMajor ? kGpuTileBlendSourceMajor : 0) | (t.nClipLeft << 16);
    c.nLight = tLight.nTable;
    if (tLight.nShift) {
        // Two of D2gfx's clipped paths, copied: a run clipped on the left takes its light from the
        // run's start on (the shader, with the clip's left edge in nDirY's high half); and an
        // isometric floor block clipped at the top starts its gradient at the first row it draws
        // (DrawGroundTileWithPerspectiveLight), so the rows' light moves up by the rows cut off.
        int nSkipped = !bRunLength && nY < t.nClipTop ? t.nClipTop - nY : 0;
        int nLightX = tLight.nX - nSkipped * tLight.nStepX, nLightY = tLight.nY - nSkipped * tLight.nStepY;
        c.nColor = (uint32_t)(nLightX & 0xFFFF) | ((uint32_t)tLight.nStepX << 16);
        c.nShift = (uint32_t)(nLightY & 0xFFFF) | ((uint32_t)tLight.nStepY << 16);
        c.nFirstRow = (int32_t)r.nLineBuffer;
    } else {
        c.nShift = kGpuNone;
    }
    c.nBlend = pBlend ? TableOffset(pBlend, 0x10000) : kGpuNone;
    Push(c);
}

// The tile state, ready for this frame; false when D2gfx offers none (the frame is then left out).
bool TilesReady() {
    UniGpuPrepare();
    if (!r.bTiles) {
        UniGpuUnsupported("tiles without D2gfx's tile state");
        return false;
    }
    return true;
}

}  // namespace

bool UniGpuRecordVisTile(uint8_t * pData, int nX, int nY) {
    if (!UniGpuRecording()) {
        return false;
    }
    if (TilesReady()) {
        PushTile(pData, true, 32, nX, nY, TileLight(), nullptr, false);
    }
    return UniGpuOnly();
}

bool UniGpuRecordBlendedVisTile(uint8_t * pData, int nX, int nY, uint8_t nAlpha) {
    if (!UniGpuRecording()) {
        return false;
    }
    if (TilesReady()) {
        if (const BYTE * pBlend = TileBlend(nAlpha)) {
            PushTile(pData, true, 32, nX, nY, TileLight(), pBlend, false);
        }
    }
    return UniGpuOnly();
}

// D2gfx DrawWallTile: a gradient when the corners differ enough, else one light, or none when
// it is full.
bool UniGpuRecordWallTile(uint8_t * pData, int nX, int nY, const int32_t * pCorners) {
    if (!UniGpuRecording()) {
        return false;
    }
    if (TilesReady()) {
        TileLight tLight;
        if (r.tTiles.bPerspective) {
            uint8_t nLevel = (uint8_t)pCorners[0];
            if ((nLevel & 0xF8) != 0xF8) {
                tLight = FlatLight(nLevel);
            }
        } else {
            int nLightX = pCorners[0] << 5, nStepX = pCorners[3] - pCorners[0];
            int nLightY = pCorners[1] << 5, nStepY = pCorners[2] - pCorners[1];
            int nDelta = pCorners[1] - pCorners[0];
            if (!r.tTiles.bLowQuality && abs(nStepY) + abs(nStepX) + abs(nDelta) >= 10) {
                tLight = GradientLight(nLightX, nStepX, nLightY, nStepY, 8);
            } else if ((nLightX >> 8) != 0x1F) {
                tLight = FlatLight((uint8_t)pCorners[0]);
            }
        }
        PushTile(pData, true, 32, nX, nY, tLight, nullptr, false);
    }
    return UniGpuOnly();
}

// D2gfx DrawRoofTile: always the gradient, then blended, the lit pixel first in the table.
bool UniGpuRecordRoofTile(uint8_t * pData, int nX, int nY, const int * pCorners, uint8_t nAlpha) {
    if (!UniGpuRecording()) {
        return false;
    }
    if (TilesReady()) {
        if (const BYTE * pBlend = TileBlend(nAlpha)) {
            TileLight tLight = GradientLight(pCorners[0] << 5, pCorners[3] - pCorners[0], pCorners[1] << 5,
                                             pCorners[2] - pCorners[1], 8);
            PushTile(pData, true, 32, nX, nY, tLight, pBlend, true);
        }
    }
    return UniGpuOnly();
}

// D2gfx DrawGroundTile: the sub-blocks with format bit 0, lit from the light grid around them.
bool UniGpuRecordGroundTile(D2TileLibraryEntryStrc * pTile, int nScreenX, int nScreenY, D2GfxLightExStrc * pLight) {
    if (!UniGpuRecording()) {
        return false;
    }
    if (TilesReady()) {
        for (int i = 0; i < pTile->nSubTiles; i++) {
            D2GroundSubTileStrc * pSubTile = &pTile->pSubTiles[i];
            if (!(pSubTile->wFormat & 1)) {
                continue;
            }
            TileLight tLight;
            if (r.tTiles.bPerspective) {
                tLight = FlatLight(pLight[(pSubTile->nSubIdxHi + 1) * 8 + pSubTile->nSubIdxLo + 1].sLight.nIntensity);
            } else {
                const D2GfxLightExStrc * pCell = &pLight[pSubTile->nSubIdxHi * 8 + pSubTile->nSubIdxLo];
                const int n01 = pCell[8].sLight.nIntensity, n12 = pCell[17].sLight.nIntensity;
                const int n11 = pCell[9].sLight.nIntensity, n21 = pCell[10].sLight.nIntensity;
                const int n22 = pCell[18].sLight.nIntensity;
                if (r.tTiles.bLowQuality || abs(n22 - n21) + abs(n12 - n11) + abs(n21 - n11) < 10) {
                    tLight = FlatLight((uint8_t)n11);
                } else {
                    const int n02 = pCell[16].sLight.nIntensity, n31 = pCell[11].sLight.nIntensity;
                    const int n32 = pCell[19].sLight.nIntensity;
                    int a0 = (n02 + pCell[17].sLight.nIntensity + n11 + n01) >> 2;
                    int a1 = (pCell[2].sLight.nIntensity + n21 + n11 + pCell[1].sLight.nIntensity) >> 2;
                    int a2 = (n32 + n12 + n31 + n21) >> 2;
                    int a3 = (pCell[26].sLight.nIntensity + n22 + pCell[25].sLight.nIntensity + n12) >> 2;
                    tLight = GradientLight(a0 << 4, a3 - a0, a1 << 4, a2 - a1, 7);
                }
            }
            PushTile(pSubTile->pPixelData, (pSubTile->wFormat & 4) != 0, 15, nScreenX + pSubTile->nOffsetX,
                     nScreenY + pSubTile->nOffsetY, tLight, nullptr, false);
        }
    }
    return UniGpuOnly();
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
