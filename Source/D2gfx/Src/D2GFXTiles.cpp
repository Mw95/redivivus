// D2gfx's software tile renderer: the helpers (D2GfxHelperStrc) a renderer that draws into an
// 8-bit buffer calls for floors, walls and roofs, with the line buffer and light tables they read.
//
// Split out of D2GFX.cpp unchanged (Redivivus), so that D2Uni's test can link the real blitters
// and compare D2Gpu's compositor against them (docs/ios-port-plan.md, stage 4.1b).
#include "Source/D2gfx/Src/D2GFX.h"
#include "Source/D2Client/D2GfxSettingsStrc.h"
#include "Source/D2Client/Engine/Gfx.h"
#include "Source/D2gfx/D2GfxHelperStrc.h"
#include "Source/Fog/Fog.h"
#include "Source/globals/globals.h"
#include "Source/D2gfx/D2gfx.globals.h"
#include "Source/D2Headers/d2_platform.h"
#include "Source/D2gfx/Src/D2GFX.data.h"
#include "Source/D2gfx/D2GfxHelperStrc.data.h"
#include "Source/D2CMP/D2CMP.h"
#include "Source/D2Common/D2Common.h"
#include "Source/D2Client/Game/Draw.h"
#include "Source/D2gfx/D2GfxTileStateStrc.h"

namespace D2gfx::D2GFX {
uint32_t gnGfxOverlayMode = 0; D2_GLOBAL_GUARD(gnGfxOverlayMode, "D2gfx::D2GFX::gnGfxOverlayMode");
} // namespace D2gfx::D2GFX
namespace D2gfx::D2GFX {
BYTE * gaPaletteBlendEntries[72] = {}; D2_GLOBAL_GUARD(gaPaletteBlendEntries, "gaPaletteBlendEntries");
} // namespace D2gfx::D2GFX

static int32_t gaYBufferRowOffsets[732] = {}; D2_STATIC_GUARD(gaYBufferRowOffsets, "gaYBufferRowOffsets");
static uint32_t gbPerspectiveRenderEnabled = 0; D2_STATIC_GUARD(gbPerspectiveRenderEnabled, "gbPerspectiveRenderEnabled");
namespace D2gfx::D2GFX {
// also labelled: gPaletteBlendLookupTable
uint8_t gaPaletteColorLUT[49][256] = {}; D2_GLOBAL_GUARD(gaPaletteColorLUT, "D2gfx::D2GFX::gaPaletteColorLUT");
} // namespace D2gfx::D2GFX
static uint8_t * pRenderSurfaceBuffer = 0; D2_STATIC_GUARD(pRenderSurfaceBuffer, "pRenderSurfaceBuffer");
int32_t gRenderBufferPitch = 0; D2_GLOBAL_GUARD(gRenderBufferPitch, "gRenderBufferPitch");
namespace D2gfx {
static int gnTileClipLeft = 0; D2_STATIC_GUARD(gnTileClipLeft, "D2gfx::gnTileClipLeft");
static int gnMinTileScreenY_b = 0; D2_STATIC_GUARD(gnMinTileScreenY_b, "D2gfx::gnMinTileScreenY_b");
static int gnTileClipRight = 0; D2_STATIC_GUARD(gnTileClipRight, "D2gfx::gnTileClipRight");
} // namespace D2gfx

namespace D2gfx::D2GFX {

void __fastcall DrawTileSimple(uint8_t * pbSrcBase, uint8_t * pbDstBase, uint8_t * pbPaletteRow) {
    uint8_t* pbDstRow = pbDstBase;
    for (int iRow = 0; iRow < (int)_countof(gaGroundTileRowOffsets); iRow++) {
      uint8_t* pbDstPixel = &pbDstRow[gaGroundTileRowOffsets[iRow]];
      uint8_t* pbSrcPixel = &pbSrcBase[gaGroundTileSrcPointers[iRow]];
      switch (gaGroundTileRowWidths[iRow]) {
        case 32:
          pbDstPixel[31] = pbPaletteRow[pbSrcPixel[31]];
          pbDstPixel[30] = pbPaletteRow[pbSrcPixel[30]];
          pbDstPixel[29] = pbPaletteRow[pbSrcPixel[29]];
          pbDstPixel[28] = pbPaletteRow[pbSrcPixel[28]];
        case 28:
          pbDstPixel[27] = pbPaletteRow[pbSrcPixel[27]];
          pbDstPixel[26] = pbPaletteRow[pbSrcPixel[26]];
          pbDstPixel[25] = pbPaletteRow[pbSrcPixel[25]];
          pbDstPixel[24] = pbPaletteRow[pbSrcPixel[24]];
        case 24:
          pbDstPixel[23] = pbPaletteRow[pbSrcPixel[23]];
          pbDstPixel[22] = pbPaletteRow[pbSrcPixel[22]];
          pbDstPixel[21] = pbPaletteRow[pbSrcPixel[21]];
          pbDstPixel[20] = pbPaletteRow[pbSrcPixel[20]];
        case 20:
          pbDstPixel[19] = pbPaletteRow[pbSrcPixel[19]];
          pbDstPixel[18] = pbPaletteRow[pbSrcPixel[18]];
          pbDstPixel[17] = pbPaletteRow[pbSrcPixel[17]];
          pbDstPixel[16] = pbPaletteRow[pbSrcPixel[16]];
        case 16:
          pbDstPixel[15] = pbPaletteRow[pbSrcPixel[15]];
          pbDstPixel[14] = pbPaletteRow[pbSrcPixel[14]];
          pbDstPixel[13] = pbPaletteRow[pbSrcPixel[13]];
          pbDstPixel[12] = pbPaletteRow[pbSrcPixel[12]];
        case 12:
          pbDstPixel[11] = pbPaletteRow[pbSrcPixel[11]];
          pbDstPixel[10] = pbPaletteRow[pbSrcPixel[10]];
          pbDstPixel[9] = pbPaletteRow[pbSrcPixel[9]];
          pbDstPixel[8] = pbPaletteRow[pbSrcPixel[8]];
        case 8:
          pbDstPixel[7] = pbPaletteRow[pbSrcPixel[7]];
          pbDstPixel[6] = pbPaletteRow[pbSrcPixel[6]];
          pbDstPixel[5] = pbPaletteRow[pbSrcPixel[5]];
          pbDstPixel[4] = pbPaletteRow[pbSrcPixel[4]];
        case 4:
          pbDstPixel[3] = pbPaletteRow[pbSrcPixel[3]];
          pbDstPixel[2] = pbPaletteRow[pbSrcPixel[2]];
          pbDstPixel[1] = pbPaletteRow[pbSrcPixel[1]];
          pbDstPixel[0] = pbPaletteRow[pbSrcPixel[0]];
      }

      pbDstRow += gRenderBufferPitch;
    }
}

void __fastcall DrawTileAdvanced(uint8_t * pbSrcBase, uint8_t * pbDstBase, int32_t nLightAccumX, int32_t nLightStepX, int32_t nLightAccumY, int32_t nLightStepY) {
    int nDstRowOffset;
    uint8_t* pbLightBufPixel;
    uint8_t* pbDstRow = pbDstBase;
    int iRowOffset = 0;
    do {
      uint8_t* pbSrcPixel;
      nDstRowOffset = gaGroundTileRowOffsets[iRowOffset];
      pbLightBufPixel = gpLineBufferTileArray[nLightAccumX >> 7][nLightAccumY >> 7] + nDstRowOffset;
      pbSrcPixel = pbSrcBase + gaGroundTileSrcPointers[iRowOffset];
      switch ((uint32_t)gaGroundTileRowWidths[iRowOffset]) {
        case 0x20:
          pbDstRow[nDstRowOffset + 0x1f] = gaPaletteColorLUT[pbLightBufPixel[0x1f]][pbSrcPixel[0x1f]];
        pbDstRow[nDstRowOffset + 0x1e] = gaPaletteColorLUT[pbLightBufPixel[0x1e]][pbSrcPixel[0x1e]];
        pbDstRow[nDstRowOffset + 0x1d] = gaPaletteColorLUT[pbLightBufPixel[0x1d]][pbSrcPixel[0x1d]];
        pbDstRow[nDstRowOffset + 0x1c] = gaPaletteColorLUT[pbLightBufPixel[0x1c]][pbSrcPixel[0x1c]];
        case 0x1c:
          pbDstRow[nDstRowOffset + 0x1b] = gaPaletteColorLUT[pbLightBufPixel[0x1b]][pbSrcPixel[0x1b]];
        pbDstRow[nDstRowOffset + 0x1a] = gaPaletteColorLUT[pbLightBufPixel[0x1a]][pbSrcPixel[0x1a]];
        pbDstRow[nDstRowOffset + 0x19] = gaPaletteColorLUT[pbLightBufPixel[0x19]][pbSrcPixel[0x19]];
        pbDstRow[nDstRowOffset + 0x18] = gaPaletteColorLUT[pbLightBufPixel[0x18]][pbSrcPixel[0x18]];
        case 0x18:
          pbDstRow[nDstRowOffset + 0x17] = gaPaletteColorLUT[pbLightBufPixel[0x17]][pbSrcPixel[0x17]];
        pbDstRow[nDstRowOffset + 0x16] = gaPaletteColorLUT[pbLightBufPixel[0x16]][pbSrcPixel[0x16]];
        pbDstRow[nDstRowOffset + 0x15] = gaPaletteColorLUT[pbLightBufPixel[0x15]][pbSrcPixel[0x15]];
        pbDstRow[nDstRowOffset + 0x14] = gaPaletteColorLUT[pbLightBufPixel[0x14]][pbSrcPixel[0x14]];
        case 0x14:
          pbDstRow[nDstRowOffset + 0x13] = gaPaletteColorLUT[pbLightBufPixel[0x13]][pbSrcPixel[0x13]];
        pbDstRow[nDstRowOffset + 0x12] = gaPaletteColorLUT[pbLightBufPixel[0x12]][pbSrcPixel[0x12]];
        pbDstRow[nDstRowOffset + 0x11] = gaPaletteColorLUT[pbLightBufPixel[0x11]][pbSrcPixel[0x11]];
        pbDstRow[nDstRowOffset + 0x10] = gaPaletteColorLUT[pbLightBufPixel[0x10]][pbSrcPixel[0x10]];
        case 0x10:
          pbDstRow[nDstRowOffset + 0xf] = gaPaletteColorLUT[pbLightBufPixel[0xf]][pbSrcPixel[0xf]];
        pbDstRow[nDstRowOffset + 0xe] = gaPaletteColorLUT[pbLightBufPixel[0xe]][pbSrcPixel[0xe]];
        pbDstRow[nDstRowOffset + 0xd] = gaPaletteColorLUT[pbLightBufPixel[0xd]][pbSrcPixel[0xd]];
        pbDstRow[nDstRowOffset + 0xc] = gaPaletteColorLUT[pbLightBufPixel[0xc]][pbSrcPixel[0xc]];
        case 0xc:
          pbDstRow[nDstRowOffset + 0xb] = gaPaletteColorLUT[pbLightBufPixel[0xb]][pbSrcPixel[0xb]];
        pbDstRow[nDstRowOffset + 10] = gaPaletteColorLUT[pbLightBufPixel[10]][pbSrcPixel[10]];
        pbDstRow[nDstRowOffset + 9] = gaPaletteColorLUT[pbLightBufPixel[9]][pbSrcPixel[9]];
        pbDstRow[nDstRowOffset + 8] = gaPaletteColorLUT[pbLightBufPixel[8]][pbSrcPixel[8]];
        case 8:
          pbDstRow[nDstRowOffset + 7] = gaPaletteColorLUT[pbLightBufPixel[7]][pbSrcPixel[7]];
        pbDstRow[nDstRowOffset + 6] = gaPaletteColorLUT[pbLightBufPixel[6]][pbSrcPixel[6]];
        pbDstRow[nDstRowOffset + 5] = gaPaletteColorLUT[pbLightBufPixel[5]][pbSrcPixel[5]];
        pbDstRow[nDstRowOffset + 4] = gaPaletteColorLUT[pbLightBufPixel[4]][pbSrcPixel[4]];
        case 4:
          pbDstRow[nDstRowOffset + 3] = gaPaletteColorLUT[pbLightBufPixel[3]][pbSrcPixel[3]];
        pbDstRow[nDstRowOffset + 2] = gaPaletteColorLUT[pbLightBufPixel[2]][pbSrcPixel[2]];
        pbDstRow[nDstRowOffset + 1] = gaPaletteColorLUT[pbLightBufPixel[1]][pbSrcPixel[1]];
        pbDstRow[nDstRowOffset] = gaPaletteColorLUT[*pbLightBufPixel][*pbSrcPixel];
      }

      pbDstRow += gRenderBufferPitch;
      nLightAccumX += nLightStepX;
      nLightAccumY += nLightStepY;
      iRowOffset++;
    } while (iRowOffset < 15);
}

void __fastcall DrawWallTileBasic(uint8_t * pbTileData, uint8_t * pbDstRow, uint8_t * pbPaletteRow, int32_t nRowsLeft) {
    uint8_t* pbDst = pbDstRow;
    while (nRowsLeft) {
      uint32_t nSkip = *pbTileData++;
      uint32_t nRunLength = *pbTileData++;
      if (!nSkip && !nRunLength) {
        nRowsLeft--;
        pbDstRow += gRenderBufferPitch;
        pbDst = pbDstRow;
        continue;
      }

      pbDst += nSkip;
      switch (nRunLength) {
        case 0x20:
          pbDst[0x1f] = pbPaletteRow[pbTileData[0x1f]];
        case 0x1f:
          pbDst[0x1e] = pbPaletteRow[pbTileData[0x1e]];
        case 0x1e:
          pbDst[0x1d] = pbPaletteRow[pbTileData[0x1d]];
        case 0x1d:
          pbDst[0x1c] = pbPaletteRow[pbTileData[0x1c]];
        case 0x1c:
          pbDst[0x1b] = pbPaletteRow[pbTileData[0x1b]];
        case 0x1b:
          pbDst[0x1a] = pbPaletteRow[pbTileData[0x1a]];
        case 0x1a:
          pbDst[0x19] = pbPaletteRow[pbTileData[0x19]];
        case 0x19:
          pbDst[0x18] = pbPaletteRow[pbTileData[0x18]];
        case 0x18:
          pbDst[0x17] = pbPaletteRow[pbTileData[0x17]];
        case 0x17:
          pbDst[0x16] = pbPaletteRow[pbTileData[0x16]];
        case 0x16:
          pbDst[0x15] = pbPaletteRow[pbTileData[0x15]];
        case 0x15:
          pbDst[0x14] = pbPaletteRow[pbTileData[0x14]];
        case 0x14:
          pbDst[0x13] = pbPaletteRow[pbTileData[0x13]];
        case 0x13:
          pbDst[0x12] = pbPaletteRow[pbTileData[0x12]];
        case 0x12:
          pbDst[0x11] = pbPaletteRow[pbTileData[0x11]];
        case 0x11:
          pbDst[0x10] = pbPaletteRow[pbTileData[0x10]];
        case 0x10:
          pbDst[0xf] = pbPaletteRow[pbTileData[0xf]];
        case 0xf:
          pbDst[0xe] = pbPaletteRow[pbTileData[0xe]];
        case 0xe:
          pbDst[0xd] = pbPaletteRow[pbTileData[0xd]];
        case 0xd:
          pbDst[0xc] = pbPaletteRow[pbTileData[0xc]];
        case 0xc:
          pbDst[0xb] = pbPaletteRow[pbTileData[0xb]];
        case 0xb:
          pbDst[0xa] = pbPaletteRow[pbTileData[0xa]];
        case 0xa:
          pbDst[0x9] = pbPaletteRow[pbTileData[0x9]];
        case 0x9:
          pbDst[0x8] = pbPaletteRow[pbTileData[0x8]];
        case 0x8:
          pbDst[0x7] = pbPaletteRow[pbTileData[0x7]];
        case 0x7:
          pbDst[0x6] = pbPaletteRow[pbTileData[0x6]];
        case 0x6:
          pbDst[0x5] = pbPaletteRow[pbTileData[0x5]];
        case 0x5:
          pbDst[0x4] = pbPaletteRow[pbTileData[0x4]];
        case 0x4:
          pbDst[0x3] = pbPaletteRow[pbTileData[0x3]];
        case 0x3:
          pbDst[0x2] = pbPaletteRow[pbTileData[0x2]];
        case 0x2:
          pbDst[0x1] = pbPaletteRow[pbTileData[0x1]];
        case 0x1:
          pbDst[0x0] = pbPaletteRow[pbTileData[0x0]];
      }
      pbDst += nRunLength;
      pbTileData += nRunLength;
    }
}

void __fastcall DrawWallTileWithPerspective(uint8_t * pbTileData, uint8_t * pbDstRow, int32_t nLightAccumX, int32_t nLightStepX, int32_t nLightAccumY, int32_t nLightStepY, int32_t nRowsLeft, int32_t byShift) {
    uint32_t nRunLength;
    uint32_t nSkipCount;
    uint8_t* pbDstWritePtr = pbDstRow;
    uint8_t (*pbLineBufRowPtr)[32] = gpLineBufferTileArray[nLightAccumX >> D2_SHIFT_COUNT(byShift)] + (nLightAccumY >> D2_SHIFT_COUNT(byShift));
    while (nRowsLeft) {
      nSkipCount = *pbTileData++;
      nRunLength = *pbTileData++;
      if (!nSkipCount && !nRunLength) {
        nLightAccumX += nLightStepX;
        nLightAccumY += nLightStepY;
        pbDstRow += gRenderBufferPitch;
        nRowsLeft--;
        pbDstWritePtr = pbDstRow;
        pbLineBufRowPtr = gpLineBufferTileArray[nLightAccumX >> D2_SHIFT_COUNT(byShift)] + (nLightAccumY >> D2_SHIFT_COUNT(byShift));
      } else {
        pbDstWritePtr += nSkipCount;
        uint8_t* pbLineBufSrcPixel = *pbLineBufRowPtr + nSkipCount;
        switch (nRunLength) {
        case 0x20:
          pbDstWritePtr[0x1f] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1f]][pbTileData[0x1f]];
        case 0x1f:
          pbDstWritePtr[0x1e] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1e]][pbTileData[0x1e]];
        case 0x1e:
          pbDstWritePtr[0x1d] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1d]][pbTileData[0x1d]];
        case 0x1d:
          pbDstWritePtr[0x1c] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1c]][pbTileData[0x1c]];
        case 0x1c:
          pbDstWritePtr[0x1b] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1b]][pbTileData[0x1b]];
        case 0x1b:
          pbDstWritePtr[0x1a] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1a]][pbTileData[0x1a]];
        case 0x1a:
          pbDstWritePtr[0x19] = gaPaletteColorLUT[pbLineBufSrcPixel[0x19]][pbTileData[0x19]];
        case 0x19:
          pbDstWritePtr[0x18] = gaPaletteColorLUT[pbLineBufSrcPixel[0x18]][pbTileData[0x18]];
        case 0x18:
          pbDstWritePtr[0x17] = gaPaletteColorLUT[pbLineBufSrcPixel[0x17]][pbTileData[0x17]];
        case 0x17:
          pbDstWritePtr[0x16] = gaPaletteColorLUT[pbLineBufSrcPixel[0x16]][pbTileData[0x16]];
        case 0x16:
          pbDstWritePtr[0x15] = gaPaletteColorLUT[pbLineBufSrcPixel[0x15]][pbTileData[0x15]];
        case 0x15:
          pbDstWritePtr[0x14] = gaPaletteColorLUT[pbLineBufSrcPixel[0x14]][pbTileData[0x14]];
        case 0x14:
          pbDstWritePtr[0x13] = gaPaletteColorLUT[pbLineBufSrcPixel[0x13]][pbTileData[0x13]];
        case 0x13:
          pbDstWritePtr[0x12] = gaPaletteColorLUT[pbLineBufSrcPixel[0x12]][pbTileData[0x12]];
        case 0x12:
          pbDstWritePtr[0x11] = gaPaletteColorLUT[pbLineBufSrcPixel[0x11]][pbTileData[0x11]];
        case 0x11:
          pbDstWritePtr[0x10] = gaPaletteColorLUT[pbLineBufSrcPixel[0x10]][pbTileData[0x10]];
        case 0x10:
          pbDstWritePtr[0xf] = gaPaletteColorLUT[pbLineBufSrcPixel[0xf]][pbTileData[0xf]];
        case 0xf:
          pbDstWritePtr[0xe] = gaPaletteColorLUT[pbLineBufSrcPixel[0xe]][pbTileData[0xe]];
        case 0xe:
          pbDstWritePtr[0xd] = gaPaletteColorLUT[pbLineBufSrcPixel[0xd]][pbTileData[0xd]];
        case 0xd:
          pbDstWritePtr[0xc] = gaPaletteColorLUT[pbLineBufSrcPixel[0xc]][pbTileData[0xc]];
        case 0xc:
          pbDstWritePtr[0xb] = gaPaletteColorLUT[pbLineBufSrcPixel[0xb]][pbTileData[0xb]];
        case 0xb:
          pbDstWritePtr[0xa] = gaPaletteColorLUT[pbLineBufSrcPixel[0xa]][pbTileData[0xa]];
        case 0xa:
          pbDstWritePtr[0x9] = gaPaletteColorLUT[pbLineBufSrcPixel[0x9]][pbTileData[0x9]];
        case 0x9:
          pbDstWritePtr[0x8] = gaPaletteColorLUT[pbLineBufSrcPixel[0x8]][pbTileData[0x8]];
        case 0x8:
          pbDstWritePtr[0x7] = gaPaletteColorLUT[pbLineBufSrcPixel[0x7]][pbTileData[0x7]];
        case 0x7:
          pbDstWritePtr[0x6] = gaPaletteColorLUT[pbLineBufSrcPixel[0x6]][pbTileData[0x6]];
        case 0x6:
          pbDstWritePtr[0x5] = gaPaletteColorLUT[pbLineBufSrcPixel[0x5]][pbTileData[0x5]];
        case 0x5:
          pbDstWritePtr[0x4] = gaPaletteColorLUT[pbLineBufSrcPixel[0x4]][pbTileData[0x4]];
        case 0x4:
          pbDstWritePtr[0x3] = gaPaletteColorLUT[pbLineBufSrcPixel[0x3]][pbTileData[0x3]];
        case 0x3:
          pbDstWritePtr[0x2] = gaPaletteColorLUT[pbLineBufSrcPixel[0x2]][pbTileData[0x2]];
        case 0x2:
          pbDstWritePtr[0x1] = gaPaletteColorLUT[pbLineBufSrcPixel[0x1]][pbTileData[0x1]];
        case 1:
          *pbDstWritePtr = gaPaletteColorLUT[*pbLineBufSrcPixel][*pbTileData];
        }
        pbDstWritePtr += nRunLength;
        pbTileData += nRunLength;
        pbLineBufRowPtr = (uint8_t (*)[32])(pbLineBufSrcPixel + nRunLength);
      }
    }
}

void __fastcall DrawGroundTileBasic(int32_t nClipOriginX, int32_t nScreenYStart, uint8_t * pbTileData, uint8_t * pbDstRow, uint8_t * pbPaletteRow, int32_t nRowCount) {
    uint8_t* pbDstPixel = pbDstRow;
    int iRow = 0;
    if (nRowCount <= 0) {
      return;
    }

    int nScreenY = nScreenYStart;
    do {
      int nGapPixels = *pbTileData++;
      int nPixelCount = *pbTileData++;
      if (!nGapPixels && !nPixelCount) {
        iRow++;
        nScreenY++;
        pbDstRow += gRenderBufferPitch;
        pbDstPixel = pbDstRow;
      } else {
        if (nScreenY >= gnMinTileScreenY) {
          return;
        }

        pbDstPixel += nGapPixels;
        if (nScreenY >= gnMinTileScreenY_b) {
          uint8_t* pbNextSrc = pbTileData + nPixelCount;
          uint8_t* pbNextDst = pbDstPixel + nPixelCount;
          int nScreenX = pbDstPixel - pbDstRow + nClipOriginX;
          int nClipLeft = gnTileClipLeft - nScreenX;
          nClipLeft = nClipLeft > 0 ? nClipLeft : 0;
          int nClipRight = gnTileClipRight - nScreenX;
          nClipRight = nClipRight > 0 ? nClipRight : 0;
          nClipRight = nClipRight < nPixelCount ? nClipRight : nPixelCount;
          int nLength = nClipRight - nClipLeft;
          if (nLength > 0) {
            pbDstPixel += nClipLeft;
            pbTileData += nClipLeft;
            switch (nLength) {
              case 32:
                pbDstPixel[31] = pbPaletteRow[pbTileData[31]];
              case 31:
                pbDstPixel[30] = pbPaletteRow[pbTileData[30]];
              case 30:
                pbDstPixel[29] = pbPaletteRow[pbTileData[29]];
              case 29:
                pbDstPixel[28] = pbPaletteRow[pbTileData[28]];
              case 28:
                pbDstPixel[27] = pbPaletteRow[pbTileData[27]];
              case 27:
                pbDstPixel[26] = pbPaletteRow[pbTileData[26]];
              case 26:
                pbDstPixel[25] = pbPaletteRow[pbTileData[25]];
              case 25:
                pbDstPixel[24] = pbPaletteRow[pbTileData[24]];
              case 24:
                pbDstPixel[23] = pbPaletteRow[pbTileData[23]];
              case 23:
                pbDstPixel[22] = pbPaletteRow[pbTileData[22]];
              case 22:
                pbDstPixel[21] = pbPaletteRow[pbTileData[21]];
              case 21:
                pbDstPixel[20] = pbPaletteRow[pbTileData[20]];
              case 20:
                pbDstPixel[19] = pbPaletteRow[pbTileData[19]];
              case 19:
                pbDstPixel[18] = pbPaletteRow[pbTileData[18]];
              case 18:
                pbDstPixel[17] = pbPaletteRow[pbTileData[17]];
              case 17:
                pbDstPixel[16] = pbPaletteRow[pbTileData[16]];
              case 16:
                pbDstPixel[15] = pbPaletteRow[pbTileData[15]];
              case 15:
                pbDstPixel[14] = pbPaletteRow[pbTileData[14]];
              case 14:
                pbDstPixel[13] = pbPaletteRow[pbTileData[13]];
              case 13:
                pbDstPixel[12] = pbPaletteRow[pbTileData[12]];
              case 12:
                pbDstPixel[11] = pbPaletteRow[pbTileData[11]];
              case 11:
                pbDstPixel[10] = pbPaletteRow[pbTileData[10]];
              case 10:
                pbDstPixel[9] = pbPaletteRow[pbTileData[9]];
              case 9:
                pbDstPixel[8] = pbPaletteRow[pbTileData[8]];
              case 8:
                pbDstPixel[7] = pbPaletteRow[pbTileData[7]];
              case 7:
                pbDstPixel[6] = pbPaletteRow[pbTileData[6]];
              case 6:
                pbDstPixel[5] = pbPaletteRow[pbTileData[5]];
              case 5:
                pbDstPixel[4] = pbPaletteRow[pbTileData[4]];
              case 4:
                pbDstPixel[3] = pbPaletteRow[pbTileData[3]];
              case 3:
                pbDstPixel[2] = pbPaletteRow[pbTileData[2]];
              case 2:
                pbDstPixel[1] = pbPaletteRow[pbTileData[1]];
              case 1:
                pbDstPixel[0] = pbPaletteRow[pbTileData[0]];
            }
          }

          pbTileData = pbNextSrc;
          pbDstPixel = pbNextDst;
        } else {
          pbDstPixel += nPixelCount;
          pbTileData += nPixelCount;
        }
      }
    } while (iRow < nRowCount);
}

void __fastcall DrawGroundTileWithPerspective(int32_t nClipOriginX, int32_t nScreenYStart, uint8_t * pbTileData, uint8_t * nDstRowBase, int32_t nLightAccumX, int32_t nLightStepX, int32_t nLightAccumY, int32_t nLightStepY, int32_t nRowCount, int32_t byShift) {
    uint8_t* pbDstPixel = nDstRowBase;
    uint8_t* pbLight = gpLineBufferTileArray[nLightAccumX >> D2_SHIFT_COUNT(byShift)][nLightAccumY >> D2_SHIFT_COUNT(byShift)];
    int iRow = 0;
    if (nRowCount <= 0) {
      return;
    }

    int nScreenY = nScreenYStart;
    do {
      int nGapPixels = *pbTileData++;
      int nPixelCount = *pbTileData++;
      if (!nGapPixels && !nPixelCount) {
        iRow++;
        nScreenY++;
        nDstRowBase += gRenderBufferPitch;
        pbDstPixel = nDstRowBase;
        nLightAccumX += nLightStepX;
        nLightAccumY += nLightStepY;
        pbLight = gpLineBufferTileArray[nLightAccumX >> D2_SHIFT_COUNT(byShift)][nLightAccumY >> D2_SHIFT_COUNT(byShift)];
      } else {
        if (nScreenY >= gnMinTileScreenY) {
          return;
        }

        pbDstPixel += nGapPixels;
        pbLight += nGapPixels;
        if (nScreenY >= gnMinTileScreenY_b) {
          uint8_t* pbNextSrc = pbTileData + nPixelCount;
          uint8_t* pbNextDst = pbDstPixel + nPixelCount;
          int nScreenX = pbDstPixel - nDstRowBase + nClipOriginX;
          int nClipLeft = gnTileClipLeft - nScreenX;
          nClipLeft = nClipLeft > 0 ? nClipLeft : 0;
          int nClipRight = gnTileClipRight - nScreenX;
          nClipRight = nClipRight > 0 ? nClipRight : 0;
          if (nClipRight >= nPixelCount) {
            nClipRight = nPixelCount;
          }

          int nLength = nClipRight - nClipLeft;
          if (nLength > 0) {
            pbDstPixel += nClipLeft;
            pbTileData += nClipLeft;
            switch (nLength) {
              case 32:
                pbDstPixel[31] = gaPaletteColorLUT[pbLight[31]][pbTileData[31]];
              case 31:
                pbDstPixel[30] = gaPaletteColorLUT[pbLight[30]][pbTileData[30]];
              case 30:
                pbDstPixel[29] = gaPaletteColorLUT[pbLight[29]][pbTileData[29]];
              case 29:
                pbDstPixel[28] = gaPaletteColorLUT[pbLight[28]][pbTileData[28]];
              case 28:
                pbDstPixel[27] = gaPaletteColorLUT[pbLight[27]][pbTileData[27]];
              case 27:
                pbDstPixel[26] = gaPaletteColorLUT[pbLight[26]][pbTileData[26]];
              case 26:
                pbDstPixel[25] = gaPaletteColorLUT[pbLight[25]][pbTileData[25]];
              case 25:
                pbDstPixel[24] = gaPaletteColorLUT[pbLight[24]][pbTileData[24]];
              case 24:
                pbDstPixel[23] = gaPaletteColorLUT[pbLight[23]][pbTileData[23]];
              case 23:
                pbDstPixel[22] = gaPaletteColorLUT[pbLight[22]][pbTileData[22]];
              case 22:
                pbDstPixel[21] = gaPaletteColorLUT[pbLight[21]][pbTileData[21]];
              case 21:
                pbDstPixel[20] = gaPaletteColorLUT[pbLight[20]][pbTileData[20]];
              case 20:
                pbDstPixel[19] = gaPaletteColorLUT[pbLight[19]][pbTileData[19]];
              case 19:
                pbDstPixel[18] = gaPaletteColorLUT[pbLight[18]][pbTileData[18]];
              case 18:
                pbDstPixel[17] = gaPaletteColorLUT[pbLight[17]][pbTileData[17]];
              case 17:
                pbDstPixel[16] = gaPaletteColorLUT[pbLight[16]][pbTileData[16]];
              case 16:
                pbDstPixel[15] = gaPaletteColorLUT[pbLight[15]][pbTileData[15]];
              case 15:
                pbDstPixel[14] = gaPaletteColorLUT[pbLight[14]][pbTileData[14]];
              case 14:
                pbDstPixel[13] = gaPaletteColorLUT[pbLight[13]][pbTileData[13]];
              case 13:
                pbDstPixel[12] = gaPaletteColorLUT[pbLight[12]][pbTileData[12]];
              case 12:
                pbDstPixel[11] = gaPaletteColorLUT[pbLight[11]][pbTileData[11]];
              case 11:
                pbDstPixel[10] = gaPaletteColorLUT[pbLight[10]][pbTileData[10]];
              case 10:
                pbDstPixel[9] = gaPaletteColorLUT[pbLight[9]][pbTileData[9]];
              case 9:
                pbDstPixel[8] = gaPaletteColorLUT[pbLight[8]][pbTileData[8]];
              case 8:
                pbDstPixel[7] = gaPaletteColorLUT[pbLight[7]][pbTileData[7]];
              case 7:
                pbDstPixel[6] = gaPaletteColorLUT[pbLight[6]][pbTileData[6]];
              case 6:
                pbDstPixel[5] = gaPaletteColorLUT[pbLight[5]][pbTileData[5]];
              case 5:
                pbDstPixel[4] = gaPaletteColorLUT[pbLight[4]][pbTileData[4]];
              case 4:
                pbDstPixel[3] = gaPaletteColorLUT[pbLight[3]][pbTileData[3]];
              case 3:
                pbDstPixel[2] = gaPaletteColorLUT[pbLight[2]][pbTileData[2]];
              case 2:
                pbDstPixel[1] = gaPaletteColorLUT[pbLight[1]][pbTileData[1]];
              case 1:
                pbDstPixel[0] = gaPaletteColorLUT[pbLight[0]][pbTileData[0]];
            }
          }

          pbTileData = pbNextSrc;
          pbDstPixel = pbNextDst;
          pbLight += nPixelCount;
        } else {
          pbDstPixel += nPixelCount;
          pbLight += nPixelCount;
          pbTileData += nPixelCount;
        }
      }
    } while (iRow < nRowCount);
}

void __stdcall InitLineBuffer() {
    for (int i = 0; i < (int)_countof(gpLineBufferTileArray); i++) {
      for (int j = 0; j < (int)_countof(gpLineBufferTileArray[0]); j++) {
        int nValue = i << 0x18;
        int nStep = ((j - i) << 0x18) >> 5;
        for (int k = 0; k < (int)_countof(gpLineBufferTileArray[0][0]); k++) {
          nValue = nValue <= 0 ? 0 : nValue;
          if (nValue >= 0x1f000000) {
            nValue = 0x1f000000;
          }

          gpLineBufferTileArray[i][j][k] = (uint8_t)(nValue >> 0x18);
          nValue += nStep;
        }

        if (nValue >> 0x18 != j) {
          Fog::Src::ErrorManager::UnrecoverableInternalErrorHalt("", Fog::Src::ErrorManager::GetInstructionPointer(), 0x285);
          exit(-1);
        }
      }
    }
}

void __fastcall FillYBufferFast(int32_t nScreenWidth, int32_t nScreenHeight) {
    int nLeft = 0;
    int nRight = nScreenWidth;
    const int nBottom = nScreenHeight - 0x2f;
    if (gnGfxOverlayMode == 1) {
      nRight -= nScreenWidth / 2;
    } else if (gnGfxOverlayMode == 2) {
      nLeft = nScreenWidth / 2;
    }

    gnTileClipBottom = nBottom;
    gnTileViewportXOffset = nLeft;
    gnTileInnerClipXMax_b = nLeft;
    gnTileClipLeft = nLeft;
    gnTileClipZMin = -0x10;
    gnTileClipXMin = nLeft - 0x20;
    gnTileClipZMax = nBottom - 0x10;
    gnTileInnerXMax = nRight;
    gnTileInnerClipZMin = 0;
    gnTileInnerClipXMax = nRight - 0x20;
    gnMinTileDrawY = -0x20;
    gnTileInnerClipYMin = nRight;
    gnTileClipYMin = nBottom;
    gnTileInnerClipYMinRow = 0;
    gnTileInnerClipXMin = nLeft - 0x20;
    gnTileInnerClipYMax = nBottom - 0x20;
    gnTileClipXMax = nRight - 0x20;
    gnMinTileScreenY_b = 0;
    gnTileClipRight = nRight;
    gnMinTileScreenY = nBottom;
}

} // namespace D2gfx::D2GFX

namespace D2gfx {

void __stdcall ClearYBuffer() {
    uint32_t nRowOffset = gRenderBufferPitch * -0x20;
    uint32_t* pRow = (uint32_t*)gaYBufferRowOffsets;
    do {
      int32_t nPitch = gRenderBufferPitch;
      *pRow = nRowOffset;
      pRow++;
      nRowOffset += nPitch;
    } while ((intptr_t)pRow < (intptr_t)((char*)&gaYBufferRowOffsets + sizeof(gaYBufferRowOffsets)));
}

void __fastcall DrawVisTile(uint8_t * pbTileData, int32_t nScreenX, int32_t nScreenY) {
    if (nScreenY < gnMinTileDrawY || nScreenY >= gnTileClipYMin || nScreenX < gnTileInnerClipXMin || nScreenX >= gnTileInnerClipYMin) {
      return;
    }

    if (!pRenderSurfaceBuffer) {
      Fog::Src::ErrorManager::UnrecoverableInternalErrorHalt("", Fog::Src::ErrorManager::GetInstructionPointer(), 0x2f4);
      exit(-1);
    }

    uint8_t* pbDstRow = gaYBufferRowOffsets[nScreenY + 0x20] + pRenderSurfaceBuffer + nScreenX;
    uint8_t* pbDstPixel = pbDstRow;
    if (nScreenY >= gnTileInnerClipYMinRow && nScreenY < gnTileInnerClipYMax && nScreenX >= gnTileInnerClipXMax_b && nScreenX < gnTileClipXMax) {
      int nRowsLeft = 0x20;
      while (nRowsLeft) {
        int nGapPixels = *pbTileData++;
        int nPixelCount = *pbTileData++;
        if (!nGapPixels && !nPixelCount) {
          nRowsLeft--;
          pbDstRow += gRenderBufferPitch;
          pbDstPixel = pbDstRow;
        } else {
          pbDstPixel += nGapPixels;
          memcpy(pbDstPixel, pbTileData, nPixelCount);
          pbDstPixel += nPixelCount;
          pbTileData += nPixelCount;
        }
      }
    } else {
      int iRow = 0;
      int nRowY = nScreenY;
      while (iRow < 0x20) {
        int nGapPixels = *pbTileData++;
        int nPixelCount = *pbTileData++;
        if (!nGapPixels && !nPixelCount) {
          iRow++;
          nRowY++;
          pbDstRow += gRenderBufferPitch;
          pbDstPixel = pbDstRow;
        } else {
          if (nRowY >= gnMinTileScreenY) {
            return;
          }

          pbDstPixel += nGapPixels;
          if (nRowY >= gnMinTileScreenY_b) {
            int nPosX = pbDstPixel - pbDstRow + nScreenX;
            int nClipLeft = gnTileClipLeft - nPosX;
            nClipLeft = nClipLeft > 0 ? nClipLeft : 0;
            int nClipRight = gnTileClipRight - nPosX;
            nClipRight = nClipRight > 0 ? nClipRight : 0;
            if (nClipRight >= nPixelCount) {
              nClipRight = nPixelCount;
            }

            int nLength = nClipRight - nClipLeft;
            if (nLength > 0) {
              memcpy(pbDstPixel + nClipLeft, pbTileData + nClipLeft, nLength);
            }

            pbTileData += nPixelCount;
            pbDstPixel += nPixelCount;
          } else {
            pbDstPixel += nPixelCount;
            pbTileData += nPixelCount;
          }
        }
      }
    }
}

void __fastcall DrawDrawWallTileWithLighting(uint8_t * nTileDataPtr, int32_t nScreenX, int32_t nScreenY, uint8_t nLightLevel) {
    if (!(nScreenY >= gnMinTileDrawY && nScreenY < gnTileClipYMin && nScreenX >= gnTileInnerClipXMin && nScreenX < gnTileInnerClipYMin)) {
      return;
    }

    uint8_t* pPaletteLUT = D2GFX::gaPaletteColorLUT[nLightLevel >> 3];
    uint8_t* pDst = pRenderSurfaceBuffer + (nScreenX + gaYBufferRowOffsets[nScreenY + 0x20]);
    if (!pRenderSurfaceBuffer) {
      Fog::Src::ErrorManager::UnrecoverableInternalErrorHalt("", Fog::Src::ErrorManager::GetInstructionPointer(), 0x373);
      exit(-1);
    }
    if (nScreenY >= gnTileInnerClipYMinRow && nScreenY < gnTileInnerClipYMax && nScreenX >= gnTileInnerClipXMax_b && nScreenX < gnTileClipXMax) {
      D2GFX::DrawWallTileBasic(nTileDataPtr, pDst, pPaletteLUT, 0x20);
      return;
    }

    D2GFX::DrawGroundTileBasic(nScreenX, nScreenY, nTileDataPtr, pDst, pPaletteLUT, 0x20);
}

// Stack-slot reuse: with perspective on, the low byte of the pCoords slot caches the first byte read through pCoords (tested against 0xf8).
void __fastcall DrawWallTile(uint8_t * pTileData, int32_t nScreenX, int32_t nScreenY, int32_t * pnLightCorners) {
    if (gbPerspectiveRenderEnabled) {
      uint8_t nLight = (uint8_t)pnLightCorners[0];
      if ((nLight & 0xf8) == 0xf8) {
        DrawVisTile(pTileData, nScreenX, nScreenY);
        return;
      }

      DrawDrawWallTileWithLighting(pTileData, nScreenX, nScreenY, nLight);
      return;
    }

    int nLightX = pnLightCorners[0] << 5;
    int nLightStepX = pnLightCorners[3] - pnLightCorners[0];
    int nLightY = pnLightCorners[1] << 5;
    int nLightStepY = pnLightCorners[2] - pnLightCorners[1];
    int nLightDelta = pnLightCorners[1] - pnLightCorners[0];
    int nAbsDelta = nLightDelta < 0 ? -nLightDelta : nLightDelta;
    int nAbsStepX = nLightStepX < 0 ? -nLightStepX : nLightStepX;
    int nAbsStepY = nLightStepY < 0 ? -nLightStepY : nLightStepY;
    if (!D2GFXRenderedData.bLowQuality && nAbsStepY + nAbsStepX + nAbsDelta >= 10) {
      if (nScreenY < gnMinTileDrawY || nScreenY >= gnTileClipYMin || nScreenX < gnTileInnerClipXMin || nScreenX >= gnTileInnerClipYMin) {
        return;
      }

      if (!pRenderSurfaceBuffer) {
        Fog::Src::ErrorManager::UnrecoverableInternalErrorHalt("", Fog::Src::ErrorManager::GetInstructionPointer(), 0x3be);
        exit(-1);
      }

      uint8_t* pbDstRow = gaYBufferRowOffsets[nScreenY + 0x20] + pRenderSurfaceBuffer + nScreenX;
      if (nScreenY >= gnTileInnerClipYMinRow && nScreenY < gnTileInnerClipYMax && nScreenX >= gnTileInnerClipXMax_b && nScreenX < gnTileClipXMax) {
        D2GFX::DrawWallTileWithPerspective(pTileData, pbDstRow, nLightX, nLightStepX, nLightY, nLightStepY, 0x20, 8);
      } else {
        D2GFX::DrawGroundTileWithPerspective(nScreenX, nScreenY, pTileData, pbDstRow, nLightX, nLightStepX, nLightY, nLightStepY, 0x20, 8);
      }

      return;
    }

    if ((nLightX >> 8) == 0x1f) {
      DrawVisTile(pTileData, nScreenX, nScreenY);
      return;
    }

    DrawDrawWallTileWithLighting(pTileData, nScreenX, nScreenY, (uint8_t)pnLightCorners[0]);
}

void __fastcall DrawBlendedVisTile(uint8_t * pTileData, int32_t nScreenX, int32_t nScreenY, uint8_t nAlpha) {
    uint8_t* nBlendTableBase;
    if (nAlpha >= 0xc0) {
      nBlendTableBase = gpPaletteBlendLookupTable[0];
    } else if (nAlpha >= 0x80) {
      nBlendTableBase = gpPaletteBlendLookupTable[1];
    } else if (nAlpha >= 0x40) {
      nBlendTableBase = gpPaletteBlendLookupTable[2];
    } else {
      return;
    }

    if (nScreenY < gnMinTileDrawY || nScreenY >= gnTileClipYMin || nScreenX < gnTileInnerClipXMin || nScreenX >= gnTileInnerClipYMin) {
      return;
    }
    if (!pRenderSurfaceBuffer) {
      Fog::Src::ErrorManager::UnrecoverableInternalErrorHalt("", Fog::Src::ErrorManager::GetInstructionPointer(), 0x3f8);
      exit(-1);
    }

    uint8_t* pRowDst = gaYBufferRowOffsets[nScreenY + 0x20] + pRenderSurfaceBuffer + nScreenX;
    uint8_t* pDst = pRowDst;
    if (nScreenY >= gnTileInnerClipYMinRow && nScreenY < gnTileInnerClipYMax && nScreenX >= gnTileInnerClipXMax_b && nScreenX < gnTileClipXMax) {
      int nRowsLeft = 0x20;
      while (nRowsLeft) {
        int nSkip = *pTileData++;
        int nRunLen = *pTileData++;
        if (!nSkip && !nRunLen) {
          --nRowsLeft;
          pRowDst += gRenderBufferPitch;
          pDst = pRowDst;
        } else {
          uint8_t* pRunEnd = pTileData + nRunLen;
          pDst += nSkip;
          while (pTileData < pRunEnd) {
            *pDst = nBlendTableBase[(*pDst << 8) + *pTileData++];
            ++pDst;
          }
        }
      }
    } else {
      int nRow = 0;
      int nRowY = nScreenY;
      while (nRow < 0x20) {
        int nSkip = *pTileData++;
        int nRunLen = *pTileData++;
        if (!nSkip && !nRunLen) {
          ++nRow;
          ++nRowY;
          pRowDst += gRenderBufferPitch;
          pDst = pRowDst;
        } else {
          if (nRowY >= gnMinTileScreenY) {
            return;
          }

          pDst += nSkip;
          if (nRowY >= gnMinTileScreenY_b) {
            uint8_t* pNextSrc = pTileData + nRunLen;
            int nColumn = pDst - pRowDst + nScreenX;
            uint8_t* pNextDst = pDst + nRunLen;
            // codegen-chosen: the column is never INT_MIN, which lets the negation fold as the original's
            D2_CHECKS_ASSUME_(nColumn != (int)0x80000000);
            nColumn = -nColumn;
            int nClipLeft = gnTileClipLeft + nColumn;
            nClipLeft = nClipLeft > 0 ? nClipLeft : 0;
            int nClipRight = gnTileClipRight + nColumn;
            nClipRight = nClipRight > 0 ? nClipRight : 0;
            if (nClipRight >= nRunLen) {
              nClipRight = nRunLen;
            }

            const int nVisible = nClipRight - nClipLeft;
            if (nVisible > 0) {
              pTileData += nClipLeft;
              uint8_t* pVisibleEnd = pTileData + nVisible;
              pDst += nClipLeft;
              while (pTileData < pVisibleEnd) {
                *pDst = nBlendTableBase[(*pDst << 8) + *pTileData];
                ++pTileData;
                ++pDst;
              }
            }

            pTileData = pNextSrc;
            pDst = pNextDst;
          } else {
            pDst += nRunLen;
            pTileData += nRunLen;
          }
        }
      }
    }
}

void __fastcall DrawRoofTile(uint8_t * pTileData, int32_t nScreenX, int32_t nScreenY, int * pCoords, uint8_t nAlpha) {
    uint8_t* pbBlendTable;
    if (nAlpha >= 0xc0) {
      pbBlendTable = gpPaletteBlendLookupTable[0];
    } else if (nAlpha >= 0x80) {
      pbBlendTable = gpPaletteBlendLookupTable[1];
    } else if (nAlpha >= 0x40) {
      pbBlendTable = gpPaletteBlendLookupTable[2];
    } else {
      return;
    }

    int nLightX = pCoords[0] << 5;
    int nLightStepX = pCoords[3] - pCoords[0];
    int nLightY = pCoords[1] << 5;
    int nLightStepY = pCoords[2] - pCoords[1];
    if (nScreenY < gnMinTileDrawY || nScreenY >= gnTileClipYMin || nScreenX < gnTileInnerClipXMin || nScreenX >= gnTileInnerClipYMin) {
      return;
    }

    if (!pRenderSurfaceBuffer) {
      Fog::Src::ErrorManager::UnrecoverableInternalErrorHalt("", Fog::Src::ErrorManager::GetInstructionPointer(), 0x48b);
      exit(-1);
    }

    uint8_t* pbDstRow = gaYBufferRowOffsets[nScreenY + 0x20] + pRenderSurfaceBuffer + nScreenX;
    uint8_t* pbDstPixel = pbDstRow;
    uint8_t* pbLight = D2GFX::gpLineBufferTileArray[nLightX >> 8][nLightY >> 8];
    if (nScreenY >= gnTileInnerClipYMinRow && nScreenY < gnTileInnerClipYMax && nScreenX >= gnTileInnerClipXMax_b && nScreenX < gnTileClipXMax) {
      int nRowsLeft = 0x20;
      while (nRowsLeft) {
        int nGapPixels = *pTileData++;
        int nPixelCount = *pTileData++;
        if (!nGapPixels && !nPixelCount) {
          nRowsLeft--;
          pbDstRow += gRenderBufferPitch;
          pbDstPixel = pbDstRow;
          nLightX += nLightStepX;
          nLightY += nLightStepY;
          pbLight = D2GFX::gpLineBufferTileArray[nLightX >> 8][nLightY >> 8];
        } else {
          pbDstPixel += nGapPixels;
          pbLight += nGapPixels;
          uint8_t* pbRunEnd = pTileData + nPixelCount;
          while (pTileData < pbRunEnd) {
            uint8_t nLit = D2GFX::gaPaletteColorLUT[*pbLight][*pTileData];
            pTileData++;
            *pbDstPixel = pbBlendTable[(nLit << 8) + *pbDstPixel];
            pbLight++;
            pbDstPixel++;
          }
        }
      }
    } else {
      int iRow = 0;
      int nRowY = nScreenY;
      while (iRow < 0x20) {
        int nGapPixels = *pTileData++;
        int nPixelCount = *pTileData++;
        if (!nGapPixels && !nPixelCount) {
          iRow++;
          nRowY++;
          pbDstRow += gRenderBufferPitch;
          pbDstPixel = pbDstRow;
          nLightX += nLightStepX;
          nLightY += nLightStepY;
          pbLight = D2GFX::gpLineBufferTileArray[nLightX >> 8][nLightY >> 8];
        } else {
          if (nRowY >= gnMinTileScreenY) {
            return;
          }

          pbDstPixel += nGapPixels;
          pbLight += nGapPixels;
          if (nRowY >= gnMinTileScreenY_b) {
            uint8_t* pbNextSrc = pTileData + nPixelCount;
            uint8_t* pbNextDst = pbDstPixel + nPixelCount;
            uint8_t* pbNextLight = pbLight + nPixelCount;
            int nPosX = pbDstPixel - pbDstRow + nScreenX;
            int nClipLeft = gnTileClipLeft - nPosX;
            nClipLeft = nClipLeft > 0 ? nClipLeft : 0;
            int nClipRight = gnTileClipRight - nPosX;
            nClipRight = nClipRight > 0 ? nClipRight : 0;
            if (nClipRight >= nPixelCount) {
              nClipRight = nPixelCount;
            }

            int nLength = nClipRight - nClipLeft;
            if (nLength > 0) {
              pTileData += nClipLeft;
              uint8_t* pbRunEnd = pTileData + nLength;
              pbDstPixel += nClipLeft;
              while (pTileData < pbRunEnd) {
                uint8_t nLit = D2GFX::gaPaletteColorLUT[*pbLight][*pTileData];
                pTileData++;
                *pbDstPixel = pbBlendTable[(nLit << 8) + *pbDstPixel];
                pbLight++;
                pbDstPixel++;
              }
            }

            pTileData = pbNextSrc;
            pbDstPixel = pbNextDst;
            pbLight = pbNextLight;
          } else {
            pbDstPixel += nPixelCount;
            pbLight += nPixelCount;
            pTileData += nPixelCount;
          }
        }
      }
    }
}

void __fastcall DrawGroundTileDispatch1(D2GroundSubTileStrc * pSubTile, uint8_t * pDst, uint8_t byLightVal) {
    if (pSubTile->wFormat & 4) {
      D2GFX::DrawWallTileBasic(pSubTile->pPixelData, pDst, D2GFX::gaPaletteColorLUT[byLightVal >> 3], 0xf);
      return;
    }

    D2GFX::DrawTileSimple(pSubTile->pPixelData, pDst, D2GFX::gaPaletteColorLUT[byLightVal >> 3]);
}

void __fastcall DrawGroundTileDispatch2(D2GroundSubTileStrc * nSubTilePtr, uint8_t * pDst, int * pLightCorners) {
    int nLightY = *pLightCorners << 4;
    int nDeltaX = pLightCorners[3] - *pLightCorners;
    int nLightX = pLightCorners[1] << 4;
    int nDeltaY = pLightCorners[2] - pLightCorners[1];
    if (nSubTilePtr->wFormat & 4) {
      D2GFX::DrawWallTileWithPerspective(nSubTilePtr->pPixelData, pDst, nLightY, nDeltaX, nLightX, nDeltaY, 0xf, 7);
      return;
    }

    D2GFX::DrawTileAdvanced(nSubTilePtr->pPixelData, pDst, nLightY, nDeltaX, nLightX, nDeltaY);
}

void __fastcall DrawGroundTileWithLight(D2GroundSubTileStrc * pSubTile, int32_t nScreenX, int32_t nScreenY, uint8_t * pDstBase, uint8_t nLightVal) {
    uint8_t* pPalette = D2GFX::gaPaletteColorLUT[nLightVal >> 3];
    if (pSubTile->wFormat & 4) {
      D2GFX::DrawGroundTileBasic(nScreenX, nScreenY, pSubTile->pPixelData, pDstBase, pPalette, 0xf);
      return;
    }

    int nStartRow = gnMinTileScreenY_b - nScreenY <= 0 ? 0 : gnMinTileScreenY_b - nScreenY;
    int nEndRow = gnMinTileScreenY - nScreenY < 0xf ? gnMinTileScreenY - nScreenY : 0xf;
    uint8_t* pDstRow = pDstBase + gRenderBufferPitch * nStartRow;
    for (int nRow = nStartRow; nRow < nEndRow; nRow++) {
      int nRowX = -(D2GFX::gaGroundTileRowOffsets[nRow] + nScreenX);
      uint8_t* pDst = pDstRow + D2GFX::gaGroundTileRowOffsets[nRow];
      uint8_t* pbSrc = pSubTile->pPixelData + D2GFX::gaGroundTileSrcPointers[nRow];
      int nClipLeft = gnTileClipLeft + nRowX;
      nClipLeft = nClipLeft <= 0 ? 0 : nClipLeft;
      int nClipRight = nRowX + gnTileClipRight;
      int nRowWidth = D2GFX::gaGroundTileRowWidths[nRow];
      nClipRight = nClipRight <= 0 ? 0 : nClipRight;
      int nCount = (nClipRight < nRowWidth ? nClipRight : nRowWidth) - nClipLeft;
      if (nCount > 0) {
        pbSrc += nClipLeft;
        pDst += nClipLeft;
        for (uint8_t* pbSrcEnd = pbSrc + nCount; pbSrc < pbSrcEnd; pbSrc++) {
          *pDst = pPalette[*pbSrc];
          pDst++;
        }
      }

      pDstRow += gRenderBufferPitch;
    }
}

void __fastcall DrawGroundTileWithPerspectiveLight(D2GroundSubTileStrc * pSubTile, int32_t nScreenX, int32_t nScreenY, uint8_t * pDstBase, int * pLightCorners) {
    int nLightX = *pLightCorners << 4;
    int nDeltaX = pLightCorners[3] - *pLightCorners;
    int nLightY = pLightCorners[1] << 4;
    int nDeltaY = pLightCorners[2] - pLightCorners[1];
    if (pSubTile->wFormat & 4) {
      D2GFX::DrawGroundTileWithPerspective(nScreenX, nScreenY, pSubTile->pPixelData, pDstBase, nLightX, nDeltaX, nLightY, nDeltaY, 0xf, 7);
      return;
    }

    int nStartRow = gnMinTileScreenY_b - nScreenY <= 0 ? 0 : gnMinTileScreenY_b - nScreenY;
    int nEndRow = gnMinTileScreenY - nScreenY < 0xf ? gnMinTileScreenY - nScreenY : 0xf;
    uint8_t* pDstRow = pDstBase + gRenderBufferPitch * nStartRow;
    for (int nRow = nStartRow; nRow < nEndRow; nRow++) {
      int nRowX = -(nScreenX + D2GFX::gaGroundTileRowOffsets[nRow]);
      uint8_t* pbLight = D2GFX::gpLineBufferTileArray[nLightX >> 7][nLightY >> 7] + D2GFX::gaGroundTileRowOffsets[nRow];
      uint8_t* pDst = pDstRow + D2GFX::gaGroundTileRowOffsets[nRow];
      uint8_t* pbSrc = pSubTile->pPixelData + D2GFX::gaGroundTileSrcPointers[nRow];
      int nClipLeft = gnTileClipLeft + nRowX;
      nClipLeft = nClipLeft <= 0 ? 0 : nClipLeft;
      int nClipRight = nRowX + gnTileClipRight;
      int nRowWidth = D2GFX::gaGroundTileRowWidths[nRow]; // steer-ok: the original reads the row width before clamping nClipRight at zero
      nClipRight = nClipRight <= 0 ? 0 : nClipRight;
      if (nClipRight >= nRowWidth) {
        nClipRight = nRowWidth;
      }

      int nCount = nClipRight - nClipLeft;
      if (nCount > 0) {
        pbSrc += nClipLeft;
        pDst += nClipLeft;
        for (uint8_t* pbSrcEnd = pbSrc + nCount; pbSrc < pbSrcEnd; pbSrc++) {
          *pDst = D2GFX::gaPaletteColorLUT[*pbLight][*pbSrc];
          pDst++;
          pbLight++;
        }
      }

      pDstRow += gRenderBufferPitch;
      nLightX += nDeltaX;
      nLightY += nDeltaY;
    }
}

static inline int D2GFX_AbsLightDelta(int nLight, int nOther) {
    const int nDelta = nLight - nOther;
    return nDelta < 0 ? -nDelta : nDelta;
}

// Renders a single ground tile at isometric coordinates with perspective lighting. Checks collision bounds and dispatches to perspective or flat-shaded path based on RenderMode and quality settings.
void __fastcall DrawGroundTile(D2TileLibraryEntryStrc * nTileBlockPtr, int32_t nScreenX, int32_t nScreenY, D2GfxLightExStrc * nLightTablePtr) {
    int nSubTileX = 0;
    uint8_t* pScreen = gRenderBufferPitch * nScreenY + pRenderSurfaceBuffer + nScreenX;
    for (int i = 0; i < nTileBlockPtr->nSubTiles; i++) {
      D2GroundSubTileStrc* pSubTile = &nTileBlockPtr->pSubTiles[i];
      uint8_t* pDst = pSubTile->nOffsetY * gRenderBufferPitch + pSubTile->nOffsetX + pScreen;
      if (!(pSubTile->wFormat & 1)) {
        continue;
      }

      nSubTileX = pSubTile->nOffsetX + nScreenX;
      const int nSubTileY = nScreenY + pSubTile->nOffsetY;
      if (nSubTileY < D2GFX::gnTileClipZMin || nSubTileY >= D2GFX::gnTileClipBottom || nSubTileX < D2GFX::gnTileClipXMin || nSubTileX >= D2GFX::gnTileInnerXMax) {
        continue;
      }

      int32_t aLightCorners[4];
      BOOL bFlatShaded = FALSE;
      uint8_t nLight = 0;
      if (gbPerspectiveRenderEnabled) {
        bFlatShaded = TRUE;
        nLight = nLightTablePtr[(pSubTile->nSubIdxHi + 1) * 8 + pSubTile->nSubIdxLo + 1].sLight.nIntensity;
      } else {
        const D2GfxLightExStrc* pCell = &nLightTablePtr[pSubTile->nSubIdxHi * 8 + pSubTile->nSubIdxLo];
        // nLightXY is the intensity at (X, Y) relative to pCell, with eight cells per row.
        D2GfxLightStrc tLeft = pCell[8].sLight;
        const int nLight01 = tLeft.nIntensity;
        const int nLight12 = pCell[17].sLight.nIntensity;
        const int nLight11 = pCell[9].sLight.nIntensity;
        const int nLight21 = pCell[10].sLight.nIntensity;
        const int nLight22 = pCell[18].sLight.nIntensity;

        const int nDiff1 = D2GFX_AbsLightDelta(nLight21, nLight11);
        const int nDiff2 = D2GFX_AbsLightDelta(nLight12, nLight11);
        const int nDiff3 = D2GFX_AbsLightDelta(nLight22, nLight21);
        if (D2GFXRenderedData.bLowQuality || nDiff3 + nDiff2 + nDiff1 < 10) {
          nLight = nLight11;
          bFlatShaded = TRUE;
        } else {
          // steer-ok: bind the promoted samples and sums so the four center lights stay live
          // across the quality test, as in the corner averages at 004f8cb2.
          tLeft = pCell[16].sLight;
          const int& nLight02 = tLeft.nIntensity;
          const int& nLight31 = pCell[11].sLight.nIntensity;
          const int& nLight32 = pCell[19].sLight.nIntensity;

          aLightCorners[0] = (nLight02 + pCell[17].sLight.nIntensity + nLight11 + nLight01) >> 2;
          aLightCorners[1] = (pCell[2].sLight.nIntensity + nLight21 + nLight11 + pCell[1].sLight.nIntensity) >> 2;

          // The right corner shares cell (1, 2) with the left and bottom corners.
          const int& nRightPair = nLight32 + nLight12;
          const int& nRightSum = nRightPair + nLight31 + nLight21;
          aLightCorners[2] = nRightSum >> 2;

          const int& nBottomPartial = pCell[26].sLight.nIntensity + nLight22 + pCell[25].sLight.nIntensity;
          const int& nBottomSum = nBottomPartial + nLight12;
          aLightCorners[3] = nBottomSum >> 2;
        }
      }

      if (nSubTileY >= D2GFX::gnTileInnerClipZMin && nSubTileY < D2GFX::gnTileClipZMax && nSubTileX >= D2GFX::gnTileViewportXOffset && nSubTileX < D2GFX::gnTileInnerClipXMax) {
        if (bFlatShaded) {
          DrawGroundTileDispatch1(pSubTile, pDst, nLight);
        } else {
          DrawGroundTileDispatch2(pSubTile, pDst, aLightCorners);
        }
      } else if (bFlatShaded) {
        DrawGroundTileWithLight(pSubTile, nSubTileX, nSubTileY, pDst, nLight);
      } else {
        DrawGroundTileWithPerspectiveLight(pSubTile, nSubTileX, nSubTileY, pDst, aLightCorners);
      }
    }
}

void __stdcall InitRenderFuncs() {
    D2GFX::InitLineBuffer();
    pRenderSurfaceBuffer = 0;
}

void Unknown1() {

}

// Redivivus: the state the blitters above draw with, for a renderer that records tiles
// (D2GfxHelperStrc::nfpGetTileState).
void __fastcall GetTileState(D2GfxTileStateStrc * pState) {
    pState->nClipLeft = gnTileClipLeft;
    pState->nClipTop = gnMinTileScreenY_b;
    pState->nClipRight = gnTileClipRight;
    pState->nClipBottom = gnMinTileScreenY;
    pState->bPerspective = (int)gbPerspectiveRenderEnabled;
    pState->bLowQuality = (int)D2GFXRenderedData.bLowQuality;
    pState->pLightTables = &D2GFX::gaPaletteColorLUT[0][0];
    pState->pLineBuffer = &D2GFX::gpLineBufferTileArray[0][0][0];
    pState->ppBlendTables = gpPaletteBlendLookupTable;
    pState->pGroundRowOffsets = D2GFX::gaGroundTileRowOffsets;
    pState->pGroundRowWidths = D2GFX::gaGroundTileRowWidths;
    pState->pGroundRowSources = D2GFX::gaGroundTileSrcPointers;
}

void __fastcall FillYBufferTable(void * ppvBits, int32_t nWidth, int32_t nHeight, int32_t a4) {
    // Static local variables (originally global data)
    static uint32_t fnFillYTableCookie = -0x1; D2_STATIC_GUARD(fnFillYTableCookie, "D2gfx::FillYBufferTable::fnFillYTableCookie");
    static unsigned int gnRenderSurfaceHeight; D2_STATIC_GUARD_BSS(gnRenderSurfaceHeight, "D2gfx::FillYBufferTable::gnRenderSurfaceHeight");
    static uint32_t gnFillYBufferCookie; D2_STATIC_GUARD_BSS(gnFillYBufferCookie, "D2gfx::FillYBufferTable::gnFillYBufferCookie");
    static uint32_t gnLastRenderBufferWidth; D2_STATIC_GUARD_BSS(gnLastRenderBufferWidth, "D2gfx::FillYBufferTable::gnLastRenderBufferWidth");

    pRenderSurfaceBuffer = (uint8_t*)ppvBits;
    gRenderBufferPitch = nWidth;
    gnRenderSurfaceHeight = nHeight;
    gnFillYBufferCookie = a4;
    if (nWidth != gnLastRenderBufferWidth) {
      gRenderBufferPitch = nWidth;
      gnLastRenderBufferWidth = nWidth;
      ClearYBuffer();
    }
    if (D2GFX::gnGfxOverlayMode == fnFillYTableCookie) {
      return;
    }

    D2GFX::FillYBufferFast(nWidth, nHeight);
}

} // namespace D2gfx

namespace D2gfx::D2GFX {

// Initializes color lookup tables for palette blending. Populates gPaletteBlendLookupTable (256x256 entries) by blending all combinations of source and destination palette indices. Used by rendering functions for alpha blending and color effects.
void __fastcall PaletteInitColorLookupTables(BYTE * * ppPaletteTable) {
    memcpy(gaPaletteBlendEntries, ppPaletteTable, sizeof(gaPaletteBlendEntries));
    gpPaletteBlendLookupTable = gaPaletteBlendEntries;
    for (int i = 0; i < (int)_countof(gaPaletteColorLUT); i++) {
      memcpy(gaPaletteColorLUT[i], gaPaletteBlendEntries[i + 3], sizeof(gaPaletteColorLUT[i]));
    }
}

} // namespace D2gfx::D2GFX
