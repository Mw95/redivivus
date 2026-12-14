// D2Uni's draws recorded for D2Gpu's compositor (Source/D2Gpu/Src/gpuComposite.h,
// docs/ios-port-plan.md stage 4.1b).
//
// D2_GPU_DRAW picks what happens to a frame (SDL back end, 8 bits, with a GPU device):
//   off (the default)  the software renderer draws, as before;
//   shadow             both: the software frame is presented, and the GPU's, made from the same
//                      starting frame, is read back and compared with it pixel for pixel; the
//                      differences are logged and counted (UniGpuShadowStats);
//   on                 only the GPU draws, and its frame is presented.
// Tiles are not recorded yet (step b2): a frame with tiles is left out of the comparison, and
// "on" is not for playing until they are.
//
// The recorder repeats the software blitters' own clipping (D2CMP CelCmp DrawCelFrame,
// DrawCelFrameFromGfxData, DrawCelFrameCentered), so a command touches exactly the pixels the
// blitter would, and composite.comp applies the same tables in the same order.
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include "Source/D2Uni/Src/uniInternal.h"

#include <stdlib.h>
#include <string.h>

#include <unordered_map>
#include <vector>

#include "Source/D2Gpu/Src/gpuComposite.h"
#include "Source/D2Win/DC6Block.h"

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

    // Shadow mode's counts.
    UniGpuShadowStats tStats;
    int nLogged = 0;
};

Recorder r;

uint64_t Hash(const void * p, size_t n, uint64_t h = 1469598103934665603ull) {
    const uint8_t * b = (const uint8_t *)p;
    size_t i = 0;
    for (; i + 8 <= n; i += 8) {
        uint64_t w;
        memcpy(&w, b + i, 8);
        h = (h ^ w) * 1099511628211ull;
        h ^= h >> 29;
    }
    for (; i < n; i++) {
        h = (h ^ b[i]) * 1099511628211ull;
    }
    return h;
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
void SyncTables() {
    uint64_t h = Hash(gapUniPaletteTables, sizeof(gapUniPaletteTables));
    for (int i = 0; i < 72; i++) {
        if (gapUniPaletteTables[i]) {
            h = Hash(gapUniPaletteTables[i], TableSize(i), h);
        }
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
uint32_t CelSource(DC6Block * pCel) {
    uint64_t nKey = Hash(pCel, offsetof(DC6Block, nAllocSize));
    nKey = Hash(pCel->data, (size_t)(pCel->nLength > 0 ? pCel->nLength : 0), nKey);
    uint32_t nSource = GpuSourceFind(nKey);
    if (nSource != kGpuNone) {
        return nSource;
    }
    const int nWidth = pCel->nWidth, nHeight = pCel->nHeight;
    r.aDecode.assign((size_t)nWidth * (size_t)nHeight, 0);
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
                r.aDecode[(size_t)nRow * nWidth + nX] = (uint16_t)(0x100 | p[i]);
            }
        }
        p += nToken;
    }
    return GpuSourceAdd(nKey, r.aDecode.data(), (uint32_t)r.aDecode.size());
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
    c.nSource = CelSource(pCel);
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
    c.nSource = CelSource(pCel);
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
    c.nSource = CelSource(pCel);
    c.nShift = c.nLight = kGpuNone;
    c.nBlend = TableOffset(pBlend, 0x10000);
    Push(c);
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
