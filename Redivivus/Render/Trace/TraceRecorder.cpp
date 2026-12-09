// The recorder: a renderer table whose slots write each call to the trace, then call the
// renderer D2gfx chose. D2_RENDER_TRACE=<file> turns it on; D2_RENDER_TRACE_START=<n> starts at
// the n-th frame (0 by default), D2_RENDER_TRACE_FRAMES=<n> stops after n frames (all by default).
// A frame is a BeginScene up to its EndScene1.
//
// The renderer's state set before the first recorded frame (the window, the palette and its
// tables, the settings, the light, the gamma) is written as calls when recording starts, so a
// trace started mid-game replays on its own.
#include "Redivivus/Render/Trace/RenderTrace.h"
#include "Redivivus/Render/Trace/TraceFormat.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <unordered_set>

#include "Source/D2Client/D2GfxDataStrc.h"
#include "Source/D2Client/D2GfxSettingsStrc.h"
#include "Source/D2Common/D2TileLibraryEntryStrc.h"
#include "Source/D2CMP/D2CMP.h"
#include "Source/D2CMP/Src/FastCmp.h"
#include "Source/D2CMP/Src/SpriteCache.h"
#include "Source/D2Win/DC6.h"
#include "Source/D2Win/DC6Block.h"

namespace Redivivus::Render::Trace {

namespace {

D2RendererFunctionsStrc gInner;
D2RendererFunctionsStrc gWrapped;
bool gbWrapped;

// What the renderer holds, kept whether or not a trace is being written, for the state a trace
// opens with.
struct RendererState {
    int nRendererMode = 0;
    BOOL bWindowed = 0;
    bool bWindow = false;
    int nResolution = 0;
    bool bPalette = false;
    PALETTEENTRY aPalette[256];
    bool bTables = false;
    BYTE * apTables[kPaletteTableCount];
    uint64_t anTableHash[kPaletteTableCount];
    D2GfxSettingsStrc * pSettings = nullptr;
    int32_t anSettings[kSettingsFields];
    bool bLight = false;
    int anLight[3];
    bool bGamma = false;
    int nGamma = 0;
    bool bScale = false;
    int nScale = 0;
    bool bPerspectiveScale = false;
    int anPerspectiveScale[2];
    std::map<int, int64_t> mOptions;
} gState;

// The trace being written.
FILE * gpFile;
bool gbConfigured;
bool gbRecording;
bool gbDone;
long gnStartFrame;
long gnFrameLimit = -1;
long gnFrame;         // BeginScenes seen
long gnFramesWritten; // EndScene1s written
std::unordered_set<uint64_t> gEmitted;

void Configure() {
    if (gbConfigured) {
        return;
    }
    gbConfigured = true;
    const char * szPath = getenv("D2_RENDER_TRACE");
    if (!szPath || !*szPath) {
        gbDone = true;
        return;
    }
    if (const char * s = getenv("D2_RENDER_TRACE_START")) {
        gnStartFrame = strtol(s, nullptr, 10);
    }
    if (const char * s = getenv("D2_RENDER_TRACE_FRAMES")) {
        gnFrameLimit = strtol(s, nullptr, 10);
    }
    gpFile = fopen(szPath, "wb");
    if (!gpFile) {
        fprintf(stderr, "render trace: cannot write %s\n", szPath);
        gbDone = true;
        return;
    }
    fwrite(kMagic, 1, sizeof(kMagic), gpFile);
    uint32_t aHeader[2] = {kVersion, 0};
    fwrite(aHeader, 4, 2, gpFile);
    fprintf(stderr, "render trace: writing %s\n", szPath);
}

void Emit(uint8_t nOp, const Writer & w) {
    if (!gpFile) {
        return;
    }
    uint32_t nLen = (uint32_t)w.b.size();
    fputc(nOp, gpFile);
    fwrite(&nLen, 4, 1, gpFile);
    if (nLen) {
        fwrite(w.b.data(), 1, nLen, gpFile);
    }
}

void EmitEmpty(uint8_t nOp) {
    Writer w;
    Emit(nOp, w);
}

uint64_t Blob(BlobKind eKind, const void * pData, size_t nSize) {
    uint64_t h = HashBytes(pData, nSize, eKind);
    if (gEmitted.insert(h).second) {
        Writer w;
        w.U64(h);
        w.U32(eKind);
        w.Raw(pData, nSize);
        Emit(OP_BLOB, w);
    }
    return h;
}

// A sprite's current frame, after the sprite cache has put it in pDC6Block.
uint64_t SpriteBlob(D2GfxDataStrc * pData) {
    DC6Block * pBlock = pData->pDC6Block;
    if (!pBlock) {
        return 0;
    }
    uint8_t * pRle = (uint8_t *)pBlock->data;
    uint32_t nRle = (uint32_t)(D2CMP::SRC::FastCmp::FASTCMP_SkipRLERows(pRle, pBlock->nHeight) - pRle);
    Writer w;
    w.I32(pBlock->nFlip);
    w.I32(pBlock->nWidth);
    w.I32(pBlock->nHeight);
    w.I32(pBlock->nOffsetX);
    w.I32(pBlock->nOffsetY);
    w.U32(nRle);
    w.Raw(pRle, nRle);
    return Blob(BLOB_SPRITE, w.b.data(), w.b.size());
}

// The draw's sprite: the frame blob, then the record's fields that are not pointers, then the
// record's address as an identity (the same sprite instance across frames).
bool WriteSprite(Writer & w, D2GfxDataStrc * pData) {
    if (!pData || !D2CMP::SRC::SpriteCache::SPRITECACHE_GetOrLoadSprite(pData, 0, 1)) {
        return false;
    }
    uint64_t h = SpriteBlob(pData);
    if (!h) {
        return false;
    }
    w.U64(h);
    w.U64((uint64_t)(uintptr_t)pData);
    w.I32(pData->nFrameNumber);
    w.U8(pData->dwFlags);
    w.U8(pData->nComponentType);
    w.I32((int32_t)pData->eUnitType);
    w.I32(pData->nClassId);
    w.I32(pData->nMode);
    w.I32(pData->nDirection);
    w.U32(pData->dwRenderFlags);
    return true;
}

uint64_t TileBlob(D2TileLibraryEntryStrc * pTile) {
    Writer w;
    w.I32(pTile->nDirection);
    w.U16(pTile->nRoofHeight);
    w.U16((uint16_t)pTile->nFlags);
    w.I32(pTile->nHeight);
    w.I32(pTile->nWidth);
    w.I32(pTile->nHeightToBottom);
    w.I32(pTile->nOrientation);
    w.I32(pTile->nIndex);
    w.I32(pTile->nSubIndex);
    w.I32(pTile->nFrame_Rarity);
    w.I32(pTile->transparentColorRGB24);
    w.Raw(pTile->abSubTileFlags, sizeof(pTile->abSubTileFlags));
    w.U8(pTile->field_0x41);
    w.I32(pTile->nSubTiles);
    for (int i = 0; i < pTile->nSubTiles; i++) {
        const D2GroundSubTileStrc & s = pTile->pSubTiles[i];
        w.U16((uint16_t)s.nOffsetX);
        w.U16((uint16_t)s.nOffsetY);
        w.U8(s.nSubIdxLo);
        w.U8(s.nSubIdxHi);
        w.U16(s.wFormat);
        w.U16(s.wDataLength);
        w.U8(s.field_0xc);
        w.U8(s.field_0xd);
        w.U16(s.wField0E);
        uint32_t nPixels = s.pPixelData ? s.wDataLength : 0;
        w.U32(nPixels);
        w.Raw(s.pPixelData, nPixels);
    }
    return Blob(BLOB_TILE, w.b.data(), w.b.size());
}

bool WriteTile(Writer & w, D2TileLibraryEntryStrc * pTile) {
    if (!pTile || !D2CMP::SRC::SpriteCache::SPRITECACHE_AllocEntry(pTile, 1, 0) || !pTile->pSubTiles) {
        return false;
    }
    w.U64(TileBlob(pTile));
    w.U64((uint64_t)(uintptr_t)pTile);
    return true;
}

uint64_t OptionalBlob(BlobKind eKind, const void * p, size_t n) {
    return p ? Blob(eKind, p, n) : 0;
}

void HashTables() {
    for (int i = 0; i < kPaletteTableCount; i++) {
        gState.anTableHash[i] = gState.apTables[i] ? HashBytes(gState.apTables[i], PaletteTableSize(i), BLOB_TABLE) : 0;
    }
}

void EmitTables(bool bCall) {
    Writer w;
    w.U8(bCall ? 1 : 0);
    for (int i = 0; i < kPaletteTableCount; i++) {
        w.U64(gState.apTables[i] ? Blob(BLOB_TABLE, gState.apTables[i], PaletteTableSize(i)) : 0);
    }
    Emit(OP_PALETTE_TABLES, w);
}

void ReadSettings(int32_t * pOut) {
    const D2GfxSettingsStrc * p = gState.pSettings;
    pOut[0] = p->bPerspectiveEnabled;
    pOut[1] = p->bPerspectiveCapable;
    pOut[2] = p->bLowQuality;
    pOut[3] = p->nGamma;
    pOut[4] = p->bVSync;
    pOut[5] = p->bBlendedShadows;
}

void EmitSettings() {
    Writer w;
    for (int i = 0; i < kSettingsFields; i++) {
        w.I32(gState.anSettings[i]);
    }
    Emit(OP_SETTINGS, w);
}

// Before each BeginScene: what changed behind the renderer's back (the tables' contents, the
// settings record).
void CheckIndirectState() {
    if (gState.bTables) {
        uint64_t anOld[kPaletteTableCount];
        memcpy(anOld, gState.anTableHash, sizeof(anOld));
        HashTables();
        if (gbRecording && memcmp(anOld, gState.anTableHash, sizeof(anOld))) {
            EmitTables(false);
        }
    }
    if (gState.pSettings) {
        int32_t an[kSettingsFields];
        ReadSettings(an);
        if (memcmp(an, gState.anSettings, sizeof(an))) {
            memcpy(gState.anSettings, an, sizeof(an));
            if (gbRecording) {
                EmitSettings();
            }
        }
    }
}

void EmitInt(uint8_t nOp, std::initializer_list<int32_t> an) {
    Writer w;
    for (int32_t n : an) {
        w.I32(n);
    }
    Emit(nOp, w);
}

void EmitOption(int nOption, int64_t nValue) {
    Writer w;
    w.I32(nOption);
    w.U64((uint64_t)nValue);
    Emit(OP_SET_OPTION, w);
}

void EmitPalette() {
    Writer w;
    w.U64(Blob(BLOB_PALETTE, gState.aPalette, sizeof(gState.aPalette)));
    Emit(OP_SET_PALETTE, w);
}

void StartRecording() {
    gbRecording = true;
    if (gState.pSettings) {
        ReadSettings(gState.anSettings);
    }
    Writer w;
    w.U32((uint32_t)gState.nRendererMode);
    w.U32((uint32_t)gState.bWindowed);
    Emit(OP_INFO, w);
    for (auto & [nOption, nValue] : gState.mOptions) {
        EmitOption(nOption, nValue);
    }
    if (gState.bWindow) {
        EmitInt(OP_CREATE_WINDOW, {gState.nResolution});
    }
    if (gState.pSettings) {
        EmitSettings();
    }
    if (gState.bScale) {
        EmitInt(OP_UPDATE_SCALE_FACTOR, {gState.nScale});
    }
    if (gState.bPerspectiveScale) {
        EmitInt(OP_SET_PERSPECTIVE_SCALE, {gState.anPerspectiveScale[0], gState.anPerspectiveScale[1]});
    }
    if (gState.bGamma) {
        EmitInt(OP_SET_GAMMA, {gState.nGamma});
    }
    if (gState.bPalette) {
        EmitPalette();
    }
    if (gState.bTables) {
        EmitTables(true);
    }
    if (gState.bLight) {
        EmitInt(OP_SET_GLOBAL_LIGHT, {gState.anLight[0], gState.anLight[1], gState.anLight[2]});
    }
}

void StopRecording() {
    gbRecording = false;
    gbDone = true;
    if (gpFile) {
        fclose(gpFile);
        gpFile = nullptr;
        fprintf(stderr, "render trace: %ld frames written\n", gnFramesWritten);
    }
}

void AtExit() {
    if (gpFile) {
        fflush(gpFile);
        fclose(gpFile);
        gpFile = nullptr;
    }
}

// ---- the slots ----

BOOL __fastcall TInitialize(HINSTANCE hInstance) {
    return gInner.nfpInitialize(hInstance);
}

BOOL __fastcall TInitPerspective(D2GfxSettingsStrc * pSettings, ::D2GfxHelperStrc * pHelpers) {
    gState.pSettings = pSettings;
    if (pSettings) {
        ReadSettings(gState.anSettings);
    }
    return gInner.nfpInitPerspective(pSettings, pHelpers);
}

BOOL __fastcall TRelease() {
    if (gbRecording) {
        EmitEmpty(OP_RELEASE);
    }
    return gInner.nfpRelease();
}

BOOL __fastcall TCreateWindow(HWND hWnd, int nResolution) {
    gState.bWindow = true;
    gState.nResolution = nResolution;
    if (gbRecording) {
        EmitInt(OP_CREATE_WINDOW, {nResolution});
    }
    return gInner.nfpCreateWindow(hWnd, nResolution);
}

BOOL __stdcall TDestroyWindow() {
    gState.bWindow = false;
    if (gbRecording) {
        EmitEmpty(OP_DESTROY_WINDOW);
    }
    return gInner.nfpDestroyWindow();
}

void __fastcall TEndCutScene(HWND hWnd, int nResolution, int bRelease) {
    gState.nResolution = nResolution;
    if (gbRecording) {
        EmitInt(OP_END_CUTSCENE, {nResolution, bRelease});
    }
    gInner.nfpEndCutScene(hWnd, nResolution, bRelease);
}

BOOL __fastcall TBeginScene(BOOL bClear, BYTE nRed, BYTE nGreen, BYTE nBlue) {
    Configure();
    if (!gbDone && !gbRecording && gnFrame >= gnStartFrame) {
        HashTables();
        StartRecording();
    } else {
        CheckIndirectState();
    }
    gnFrame++;
    if (gbRecording) {
        EmitInt(OP_BEGIN_SCENE, {bClear, nRed, nGreen, nBlue});
    }
    return gInner.nfpBeginScene(bClear, nRed, nGreen, nBlue);
}

BOOL __fastcall TEndScene1() {
    if (gbRecording) {
        EmitEmpty(OP_END_SCENE1);
        gnFramesWritten++;
        fflush(gpFile);
    }
    BOOL bResult = gInner.fpEndScene1();
    if (gbRecording && gnFrameLimit >= 0 && gnFramesWritten >= gnFrameLimit) {
        StopRecording();
    }
    return bResult;
}

BOOL __fastcall TEndScene2() {
    if (gbRecording) {
        EmitEmpty(OP_END_SCENE2);
    }
    return gInner.fpEndScene2();
}

BOOL __fastcall TResizeWindow(HWND hWnd, BOOL nResolution) {
    gState.nResolution = nResolution;
    if (gbRecording) {
        EmitInt(OP_RESIZE_WINDOW, {nResolution});
    }
    return gInner.nfpResizeWindow(hWnd, nResolution);
}

BOOL __fastcall TGetBackBuffer(BYTE * pBuffer) {
    if (gbRecording) {
        EmitEmpty(OP_GET_BACK_BUFFER);
    }
    return gInner.nfpGetBackBuffer(pBuffer);
}

BOOL __fastcall TActivateWindow(BOOL bActive) {
    if (gbRecording) {
        EmitInt(OP_ACTIVATE_WINDOW, {bActive});
    }
    return gInner.nfpActivateWindow(bActive);
}

// Options 0-3 and 10 pass or return a pointer (a device, a display mode, the in-scene flag):
// they are passed on and not written.
bool IsValueOption(int nOption) {
    return !(nOption >= 0 && nOption <= 3) && nOption != 10;
}

BOOL __fastcall TSetOption(int nOption, intptr_t nValue) {
    if (IsValueOption(nOption)) {
        gState.mOptions[nOption] = (int64_t)nValue;
        if (gbRecording) {
            EmitOption(nOption, (int64_t)nValue);
        }
    }
    return gInner.nfpSetOption(nOption, nValue);
}

// The cutscenes play from the game's files: written as markers, not replayed.
BOOL __stdcall TBeginCutScene() {
    if (gbRecording) {
        EmitEmpty(OP_BEGIN_CUTSCENE);
    }
    return gInner.nfpBeginCutScene();
}

void __fastcall TPlayCutScene(char * szFile, int nResolution, fnBinkFrameCallback pfnFrame) {
    if (gbRecording) {
        Writer w;
        w.Str(szFile ? szFile : "");
        w.I32(nResolution);
        Emit(OP_PLAY_CUTSCENE, w);
    }
    gInner.nfpPlayCutScene(szFile, nResolution, pfnFrame);
}

BOOL __fastcall TCheckCutScene() {
    return gInner.nfpCheckCutScene();
}

void __fastcall TDecodeSmacker(char * szFile, D2SmackerContextStrc * pContext, int nMode) {
    if (gbRecording) {
        Writer w;
        w.Str(szFile ? szFile : "");
        w.I32(nMode);
        Emit(OP_DECODE_SMACKER, w);
    }
    gInner.nfpDecodeSmacker(szFile, pContext, nMode);
}

void __fastcall TPlayerSmacker(D2SmackerContextStrc * pContext) {
    if (gbRecording) {
        EmitEmpty(OP_PLAY_SMACKER);
    }
    gInner.nfpPlayerSmacker(pContext);
}

void __fastcall TCloseSmacker(D2SmackerContextStrc * pContext) {
    if (gbRecording) {
        EmitEmpty(OP_CLOSE_SMACKER);
    }
    gInner.nfpCloseSmacker(pContext);
}

int * __fastcall TGetRenderStatistics() {
    return gInner.nfpGetRenderStatistics();
}

int __fastcall TGetScreenSize(int * pWidth, int * pHeight) {
    return gInner.nfpGetScreenSize(pWidth, pHeight);
}

void __fastcall TUpdateScaleFactor(int nScale) {
    gState.bScale = true;
    gState.nScale = nScale;
    if (gbRecording) {
        EmitInt(OP_UPDATE_SCALE_FACTOR, {nScale});
    }
    gInner.nfpUpdateScaleFactor(nScale);
}

void __fastcall TSetGamma(int nGamma) {
    gState.bGamma = true;
    gState.nGamma = nGamma;
    if (gbRecording) {
        EmitInt(OP_SET_GAMMA, {nGamma});
    }
    gInner.nfpSetGamma(nGamma);
}

int __fastcall TCheckGamma() {
    return gInner.nfpCheckGamma();
}

void __fastcall TSetPerspectiveScale(int nX, int nY) {
    gState.bPerspectiveScale = true;
    gState.anPerspectiveScale[0] = nX;
    gState.anPerspectiveScale[1] = nY;
    if (gbRecording) {
        EmitInt(OP_SET_PERSPECTIVE_SCALE, {nX, nY});
    }
    gInner.nfpSetPerspectiveScale(nX, nY);
}

// The two position queries return their answer through pointers and change nothing: passed on.
void __fastcall TAdjustPerspectivePosition(int nX, int nY, int nBias, int * pX, int * pY) {
    gInner.nfpAdjustPerspectivePosition(nX, nY, nBias, pX, pY);
}

void __fastcall TPerspectiveScalePosition(int nX, int nY, int nAngle, int * pX, int * pY, BOOL bOrder) {
    gInner.nfpPerspectiveScalePosition(nX, nY, nAngle, pX, pY, bOrder);
}

void __fastcall TSetDefaultPerspectiveFactor() {
    if (gbRecording) {
        EmitEmpty(OP_SET_DEFAULT_PERSPECTIVE_FACTOR);
    }
    gInner.nfpSetDefaultPerspectiveFactor();
}

void __fastcall TSetPalette(LPPALETTEENTRY pPalette) {
    if (pPalette) {
        gState.bPalette = true;
        memcpy(gState.aPalette, pPalette, sizeof(gState.aPalette));
        if (gbRecording) {
            EmitPalette();
        }
    }
    gInner.nfpSetPalette(pPalette);
}

void __fastcall TSetPaletteTable(BYTE ** ppTables) {
    if (ppTables) {
        gState.bTables = true;
        memcpy(gState.apTables, ppTables, sizeof(gState.apTables));
        HashTables();
        if (gbRecording) {
            EmitTables(true);
        }
    }
    gInner.nfpSetPaletteTable(ppTables);
}

void __fastcall TSetGlobalLight(int nRed, int nGreen, int nBlue) {
    gState.bLight = true;
    gState.anLight[0] = nRed;
    gState.anLight[1] = nGreen;
    gState.anLight[2] = nBlue;
    if (gbRecording) {
        EmitInt(OP_SET_GLOBAL_LIGHT, {nRed, nGreen, nBlue});
    }
    gInner.nfpSetGlobalLight(nRed, nGreen, nBlue);
}

void __fastcall TDrawGroundTile(D2TileLibraryEntryStrc * pTile, D2GfxLightExStrc * pLight, int nX, int nY, int nWorldX,
                                int nWorldY, BYTE nAlpha, int nScreenPanels, void * pTileData) {
    if (gbRecording) {
        Writer w;
        if (WriteTile(w, pTile)) {
            w.U64(OptionalBlob(BLOB_LIGHT_GRID, pLight, (size_t)kLightGridEntries * kLightExSize));
            w.I32(nX);
            w.I32(nY);
            w.I32(nWorldX);
            w.I32(nWorldY);
            w.U8(nAlpha);
            w.I32(nScreenPanels);
            w.U64((uint64_t)(uintptr_t)pTileData);
            Emit(OP_DRAW_GROUND_TILE, w);
        }
    }
    gInner.nfpDrawGroundTile(pTile, pLight, nX, nY, nWorldX, nWorldY, nAlpha, nScreenPanels, pTileData);
}

void __fastcall TDrawPerspectiveImage(D2GfxDataStrc * pData, int nX, int nY, DWORD dwGamma, int nDrawMode, int nScreenMode,
                                      BYTE * pPalette) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            w.U32(dwGamma);
            w.I32(nDrawMode);
            w.I32(nScreenMode);
            w.U64(OptionalBlob(BLOB_REMAP, pPalette, 256));
            Emit(OP_DRAW_PERSPECTIVE_IMAGE, w);
        }
    }
    gInner.nfpDrawPerspectiveImage(pData, nX, nY, dwGamma, nDrawMode, nScreenMode, pPalette);
}

BOOL __fastcall TDrawImage(D2GfxDataStrc * pData, int nX, int nY, DWORD dwGamma, int nDrawMode, BYTE * pPalette) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            w.U32(dwGamma);
            w.I32(nDrawMode);
            w.U64(OptionalBlob(BLOB_REMAP, pPalette, 256));
            Emit(OP_DRAW_IMAGE, w);
        }
    }
    return gInner.nfpDrawImage(pData, nX, nY, dwGamma, nDrawMode, pPalette);
}

void __fastcall TDrawShiftedImage(D2GfxDataStrc * pData, int nX, int nY, DWORD dwGamma, DRAWMODE eDrawMode,
                                  GLOBALPALLETE nShift) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            w.U32(dwGamma);
            w.I32((int32_t)eDrawMode);
            w.I32((int32_t)nShift);
            Emit(OP_DRAW_SHIFTED_IMAGE, w);
        }
    }
    gInner.nfpDrawShiftedImage(pData, nX, nY, dwGamma, eDrawMode, nShift);
}

void __fastcall TDrawVerticalCropImage(D2GfxDataStrc * pData, int nX, int nY, int nSkip, int nLines, int nDrawMode) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            w.I32(nSkip);
            w.I32(nLines);
            w.I32(nDrawMode);
            Emit(OP_DRAW_VERTICAL_CROP_IMAGE, w);
        }
    }
    gInner.nfpDrawVerticalCropImage(pData, nX, nY, nSkip, nLines, nDrawMode);
}

void __fastcall TDrawShadow(D2GfxDataStrc * pData, int nX, int nY) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            Emit(OP_DRAW_SHADOW, w);
        }
    }
    gInner.nfpDrawShadow(pData, nX, nY);
}

void __fastcall TDrawImageFast(D2GfxDataStrc * pData, int nX, int nY, BYTE nPaletteIndex) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            w.U8(nPaletteIndex);
            Emit(OP_DRAW_IMAGE_FAST, w);
        }
    }
    gInner.nfpDrawImageFast(pData, nX, nY, nPaletteIndex);
}

void __fastcall TDrawClippedImage(D2GfxDataStrc * pData, int nX, int nY, void * pCropRect, int nDrawMode) {
    if (gbRecording) {
        Writer w;
        if (WriteSprite(w, pData)) {
            w.I32(nX);
            w.I32(nY);
            w.U8(pCropRect ? 1 : 0);
            const int32_t * pRect = (const int32_t *)pCropRect;
            for (int i = 0; i < 4; i++) {
                w.I32(pRect ? pRect[i] : 0);
            }
            w.I32(nDrawMode);
            Emit(OP_DRAW_CLIPPED_IMAGE, w);
        }
    }
    gInner.nfpDrawClippedImage(pData, nX, nY, pCropRect, nDrawMode);
}

void WriteWall(uint8_t nOp, D2TileLibraryEntryStrc * pTile, int nX, int nY, D2GfxLightStrc * pLight, int nPanels, int nAlpha) {
    Writer w;
    if (!WriteTile(w, pTile)) {
        return;
    }
    w.I32(nX);
    w.I32(nY);
    w.U64(OptionalBlob(BLOB_WALL_LIGHT, pLight, (size_t)kWallLightEntries * 4));
    w.I32(nPanels);
    w.I32(nAlpha);
    Emit(nOp, w);
}

BOOL __fastcall TDrawWallTile(D2TileLibraryEntryStrc * pTile, int nX, int nY, D2GfxLightStrc * pLight, int nPanels) {
    if (gbRecording) {
        WriteWall(OP_DRAW_WALL_TILE, pTile, nX, nY, pLight, nPanels, 0);
    }
    return gInner.nfpDrawWallTile(pTile, nX, nY, pLight, nPanels);
}

BOOL __fastcall TDrawTransWallTile(D2TileLibraryEntryStrc * pTile, int nX, int nY, D2GfxLightStrc * pLight, int nPanels,
                                   BYTE nAlpha) {
    if (gbRecording) {
        WriteWall(OP_DRAW_TRANS_WALL_TILE, pTile, nX, nY, pLight, nPanels, nAlpha);
    }
    return gInner.nfpDrawTransWallTile(pTile, nX, nY, pLight, nPanels, nAlpha);
}

BOOL __fastcall TDrawShadowTile(D2TileLibraryEntryStrc * pTile, int nX, int nY, int nUnused, int nPanels) {
    if (gbRecording) {
        Writer w;
        if (WriteTile(w, pTile)) {
            w.I32(nX);
            w.I32(nY);
            w.I32(nUnused);
            w.I32(nPanels);
            Emit(OP_DRAW_SHADOW_TILE, w);
        }
    }
    return gInner.nfpDrawShadowTile(pTile, nX, nY, nUnused, nPanels);
}

void EmitRect(uint8_t nOp, const RECT * pRect, std::initializer_list<int32_t> anRest) {
    Writer w;
    w.I32(pRect->left);
    w.I32(pRect->top);
    w.I32(pRect->right);
    w.I32(pRect->bottom);
    for (int32_t n : anRest) {
        w.I32(n);
    }
    Emit(nOp, w);
}

void __fastcall TDrawRect(RECT * pRect, BYTE nColor) {
    if (gbRecording && pRect) {
        EmitRect(OP_DRAW_RECT, pRect, {nColor});
    }
    gInner.nfpDrawRect(pRect, nColor);
}

void __fastcall TDrawRectEx(RECT * pRect, BYTE nColor) {
    if (gbRecording && pRect) {
        EmitRect(OP_DRAW_RECT_EX, pRect, {nColor});
    }
    gInner.nfpDrawRectEx(pRect, nColor);
}

void __fastcall TDrawSolidRect(RECT * pRect, BYTE nColor) {
    if (gbRecording && pRect) {
        EmitRect(OP_DRAW_SOLID_RECT, pRect, {nColor});
    }
    gInner.nfpDrawSolidRect(pRect, nColor);
}

void __fastcall TDrawSolidSquare(POINT * pCenter, BYTE nSize, BYTE nColor) {
    if (gbRecording && pCenter) {
        EmitInt(OP_DRAW_SOLID_SQUARE, {(int32_t)pCenter->x, (int32_t)pCenter->y, nSize, nColor});
    }
    gInner.nfpDrawSolidSquare(pCenter, nSize, nColor);
}

void __fastcall TDrawSolidRectEx(int nX0, int nY0, int nX1, int nY1, BYTE nColor, DRAWMODE eDrawMode) {
    if (gbRecording) {
        EmitInt(OP_DRAW_SOLID_RECT_EX, {nX0, nY0, nX1, nY1, nColor, (int32_t)eDrawMode});
    }
    gInner.nfpDrawSolidRectEx(nX0, nY0, nX1, nY1, nColor, eDrawMode);
}

void __fastcall TDrawSolidRectAlpha(int nX0, int nY0, int nX1, int nY1, DWORD dwColor, BYTE nAlpha) {
    if (gbRecording) {
        EmitInt(OP_DRAW_SOLID_RECT_ALPHA, {nX0, nY0, nX1, nY1, (int32_t)dwColor, nAlpha});
    }
    gInner.nfpDrawSolidRectAlpha(nX0, nY0, nX1, nY1, dwColor, nAlpha);
}

void __fastcall TDrawLine(int nX0, int nY0, int nX1, int nY1, BYTE nColor, BYTE nAlpha) {
    if (gbRecording) {
        EmitInt(OP_DRAW_LINE, {nX0, nY0, nX1, nY1, nColor, nAlpha});
    }
    gInner.nfpDrawLine(nX0, nY0, nX1, nY1, nColor, nAlpha);
}

void __fastcall TClearScreen(BOOL bPartial) {
    if (gbRecording) {
        EmitInt(OP_CLEAR_SCREEN, {bPartial});
    }
    gInner.nfpClearScreen(bPartial);
}

// Written as the text it formats to.
void __fastcall TDrawString(int nX, int nY, char * szFormat, va_list va) {
    if (gbRecording && szFormat) {
        char szText[1024];
        va_list vaCopy;
        va_copy(vaCopy, va);
        vsnprintf(szText, sizeof(szText), szFormat, vaCopy);
        va_end(vaCopy);
        Writer w;
        w.I32(nX);
        w.I32(nY);
        w.Str(szText);
        Emit(OP_DRAW_STRING, w);
    }
    gInner.nfpDrawString(nX, nY, szFormat, va);
}

void __fastcall TDrawLight(DWORD * pLight, DWORD * pPlayerLight, int nX, int nY) {
    if (gbRecording) {
        Writer w;
        w.U64(OptionalBlob(BLOB_LIGHT_MAP, pLight, (size_t)kLightMapEntries * 4));
        w.U64(OptionalBlob(BLOB_LIGHT_CELLS, pPlayerLight, (size_t)kLightCellEntries * kLightCellSize));
        w.I32(nX);
        w.I32(nY);
        Emit(OP_DRAW_LIGHT, w);
    }
    gInner.nfpDrawLight(pLight, pPlayerLight, nX, nY);
}

void __fastcall TDebugFillBackBuffer(int nX, int nY) {
    if (gbRecording) {
        EmitInt(OP_DEBUG_FILL_BACK_BUFFER, {nX, nY});
    }
    gInner.nfpDebugFillBackBuffer(nX, nY);
}

void __fastcall TClearCaches() {
    if (gbRecording) {
        EmitEmpty(OP_CLEAR_CACHES);
    }
    gInner.nfpClearCaches();
}

} // namespace

bool gbReplayWrap; // TraceReplay.cpp: wrap even without D2_RENDER_TRACE, for the settings record

D2RendererFunctionsStrc * WrapRenderer(D2RendererFunctionsStrc * pInner, int nRendererMode, BOOL bWindowed) {
    const char * szPath = getenv("D2_RENDER_TRACE");
    bool bTrace = szPath && *szPath;
    if (!pInner || (!bTrace && !gbReplayWrap)) {
        return pInner;
    }
    gInner = *pInner;
    gState.nRendererMode = nRendererMode;
    gState.bWindowed = bWindowed;
    if (!gbWrapped) {
        atexit(AtExit);
    }
    gbWrapped = true;
    gWrapped = D2RendererFunctionsStrc{
        TInitialize, TInitPerspective, TRelease, TCreateWindow, TDestroyWindow, TEndCutScene, TBeginScene, TEndScene1,
        TEndScene2, TResizeWindow, TGetBackBuffer, TActivateWindow, TSetOption, TBeginCutScene, TPlayCutScene,
        TCheckCutScene, TDecodeSmacker, TPlayerSmacker, TCloseSmacker, TGetRenderStatistics, TGetScreenSize,
        TUpdateScaleFactor, TSetGamma, TCheckGamma, TSetPerspectiveScale, TAdjustPerspectivePosition,
        TPerspectiveScalePosition, TSetDefaultPerspectiveFactor, TSetPalette, TSetPaletteTable, TSetGlobalLight,
        TDrawGroundTile, TDrawPerspectiveImage, TDrawImage, TDrawShiftedImage, TDrawVerticalCropImage, TDrawShadow,
        TDrawImageFast, TDrawClippedImage, TDrawWallTile, TDrawTransWallTile, TDrawShadowTile, TDrawRect, TDrawRectEx,
        TDrawSolidRect, TDrawSolidSquare, TDrawSolidRectEx, TDrawSolidRectAlpha, TDrawLine, TClearScreen,
        TDrawString, TDrawLight, TDebugFillBackBuffer, TClearCaches};
    return &gWrapped;
}

D2RendererFunctionsStrc * GetWrappedRenderer() {
    return gbWrapped ? &gWrapped : nullptr;
}

D2GfxSettingsStrc * GetRendererSettings() {
    return gState.pSettings;
}

const char * OpName(uint8_t nOp) {
    switch (nOp) {
        case OP_RELEASE: return "Release";
        case OP_CREATE_WINDOW: return "CreateWindow";
        case OP_DESTROY_WINDOW: return "DestroyWindow";
        case OP_END_CUTSCENE: return "EndCutScene";
        case OP_BEGIN_SCENE: return "BeginScene";
        case OP_END_SCENE1: return "EndScene1";
        case OP_END_SCENE2: return "EndScene2";
        case OP_RESIZE_WINDOW: return "ResizeWindow";
        case OP_GET_BACK_BUFFER: return "GetBackBuffer";
        case OP_ACTIVATE_WINDOW: return "ActivateWindow";
        case OP_SET_OPTION: return "SetOption";
        case OP_BEGIN_CUTSCENE: return "BeginCutScene";
        case OP_PLAY_CUTSCENE: return "PlayCutScene";
        case OP_DECODE_SMACKER: return "DecodeSmacker";
        case OP_PLAY_SMACKER: return "PlaySmacker";
        case OP_CLOSE_SMACKER: return "CloseSmacker";
        case OP_UPDATE_SCALE_FACTOR: return "UpdateScaleFactor";
        case OP_SET_GAMMA: return "SetGamma";
        case OP_SET_PERSPECTIVE_SCALE: return "SetPerspectiveScale";
        case OP_SET_DEFAULT_PERSPECTIVE_FACTOR: return "SetDefaultPerspectiveFactor";
        case OP_SET_PALETTE: return "SetPalette";
        case OP_SET_PALETTE_TABLE: return "SetPaletteTable";
        case OP_SET_GLOBAL_LIGHT: return "SetGlobalLight";
        case OP_DRAW_GROUND_TILE: return "DrawGroundTile";
        case OP_DRAW_PERSPECTIVE_IMAGE: return "DrawPerspectiveImage";
        case OP_DRAW_IMAGE: return "DrawImage";
        case OP_DRAW_SHIFTED_IMAGE: return "DrawShiftedImage";
        case OP_DRAW_VERTICAL_CROP_IMAGE: return "DrawVerticalCropImage";
        case OP_DRAW_SHADOW: return "DrawShadow";
        case OP_DRAW_IMAGE_FAST: return "DrawImageFast";
        case OP_DRAW_CLIPPED_IMAGE: return "DrawClippedImage";
        case OP_DRAW_WALL_TILE: return "DrawWallTile";
        case OP_DRAW_TRANS_WALL_TILE: return "DrawTransWallTile";
        case OP_DRAW_SHADOW_TILE: return "DrawShadowTile";
        case OP_DRAW_RECT: return "DrawRect";
        case OP_DRAW_RECT_EX: return "DrawRectEx";
        case OP_DRAW_SOLID_RECT: return "DrawSolidRect";
        case OP_DRAW_SOLID_SQUARE: return "DrawSolidSquare";
        case OP_DRAW_SOLID_RECT_EX: return "DrawSolidRectEx";
        case OP_DRAW_SOLID_RECT_ALPHA: return "DrawSolidRectAlpha";
        case OP_DRAW_LINE: return "DrawLine";
        case OP_CLEAR_SCREEN: return "ClearScreen";
        case OP_DRAW_STRING: return "DrawString";
        case OP_DRAW_LIGHT: return "DrawLight";
        case OP_DEBUG_FILL_BACK_BUFFER: return "DebugFillBackBuffer";
        case OP_CLEAR_CACHES: return "ClearCaches";
        case OP_BLOB: return "Blob";
        case OP_PALETTE_TABLES: return "PaletteTables";
        case OP_SETTINGS: return "Settings";
        case OP_INFO: return "Info";
    }
    return "?";
}

} // namespace Redivivus::Render::Trace
