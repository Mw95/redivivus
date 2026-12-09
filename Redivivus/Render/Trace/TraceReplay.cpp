// The replay: opens a renderer through D2gfx as the game does, then calls its table with each
// recorded call, the data rebuilt from the blobs. At each EndScene1 the frame is read back through
// the renderer's screenshot slot (GetBackBuffer), so every renderer is captured the same way, and
// written as a PNG, compared with a golden PNG, or both.
//
//   diablo2 --replay <trace> [--renderer uni|gpu] [--out <dir>] [--compare <dir>]
//           [--tolerance <0-255>] [--max-bad <fraction>] [--frames <first>-<last>] [--live [ms]]
//   diablo2 --synth-trace <trace>      a trace of synthetic sprites, tiles and primitives (TraceSynth.cpp)
//   diablo2 --trace-dump <trace>       the records, one a line
//
// Headless unless --live: SDL's dummy video driver (the offscreen one for the GPU renderer). With D2_RENDER_TRACE also set, the replay
// records what it replays (the recorder's own check: the two traces draw the same frames).
#include "Redivivus/Render/Trace/RenderTrace.h"
#include "Redivivus/Render/Trace/TraceFormat.h"
#if D2_BACKEND_SDL
#include "Redivivus/Render/Gpu/GpuRenderer.h"
#endif

#include <algorithm>
#include <cerrno>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <sys/stat.h>
#if defined(_WIN32)
#include <direct.h>
#endif
#include <unordered_map>

#include "Source/D2Client/D2GfxDataStrc.h"
#include "Source/D2Client/D2GfxSettingsStrc.h"
#include "Source/D2Common/D2TileLibraryEntryStrc.h"
#include "Source/D2CMP/D2CMP.h"
#include "Source/D2CMP/D2GfxCellNodeStrc.h"
#include "Source/D2Win/DC6.h"
#include "Source/D2Win/DC6Block.h"
#include "Source/Storm/3rdparty/zlib/uncompr.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wshorten-64-to-32"
#endif
#include "3rdparty/stb/stb_image_write.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace Redivivus::Render::Trace {

extern bool gbReplayWrap;
int SynthMain(const char * szPath);

namespace {

bool ReadFile(const char * szPath, std::vector<uint8_t> & out) {
    FILE * f = fopen(szPath, "rb");
    if (!f) {
        return false;
    }
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    out.resize(n > 0 ? (size_t)n : 0);
    size_t nRead = out.empty() ? 0 : fread(out.data(), 1, out.size(), f);
    fclose(f);
    return nRead == out.size();
}

// The trace's records, in order.
struct Record {
    uint8_t nOp;
    const uint8_t * pData;
    uint32_t nLen;
};

bool ParseTrace(const std::vector<uint8_t> & file, std::vector<Record> & records) {
    if (file.size() < 16 || memcmp(file.data(), kMagic, sizeof(kMagic))) {
        fprintf(stderr, "replay: not a render trace\n");
        return false;
    }
    uint32_t nVersion;
    memcpy(&nVersion, file.data() + 8, 4);
    if (nVersion != kVersion) {
        fprintf(stderr, "replay: trace version %u, this build reads %u\n", nVersion, kVersion);
        return false;
    }
    size_t i = 16;
    while (i + 5 <= file.size()) {
        Record r;
        r.nOp = file[i];
        memcpy(&r.nLen, &file[i + 1], 4);
        i += 5;
        if (i + r.nLen > file.size()) {
            fprintf(stderr, "replay: the trace ends inside a record (op %s); the rest is left out\n", OpName(r.nOp));
            break;
        }
        r.pData = file.data() + i;
        i += r.nLen;
        records.push_back(r);
    }
    return true;
}

// ---- what the blobs become ----

struct Blob {
    uint32_t nKind;
    const uint8_t * pData;
    uint32_t nSize;
};

struct Sprite {
    std::vector<uint8_t> mem; // DC6 header, one block pointer, the block, its RLE rows
    DC6 * pDC6 = nullptr;
    // The hardware renderers' per-frame texture record, which the game's loader hangs on the
    // block's nNextBlock (CELCMP_FixupPointersAndPrepare; CELCMP_GetDC6BlockPixelData reads it).
    D2GfxCellNodeStrc tCellNode = {};
};

struct Tile {
    D2TileLibraryEntryStrc tEntry;
    std::vector<D2GroundSubTileStrc> subTiles;
    std::vector<uint8_t> pixels;
};

// SPRITECACHE_AllocEntry takes a tile with an LRU node as loaded and moves the node to the front
// of a cache that is empty before the game starts: the node is never linked.
D2LRUCacheNodeStrc gTileNode;

class Replay {
public:
    std::unordered_map<uint64_t, Blob> blobs;
    std::unordered_map<uint64_t, std::unique_ptr<Sprite>> sprites;
    std::unordered_map<uint64_t, std::unique_ptr<Tile>> tiles;
    std::vector<uint8_t> tables[kPaletteTableCount];
    BYTE * apTables[kPaletteTableCount] = {};
    PALETTEENTRY aPalette[256];
    std::vector<uint8_t> scratch[3];

    int nRendererMode = 2;
    bool bLive = false;
    int nLiveDelayMs = 40;
    std::string outDir;
    std::string compareDir;
    bool bGpu = false;
    int nTolerance = 0;
    double fMaxBad = 0.0;
    long nFirstFrame = 0;
    long nLastFrame = -1;

    long nFrame = 0;
    long nFramesCompared = 0;
    long nFramesFailed = 0;
    long nFramesWritten = 0;
    bool bWindow = false;

    D2RendererFunctionsStrc * T = nullptr;

    const Blob * Find(uint64_t h, uint32_t nKind) {
        if (!h) {
            return nullptr;
        }
        auto it = blobs.find(h);
        if (it == blobs.end() || it->second.nKind != nKind) {
            fprintf(stderr, "replay: missing blob %016llx (kind %u)\n", (unsigned long long)h, nKind);
            return nullptr;
        }
        return &it->second;
    }

    // A blob's bytes in a buffer of its own for the call (a renderer may write to what it is given).
    BYTE * Scratch(int nSlot, const Blob * pBlob) {
        if (!pBlob) {
            return nullptr;
        }
        scratch[nSlot].assign(pBlob->pData, pBlob->pData + pBlob->nSize);
        return scratch[nSlot].data();
    }

    DC6 * GetSprite(uint64_t h) {
        auto it = sprites.find(h);
        if (it != sprites.end()) {
            return it->second->pDC6;
        }
        const Blob * pBlob = Find(h, BLOB_SPRITE);
        if (!pBlob || pBlob->nSize < kSpriteHeaderSize) {
            return nullptr;
        }
        Reader r(pBlob->pData, pBlob->nSize);
        int32_t nFlip = r.I32();
        int32_t nWidth = r.I32();
        int32_t nHeight = r.I32();
        int32_t nOffsetX = r.I32();
        int32_t nOffsetY = r.I32();
        uint32_t nRle = r.U32();
        const uint8_t * pRle = r.Bytes(nRle);
        if (!pRle) {
            return nullptr;
        }
        auto pSprite = std::make_unique<Sprite>();
        size_t nHead = sizeof(DC6) + sizeof(DC6Block *);
        pSprite->mem.assign(nHead + sizeof(DC6Block) + nRle + 3, 0xEE);
        DC6 * pDC6 = (DC6 *)pSprite->mem.data();
        memset(pDC6, 0, nHead);
        pDC6->nVersion = 6;
        pDC6->nFlags = 1;
        pDC6->nFormat = 0;
        pDC6->nDirections = 1;
        pDC6->nFrames = 1;
        DC6Block * pBlock = (DC6Block *)(pSprite->mem.data() + nHead);
        memset(pBlock, 0, sizeof(DC6Block));
        pBlock->nFlip = nFlip;
        pBlock->nWidth = nWidth;
        pBlock->nHeight = nHeight;
        pBlock->nOffsetX = nOffsetX;
        pBlock->nOffsetY = nOffsetY;
        pBlock->nAllocSize = (int)(sizeof(DC6Block) + nRle);
        pBlock->nLength = (int)nRle;
        memcpy(pBlock->data, pRle, nRle);
        pBlock->nNextBlock = (intptr_t)&pSprite->tCellNode;
        pDC6->pBlocks[0] = pBlock;
        pSprite->pDC6 = pDC6;
        sprites[h] = std::move(pSprite);
        return pDC6;
    }

    // The draw's sprite record: as WriteSprite wrote it. The renderer gets a record of its own per call.
    bool ReadSprite(Reader & r, D2GfxDataStrc & tData) {
        uint64_t h = r.U64();
        r.U64(); // the game's record address
        memset(&tData, 0, sizeof(tData));
        int32_t nFrameNumber = r.I32();
        tData.dwFlags = r.U8();
        tData.nComponentType = r.U8();
        tData.eUnitType = (eD2UnitType)r.I32();
        tData.nClassId = r.I32();
        tData.nMode = r.I32();
        int32_t nDirection = r.I32();
        tData.dwRenderFlags = r.U32();
        (void)nFrameNumber;
        (void)nDirection;
        // The rebuilt DC6 holds the one frame: frame 0 of direction 0.
        tData.nFrameNumber = 0;
        tData.nDirection = 0;
        tData.nFrameCount = 1;
        tData.bLoaded = 1;
        tData.pDC6 = GetSprite(h);
        return tData.pDC6 != nullptr;
    }

    D2TileLibraryEntryStrc * GetTile(uint64_t h) {
        auto it = tiles.find(h);
        if (it != tiles.end()) {
            return &it->second->tEntry;
        }
        const Blob * pBlob = Find(h, BLOB_TILE);
        if (!pBlob) {
            return nullptr;
        }
        Reader r(pBlob->pData, pBlob->nSize);
        auto pTile = std::make_unique<Tile>();
        D2TileLibraryEntryStrc & t = pTile->tEntry;
        memset(&t, 0, sizeof(t));
        t.nDirection = r.I32();
        t.nRoofHeight = r.U16();
        t.nFlags = (short)r.U16();
        t.nHeight = r.I32();
        t.nWidth = r.I32();
        t.nHeightToBottom = r.I32();
        t.nOrientation = r.I32();
        t.nIndex = r.I32();
        t.nSubIndex = r.I32();
        t.nFrame_Rarity = r.I32();
        t.transparentColorRGB24 = r.I32();
        r.Take(t.abSubTileFlags, sizeof(t.abSubTileFlags));
        t.field_0x41 = r.U8();
        t.nSubTiles = r.I32();
        if (t.nSubTiles < 0 || t.nSubTiles > 4096) {
            return nullptr;
        }
        pTile->subTiles.resize((size_t)t.nSubTiles);
        std::vector<size_t> offsets((size_t)t.nSubTiles);
        for (int i = 0; i < t.nSubTiles; i++) {
            D2GroundSubTileStrc & s = pTile->subTiles[(size_t)i];
            memset(&s, 0, sizeof(s));
            s.nOffsetX = (short)r.U16();
            s.nOffsetY = (short)r.U16();
            s.nSubIdxLo = r.U8();
            s.nSubIdxHi = r.U8();
            s.wFormat = r.U16();
            s.wDataLength = r.U16();
            s.field_0xc = r.U8();
            s.field_0xd = r.U8();
            s.wField0E = r.U16();
            uint32_t nPixels = r.U32();
            const uint8_t * pPixels = r.Bytes(nPixels);
            offsets[(size_t)i] = pTile->pixels.size();
            if (pPixels) {
                pTile->pixels.insert(pTile->pixels.end(), pPixels, pPixels + nPixels);
            }
        }
        if (!r.bOk) {
            fprintf(stderr, "replay: tile blob %016llx is short\n", (unsigned long long)h);
            return nullptr;
        }
        // Room past the last subtile: the blitters read whole rows.
        pTile->pixels.resize(pTile->pixels.size() + 1024, 0);
        for (int i = 0; i < t.nSubTiles; i++) {
            pTile->subTiles[(size_t)i].pPixelData = pTile->pixels.data() + offsets[(size_t)i];
        }
        t.pSubTiles = pTile->subTiles.data();
        t.nBlockDataSize = (int)pTile->pixels.size();
        t.szFilePath = (char *)"render-trace";
        t.pLruNode = &gTileNode;
        tiles[h] = std::move(pTile);
        return &tiles[h]->tEntry;
    }

    void SetTables(Reader & r) {
        bool bCall = r.U8() != 0;
        for (int i = 0; i < kPaletteTableCount; i++) {
            uint64_t h = r.U64();
            const Blob * pBlob = h ? Find(h, BLOB_TABLE) : nullptr;
            if (!pBlob) {
                apTables[i] = nullptr;
                continue;
            }
            // The tables keep their addresses: the renderer holds the pointers and reads the
            // contents as they change, as it does in the game.
            tables[i].resize(std::max<size_t>(tables[i].size(), PaletteTableSize(i)));
            memcpy(tables[i].data(), pBlob->pData, std::min<size_t>(pBlob->nSize, tables[i].size()));
            apTables[i] = tables[i].data();
        }
        if (bCall) {
            // D2gfx's wrapper: the slot, and D2gfx's own copy for its tile blitters.
            D2gfx::D2GFX::D2GFX_SetPaletteTable(apTables);
        }
    }

    void CreateWindow(int nResolution) {
        if (!bWindow && !D2gfx::D2GFX::GetHwnd()) {
            bWindow = D2gfx::D2GFX::D2GFX_CreateWindow(1, nResolution) != 0;
            if (!bWindow) {
                fprintf(stderr, "replay: the renderer could not open a window at resolution %d\n", nResolution);
            }
            return;
        }
        T->nfpCreateWindow(D2gfx::D2GFX::GetHwnd(), nResolution);
    }

    void PumpMessages() {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }

    bool CaptureFrame() {
        int nWidth = 0;
        int nHeight = 0;
        T->nfpGetScreenSize(&nWidth, &nHeight);
        if (nWidth <= 0 || nHeight <= 0) {
            fprintf(stderr, "replay: frame %ld: the renderer reports no screen size\n", nFrame);
            return false;
        }
        std::vector<uint8_t> rgb((size_t)nWidth * (size_t)nHeight * 3);
        if (!T->nfpGetBackBuffer(rgb.data())) {
            fprintf(stderr, "replay: frame %ld: the renderer gave no back buffer\n", nFrame);
            return false;
        }
        char szName[64];
        snprintf(szName, sizeof(szName), "frame_%05ld.png", nFrame);
        bool bOk = true;
        if (!outDir.empty()) {
            std::string path = outDir + "/" + szName;
            if (!stbi_write_png(path.c_str(), nWidth, nHeight, 3, rgb.data(), nWidth * 3)) {
                fprintf(stderr, "replay: cannot write %s\n", path.c_str());
                bOk = false;
            }
            nFramesWritten++;
        }
        if (!compareDir.empty()) {
            bOk = Compare(compareDir + "/" + szName, rgb, nWidth, nHeight) && bOk;
        }
        return bOk;
    }

    bool Compare(const std::string & path, const std::vector<uint8_t> & rgb, int nWidth, int nHeight);

    bool Run(const std::vector<Record> & records);
};

// The golden frames are PNGs this tool wrote: 8-bit RGB, not interlaced. Read back with the game's
// own zlib (Storm's) and the five PNG row filters.
uint32_t ReadBe32(const uint8_t * p) {
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | (uint32_t)p[3];
}

bool LoadPng(const std::string & path, std::vector<uint8_t> & rgb, int & nWidth, int & nHeight) {
    std::vector<uint8_t> file;
    static const uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (!ReadFile(path.c_str(), file) || file.size() < 8 || memcmp(file.data(), kSignature, 8)) {
        return false;
    }
    std::vector<uint8_t> idat;
    bool bHeader = false;
    for (size_t i = 8; i + 12 <= file.size();) {
        uint32_t nLen = ReadBe32(&file[i]);
        const uint8_t * pType = &file[i + 4];
        const uint8_t * pData = &file[i + 8];
        if (i + 12 + nLen > file.size()) {
            return false;
        }
        if (!memcmp(pType, "IHDR", 4) && nLen >= 13) {
            nWidth = (int)ReadBe32(pData);
            nHeight = (int)ReadBe32(pData + 4);
            // 8-bit truecolour, no interlace: what stbi_write_png writes for 3 components.
            if (pData[8] != 8 || pData[9] != 2 || pData[12] != 0) {
                fprintf(stderr, "compare: %s is not an 8-bit RGB PNG\n", path.c_str());
                return false;
            }
            bHeader = true;
        } else if (!memcmp(pType, "IDAT", 4)) {
            idat.insert(idat.end(), pData, pData + nLen);
        }
        i += 12 + nLen;
    }
    if (!bHeader || nWidth <= 0 || nHeight <= 0) {
        return false;
    }
    size_t nStride = (size_t)nWidth * 3;
    std::vector<uint8_t> raw((nStride + 1) * (size_t)nHeight);
    int nRawLen = (int)raw.size();
    if (Storm::_3rdparty::zlib::uncompr::uncompress(raw.data(), &nRawLen, idat.data(), (int)idat.size()) != 0 ||
        (size_t)nRawLen != raw.size()) {
        return false;
    }
    rgb.assign(nStride * (size_t)nHeight, 0);
    for (int y = 0; y < nHeight; y++) {
        uint8_t nFilter = raw[(size_t)y * (nStride + 1)];
        const uint8_t * pSrc = &raw[(size_t)y * (nStride + 1) + 1];
        uint8_t * pDst = &rgb[(size_t)y * nStride];
        const uint8_t * pUp = y ? pDst - nStride : nullptr;
        for (size_t x = 0; x < nStride; x++) {
            int a = x >= 3 ? pDst[x - 3] : 0;
            int b = pUp ? pUp[x] : 0;
            int c = (pUp && x >= 3) ? pUp[x - 3] : 0;
            int nPredict = 0;
            switch (nFilter) {
                case 1: nPredict = a; break;
                case 2: nPredict = b; break;
                case 3: nPredict = (a + b) >> 1; break;
                case 4: {
                    int p = a + b - c;
                    int pa = abs(p - a);
                    int pb = abs(p - b);
                    int pc = abs(p - c);
                    nPredict = (pa <= pb && pa <= pc) ? a : (pb <= pc ? b : c);
                    break;
                }
            }
            pDst[x] = (uint8_t)(pSrc[x] + nPredict);
        }
    }
    return true;
}

bool Replay::Compare(const std::string & path, const std::vector<uint8_t> & rgb, int nWidth, int nHeight) {
    nFramesCompared++;
    std::vector<uint8_t> golden;
    int nGoldenWidth = 0;
    int nGoldenHeight = 0;
    if (!LoadPng(path, golden, nGoldenWidth, nGoldenHeight)) {
        fprintf(stderr, "compare: frame %ld: no golden frame %s\n", nFrame, path.c_str());
        nFramesFailed++;
        return false;
    }
    if (nGoldenWidth != nWidth || nGoldenHeight != nHeight) {
        fprintf(stderr, "compare: frame %ld: %dx%d, the golden frame is %dx%d\n", nFrame, nWidth, nHeight, nGoldenWidth,
                nGoldenHeight);
        nFramesFailed++;
        return false;
    }
    size_t nPixels = (size_t)nWidth * (size_t)nHeight;
    size_t nBad = 0;
    int nMaxDiff = 0;
    for (size_t i = 0; i < nPixels; i++) {
        int nDiff = 0;
        for (int c = 0; c < 3; c++) {
            int d = abs((int)rgb[i * 3 + c] - (int)golden[i * 3 + c]);
            nDiff = d > nDiff ? d : nDiff;
        }
        nMaxDiff = nDiff > nMaxDiff ? nDiff : nMaxDiff;
        if (nDiff > nTolerance) {
            nBad++;
        }
    }
    double fBad = (double)nBad / (double)nPixels;
    bool bPass = fBad <= fMaxBad;
    if (!bPass) {
        nFramesFailed++;
    }
    fprintf(stderr, "compare: frame %ld: %s, %zu pixels beyond %d (%.4f%%), largest difference %d\n", nFrame,
            bPass ? "pass" : "FAIL", nBad, nTolerance, fBad * 100.0, nMaxDiff);
    return bPass;
}

// Calls DrawString's va_list form with the recorded text.
void CallDrawString(D2RendererFunctionsStrc * T, int nX, int nY, const char * szFormat, ...) {
    va_list va;
    va_start(va, szFormat);
    T->nfpDrawString(nX, nY, (char *)szFormat, va);
    va_end(va);
}

bool Replay::Run(const std::vector<Record> & records) {
    bool bFramesOk = true;
    bool bInFrameRange = nFirstFrame == 0;
    for (const Record & rec : records) {
        Reader r(rec.pData, rec.nLen);
        switch (rec.nOp) {
            case OP_BLOB: {
                uint64_t h = r.U64();
                uint32_t nKind = r.U32();
                blobs[h] = Blob{nKind, r.p, (uint32_t)(r.end - r.p)};
                break;
            }
            case OP_INFO: {
                // The client prepares some inputs for the renderer family it runs (Draw/dFloor.cpp,
                // the sprites' gamma): below mode 4 an 8x8 grid of light intensities per floor
                // tile and a gamma byte; from 4 a 6x6 grid of lit screen vertices and an RGB
                // light. A trace replays fully only on its own family.
                int nRecorded = (int)r.U32();
                r.U32();
                if ((nRecorded >= 4) != (nRendererMode >= 4)) {
                    fprintf(stderr,
                            "replay: the trace was recorded for renderer mode %d, a %s renderer; mode %d is a %s one: "
                            "floor tiles and sprite light will not match\n",
                            nRecorded, nRecorded >= 4 ? "hardware" : "software", nRendererMode,
                            nRendererMode >= 4 ? "hardware" : "software");
                }
                break;
            }
            case OP_SETTINGS: {
                D2GfxSettingsStrc * p = GetRendererSettings();
                int32_t a[kSettingsFields];
                for (int i = 0; i < kSettingsFields; i++) {
                    a[i] = r.I32();
                }
                if (p) {
                    p->bPerspectiveEnabled = a[0];
                    p->bPerspectiveCapable = a[1];
                    p->bLowQuality = a[2];
                    p->nGamma = a[3];
                    p->bVSync = bLive ? a[4] : 0;
                    p->bBlendedShadows = a[5];
                }
                break;
            }
            case OP_PALETTE_TABLES:
                SetTables(r);
                break;
            case OP_RELEASE:
            case OP_DESTROY_WINDOW:
                // The replay keeps its window: a trace that closes the renderer and opens it
                // again carries on in the same one.
                break;
            case OP_CREATE_WINDOW:
                CreateWindow(r.I32());
                break;
            case OP_END_CUTSCENE: {
                int nResolution = r.I32();
                int bRelease = r.I32();
                T->nfpEndCutScene(D2gfx::D2GFX::GetHwnd(), nResolution, bRelease);
                break;
            }
            case OP_BEGIN_SCENE: {
                int bClear = r.I32();
                int nRed = r.I32();
                int nGreen = r.I32();
                int nBlue = r.I32();
                bInFrameRange = nFrame >= nFirstFrame && (nLastFrame < 0 || nFrame <= nLastFrame);
                T->nfpBeginScene(bClear, (BYTE)nRed, (BYTE)nGreen, (BYTE)nBlue);
                break;
            }
            case OP_END_SCENE1:
                if (bInFrameRange && !CaptureFrame()) {
                    bFramesOk = false;
                }
                T->fpEndScene1();
                nFrame++;
                break;
            case OP_END_SCENE2:
                T->fpEndScene2();
                PumpMessages();
                if (bLive) {
                    Sleep((DWORD)nLiveDelayMs);
                }
                break;
            case OP_RESIZE_WINDOW:
                T->nfpResizeWindow(D2gfx::D2GFX::GetHwnd(), r.I32());
                break;
            case OP_GET_BACK_BUFFER:
                break;
            case OP_ACTIVATE_WINDOW:
                T->nfpActivateWindow(r.I32());
                break;
            case OP_SET_OPTION: {
                int nOption = r.I32();
                int64_t nValue = (int64_t)r.U64();
                T->nfpSetOption(nOption, (intptr_t)nValue);
                break;
            }
            case OP_BEGIN_CUTSCENE:
            case OP_PLAY_CUTSCENE:
            case OP_DECODE_SMACKER:
            case OP_PLAY_SMACKER:
            case OP_CLOSE_SMACKER:
                // The videos are the game's files: not replayed.
                break;
            case OP_UPDATE_SCALE_FACTOR:
                T->nfpUpdateScaleFactor(r.I32());
                break;
            case OP_SET_GAMMA:
                T->nfpSetGamma(r.I32());
                break;
            case OP_SET_PERSPECTIVE_SCALE: {
                int nX = r.I32();
                int nY = r.I32();
                T->nfpSetPerspectiveScale(nX, nY);
                break;
            }
            case OP_SET_DEFAULT_PERSPECTIVE_FACTOR:
                T->nfpSetDefaultPerspectiveFactor();
                break;
            case OP_SET_PALETTE: {
                const Blob * p = Find(r.U64(), BLOB_PALETTE);
                if (p && p->nSize >= sizeof(aPalette)) {
                    memcpy(aPalette, p->pData, sizeof(aPalette));
                    T->nfpSetPalette(aPalette);
                }
                break;
            }
            case OP_SET_GLOBAL_LIGHT: {
                int nR = r.I32();
                int nG = r.I32();
                int nB = r.I32();
                T->nfpSetGlobalLight(nR, nG, nB);
                break;
            }
            case OP_DRAW_GROUND_TILE: {
                D2TileLibraryEntryStrc * pTile = GetTile(r.U64());
                r.U64();
                BYTE * pLight = Scratch(0, Find(r.U64(), BLOB_LIGHT_GRID));
                int nX = r.I32();
                int nY = r.I32();
                int nWorldX = r.I32();
                int nWorldY = r.I32();
                BYTE nAlpha = r.U8();
                int nPanels = r.I32();
                r.U64();
                if (pTile) {
                    T->nfpDrawGroundTile(pTile, (D2GfxLightExStrc *)pLight, nX, nY, nWorldX, nWorldY, nAlpha, nPanels,
                                         nullptr);
                }
                break;
            }
            case OP_DRAW_PERSPECTIVE_IMAGE: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                DWORD dwGamma = r.U32();
                int nMode = r.I32();
                int nScreenMode = r.I32();
                BYTE * pRemap = Scratch(0, Find(r.U64(), BLOB_REMAP));
                if (bOk) {
                    T->nfpDrawPerspectiveImage(&tData, nX, nY, dwGamma, nMode, nScreenMode, pRemap);
                }
                break;
            }
            case OP_DRAW_IMAGE: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                DWORD dwGamma = r.U32();
                int nMode = r.I32();
                BYTE * pRemap = Scratch(0, Find(r.U64(), BLOB_REMAP));
                if (bOk) {
                    T->nfpDrawImage(&tData, nX, nY, dwGamma, nMode, pRemap);
                }
                break;
            }
            case OP_DRAW_SHIFTED_IMAGE: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                DWORD dwGamma = r.U32();
                int nMode = r.I32();
                int nShift = r.I32();
                if (bOk) {
                    T->nfpDrawShiftedImage(&tData, nX, nY, dwGamma, (DRAWMODE)nMode, (GLOBALPALLETE)nShift);
                }
                break;
            }
            case OP_DRAW_VERTICAL_CROP_IMAGE: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                int nSkip = r.I32();
                int nLines = r.I32();
                int nMode = r.I32();
                if (bOk) {
                    T->nfpDrawVerticalCropImage(&tData, nX, nY, nSkip, nLines, nMode);
                }
                break;
            }
            case OP_DRAW_SHADOW: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                if (bOk) {
                    T->nfpDrawShadow(&tData, nX, nY);
                }
                break;
            }
            case OP_DRAW_IMAGE_FAST: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                BYTE nIndex = r.U8();
                if (bOk) {
                    T->nfpDrawImageFast(&tData, nX, nY, nIndex);
                }
                break;
            }
            case OP_DRAW_CLIPPED_IMAGE: {
                D2GfxDataStrc tData;
                bool bOk = ReadSprite(r, tData);
                int nX = r.I32();
                int nY = r.I32();
                bool bRect = r.U8() != 0;
                int32_t aRect[4];
                for (int i = 0; i < 4; i++) {
                    aRect[i] = r.I32();
                }
                int nMode = r.I32();
                if (bOk) {
                    T->nfpDrawClippedImage(&tData, nX, nY, bRect ? aRect : nullptr, nMode);
                }
                break;
            }
            case OP_DRAW_WALL_TILE:
            case OP_DRAW_TRANS_WALL_TILE: {
                D2TileLibraryEntryStrc * pTile = GetTile(r.U64());
                r.U64();
                int nX = r.I32();
                int nY = r.I32();
                BYTE * pLight = Scratch(1, Find(r.U64(), BLOB_WALL_LIGHT));
                int nPanels = r.I32();
                int nAlpha = r.I32();
                if (pTile && rec.nOp == OP_DRAW_WALL_TILE) {
                    T->nfpDrawWallTile(pTile, nX, nY, (D2GfxLightStrc *)pLight, nPanels);
                } else if (pTile) {
                    T->nfpDrawTransWallTile(pTile, nX, nY, (D2GfxLightStrc *)pLight, nPanels, (BYTE)nAlpha);
                }
                break;
            }
            case OP_DRAW_SHADOW_TILE: {
                D2TileLibraryEntryStrc * pTile = GetTile(r.U64());
                r.U64();
                int nX = r.I32();
                int nY = r.I32();
                int nUnused = r.I32();
                int nPanels = r.I32();
                if (pTile) {
                    T->nfpDrawShadowTile(pTile, nX, nY, nUnused, nPanels);
                }
                break;
            }
            case OP_DRAW_RECT:
            case OP_DRAW_RECT_EX:
            case OP_DRAW_SOLID_RECT: {
                RECT tRect;
                tRect.left = r.I32();
                tRect.top = r.I32();
                tRect.right = r.I32();
                tRect.bottom = r.I32();
                BYTE nColor = (BYTE)r.I32();
                if (rec.nOp == OP_DRAW_RECT) {
                    T->nfpDrawRect(&tRect, nColor);
                } else if (rec.nOp == OP_DRAW_RECT_EX) {
                    T->nfpDrawRectEx(&tRect, nColor);
                } else {
                    T->nfpDrawSolidRect(&tRect, nColor);
                }
                break;
            }
            case OP_DRAW_SOLID_SQUARE: {
                POINT tCenter;
                tCenter.x = r.I32();
                tCenter.y = r.I32();
                BYTE nSize = (BYTE)r.I32();
                BYTE nColor = (BYTE)r.I32();
                T->nfpDrawSolidSquare(&tCenter, nSize, nColor);
                break;
            }
            case OP_DRAW_SOLID_RECT_EX: {
                int a[6];
                for (int & n : a) {
                    n = r.I32();
                }
                T->nfpDrawSolidRectEx(a[0], a[1], a[2], a[3], (BYTE)a[4], (DRAWMODE)a[5]);
                break;
            }
            case OP_DRAW_SOLID_RECT_ALPHA: {
                int a[6];
                for (int & n : a) {
                    n = r.I32();
                }
                T->nfpDrawSolidRectAlpha(a[0], a[1], a[2], a[3], (DWORD)a[4], (BYTE)a[5]);
                break;
            }
            case OP_DRAW_LINE: {
                int a[6];
                for (int & n : a) {
                    n = r.I32();
                }
                T->nfpDrawLine(a[0], a[1], a[2], a[3], (BYTE)a[4], (BYTE)a[5]);
                break;
            }
            case OP_CLEAR_SCREEN:
                T->nfpClearScreen(r.I32());
                break;
            case OP_DRAW_STRING: {
                int nX = r.I32();
                int nY = r.I32();
                std::string text = r.Str();
                // The renderers draw text with the game's fonts, which a replay has not loaded.
                if (getenv("D2_REPLAY_STRINGS")) {
                    CallDrawString(T, nX, nY, "%s", text.c_str());
                }
                break;
            }
            case OP_DRAW_LIGHT: {
                BYTE * pMap = Scratch(0, Find(r.U64(), BLOB_LIGHT_MAP));
                BYTE * pCells = Scratch(1, Find(r.U64(), BLOB_LIGHT_CELLS));
                int nX = r.I32();
                int nY = r.I32();
                T->nfpDrawLight((DWORD *)pMap, (DWORD *)pCells, nX, nY);
                break;
            }
            case OP_DEBUG_FILL_BACK_BUFFER:
                // A debug aid some renderers halt in (D2Uni's UniLens): not replayed.
                break;
            case OP_CLEAR_CACHES:
                T->nfpClearCaches();
                break;
            default:
                fprintf(stderr, "replay: unknown record op 0x%02x, skipped\n", rec.nOp);
                break;
        }
        if (!r.bOk) {
            fprintf(stderr, "replay: a %s record is shorter than its fields\n", OpName(rec.nOp));
        }
    }
    return bFramesOk;
}

int Dump(const char * szPath) {
    std::vector<uint8_t> file;
    std::vector<Record> records;
    if (!ReadFile(szPath, file) || !ParseTrace(file, records)) {
        fprintf(stderr, "trace-dump: cannot read %s\n", szPath);
        return 1;
    }
    long nFrame = 0;
    size_t nBlobBytes = 0;
    std::unordered_map<int, long> counts;
    for (const Record & rec : records) {
        counts[rec.nOp]++;
        if (rec.nOp == OP_BLOB) {
            nBlobBytes += rec.nLen;
        }
        if (rec.nOp == OP_END_SCENE1) {
            nFrame++;
        }
        if (getenv("D2_TRACE_DUMP_ALL")) {
            printf("%6ld %-24s %u bytes\n", nFrame, OpName(rec.nOp), rec.nLen);
        }
    }
    printf("%s: %zu records, %ld frames, %zu bytes of blobs\n", szPath, records.size(), nFrame, nBlobBytes);
    for (int nOp = 0; nOp < 256; nOp++) {
        auto it = counts.find(nOp);
        if (it != counts.end()) {
            printf("  %-24s %ld\n", OpName((uint8_t)nOp), it->second);
        }
    }
    return 0;
}

// setenv, which Windows spells _putenv_s.
void SetEnv(const char * szName, const char * szValue) {
#if defined(_WIN32)
    _putenv_s(szName, szValue);
#else
    setenv(szName, szValue, 1);
#endif
}

bool MakeDir(const std::string & dir) {
    if (dir.empty()) {
        return true;
    }
#if defined(_WIN32)
    int nResult = _mkdir(dir.c_str());
#else
    int nResult = mkdir(dir.c_str(), 0755);
#endif
    if (nResult == 0 || errno == EEXIST) {
        return true;
    }
    fprintf(stderr, "replay: cannot create %s\n", dir.c_str());
    return false;
}

int ReplayMain(int argc, char ** argv, const char * szTrace) {
    Replay replay;
    for (int i = 1; i < argc; i++) {
        std::string a = argv[i];
        auto next = [&]() -> const char * { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--renderer") {
            std::string r = next();
            replay.nRendererMode = 2;
            // The GPU renderer takes the software row (Redivivus/Render/Gpu); D2_GPU picks it.
            SetEnv("D2_GPU", r == "gpu" ? "1" : "0");
            replay.bGpu = r == "gpu";
        } else if (a == "--out") {
            replay.outDir = next();
        } else if (a == "--compare") {
            replay.compareDir = next();
        } else if (a == "--tolerance") {
            replay.nTolerance = atoi(next());
        } else if (a == "--max-bad") {
            replay.fMaxBad = atof(next());
        } else if (a == "--frames") {
            const char * s = next();
            char * pEnd = nullptr;
            replay.nFirstFrame = strtol(s, &pEnd, 10);
            replay.nLastFrame = (pEnd && *pEnd == '-') ? strtol(pEnd + 1, nullptr, 10) : replay.nFirstFrame;
        } else if (a == "--live") {
            replay.bLive = true;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                replay.nLiveDelayMs = atoi(next());
            }
        }
    }
    if (!MakeDir(replay.outDir)) {
        return 1;
    }

    std::vector<uint8_t> file;
    std::vector<Record> records;
    if (!ReadFile(szTrace, file)) {
        fprintf(stderr, "replay: cannot read %s\n", szTrace);
        return 1;
    }
    if (!ParseTrace(file, records)) {
        return 1;
    }

#if !defined(_WIN32)
    if (!replay.bLive && !getenv("SDL_VIDEODRIVER")) {
        // The dummy driver has no GPU surface support: the GPU renderer runs on the offscreen one.
        SetEnv("SDL_VIDEODRIVER", replay.bGpu ? "offscreen" : "dummy");
    }
#endif
    // On Windows the renderers draw into the real window D2gfx makes (Redivivus/Render/Host), so
    // the replay keeps SDL's own Windows driver and shows that window.

#if D2_BACKEND_SDL
    // D2gfx falls back to D2Uni when no GPU device can be made: say so rather than compare D2Uni.
    if (replay.bGpu && !Redivivus::Render::Gpu::IsAvailable()) {
        fprintf(stderr, "replay: no GPU device for the GPU renderer\n");
        return 3;
    }
#endif
    gbReplayWrap = true;
    if (!D2gfx::D2GFX::D2GFX_Initialize(GetModuleHandleA(nullptr), DefWindowProcA, (eD2RendererMode)replay.nRendererMode,
                                        1)) {
        fprintf(stderr, "replay: renderer %d did not initialise\n", replay.nRendererMode);
        return 1;
    }
    replay.T = GetWrappedRenderer();
    bool bOk = replay.Run(records);
    fprintf(stderr, "replay: %ld frames, %ld written, %ld compared, %ld failed\n", replay.nFrame, replay.nFramesWritten,
            replay.nFramesCompared, replay.nFramesFailed);
    return (bOk && replay.nFramesFailed == 0) ? 0 : 2;
}

} // namespace

int ToolMain(int argc, char ** argv) {
    for (int i = 1; i + 1 < argc; i++) {
        std::string a = argv[i];
        if (a == "--replay") {
            return ReplayMain(argc, argv, argv[i + 1]);
        }
        if (a == "--synth-trace") {
            return SynthMain(argv[i + 1]);
        }
        if (a == "--trace-dump") {
            return Dump(argv[i + 1]);
        }
    }
    return -1;
}

} // namespace Redivivus::Render::Trace
