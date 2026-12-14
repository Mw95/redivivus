// D2Uni on SDL3: the renderer table's test. It drives UniFunctionTable the way D2gfx does
// (SetOption 8, Initialize, InitPerspective, CreateWindow on a Win32Posix window), sets a
// palette and the palette tables, draws primitives and a DC6 sprite through the slots, presents,
// and checks three things: the 8-bit back buffer against what each slot must have written (the
// sprite against a decoder of its own), the screenshot slot's RGB against the palette, and the
// presented ARGB pixels read back from the SDL renderer, at 1:1 and scaled into a larger window.
//
// Headless: SDL_VIDEODRIVER=dummy ./d2_uni_test   (the default when --live is not given)
//           ./d2_uni_test --gpu   the same through D2Gpu (SDL's offscreen driver and Vulkan)
// Live:     ./d2_uni_test --live [seconds] [shot.bmp]   a real window, animated, vsync on; the
//           last presented frame is read back into shot.bmp. Metal keeps no presented frame to
//           read: SDL_RENDER_DRIVER=software gives the shot (the same conversion and scaling).
// D2UNI_TEST_DC6=<file.dc6> draws that sprite in place of the built-in one; D2UNI_TEST_PAL=<pal.dat>
// (256 B, G, R triplets, as the game's act palettes) is the live run's palette.
//
// The test links D2Uni, D2CMP's CelCmp and FastCmp (the sprite blitter the slots call), the CELLIST
// table's template members and D2CMP's globals, and the Win32Posix layer; the few game calls those reach on the tested paths are supplied here, and
// every other symbol they reference is a stub that halts if it is ever reached.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <string>
#include <unistd.h>
#include <vector>

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#include "3rdparty/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "3rdparty/stb/stb_image_write.h"

#include "Source/D2Gpu/Src/gpuHd.h"
#include "Source/D2Gpu/Src/gpuPresent.h"
#include "Source/D2Gpu/Src/gpuText.h"
#include "Source/D2gfx/D2GfxTextGlyphStrc.h"
#include "Source/D2gfx/D2gfx.public.h"
#include "Source/D2Uni/Src/uniInternal.h"
#include "Source/D2CMP/Src/CelCmp.h"
#include "Source/D2CMP/Src/SpriteCache.h"
#include "Source/D2Win/DC6.h"
#include "Source/D2Win/DC6Block.h"
#include "Source/D2Client/Game/Draw.h"
#include "Source/D2Common/D2TileLibraryEntryStrc.h"
#include "Source/D2gfx/D2GfxHelperStrc.h"
#include "Source/D2gfx/D2gfx.globals.h"
#include "Source/Storm/Source/SErr.h"
#include "Source/Storm/Source/SReg.h"
#include "Source/Storm/Source/SSTR.h"

// ---- the game calls the tested paths reach ----

namespace D2CMP::SRC::SpriteCache {
// The real one's path for a sprite whose DC6 is already loaded.
int __stdcall GetOrLoadSprite(D2GfxDataStrc * pGfxData, int32_t bCheckOnly, int32_t bLoadAsCel) {
    (void)bCheckOnly;
    (void)bLoadAsCel;
    if (!pGfxData || !pGfxData->pDC6) {
        return 0;
    }
    pGfxData->pDC6Block = D2CMP::SRC::CelCmp::GetDC6BlockFromGfxData(pGfxData);
    return 1;
}
// The test's tiles are already in memory.
BOOL __stdcall AllocEntry(D2TileLibraryEntryStrc * pTile, uint32_t dwFlags, uint32_t dwReserved) {
    (void)dwFlags;
    (void)dwReserved;
    return pTile->nSubTiles ? 1 : 0;
}
} // namespace D2CMP::SRC::SpriteCache

namespace D2Hell {
int32_t D2MemFindLowestSetBit(uint32_t dwMask) {
    return dwMask ? __builtin_ctz(dwMask) : -1;
}
} // namespace D2Hell

namespace Fog::Src::ErrorManager {
void * __stdcall GetInstructionPointer() {
    return __builtin_return_address(0);
}
void UnrecoverableInternalErrorHalt(char * szMessage, void * nAddress, int32_t nLine) {
    fprintf(stderr, "halt: %s at %p line 0x%x\n", szMessage, nAddress, nLine);
    abort();
}
} // namespace Fog::Src::ErrorManager

// SMem's Storm neighbours, reduced to what it asks of them (as d2_smem_test supplies them). CelCmp's
// CELLIST table allocates through SMem while it is constructed, before main, so SMem is live from
// the start. No registry in the test: every value is absent, as on a fresh install.
namespace Storm::Source::SErr {
void __stdcall SErrSetLastError(DWORD dwErrCode) {
    (void)dwErrCode;
}
int __stdcall SErrDisplayError(uint32_t nErrorCode, char * pStackTrace, int32_t nTraceFlags, char * pCustomMsg,
                               int32_t nMessageFlags, UINT nExitCode) {
    (void)pCustomMsg;
    (void)nExitCode;
    fprintf(stderr, "SErrDisplayError 0x%08x %s:%d\n", nErrorCode, pStackTrace ? pStackTrace : "", nTraceFlags);
    if (!nMessageFlags) {
        abort();
    }
    return 0;
}
void __stdcall SErrReportResourceLeak(char * szMessage) {
    fprintf(stderr, "leak %s\n", szMessage);
}
} // namespace Storm::Source::SErr

namespace Storm::Source::SReg {
BOOL __stdcall SRegLoadValue(char * pTree, char * pKey, uint8_t byFlags, int32_t * pnOut) {
    (void)pTree;
    (void)pKey;
    (void)byFlags;
    (void)pnOut;
    return 0;
}
} // namespace Storm::Source::SReg

namespace Storm::Source::SSTR {
uint32_t __stdcall SStrLen(char * szText) {
    return (uint32_t)strlen(szText);
}
uint32_t __stdcall SStrCopy(char * szBufferOutput, char * szBufferInput, int32_t nBufferOutputLength) {
    snprintf(szBufferOutput, (size_t)nBufferOutputLength, "%s", szBufferInput);
    return (uint32_t)strlen(szBufferOutput);
}
uint32_t __stdcall SStrHash(char * pszText, uint8_t bCaseSensitive, uint32_t nSeed) {
    (void)bCaseSensitive;
    uint32_t nHash = 2166136261u ^ nSeed;
    for (; *pszText; pszText++) {
        nHash = (nHash ^ (uint8_t)*pszText) * 16777619u;
    }
    return nHash;
}
} // namespace Storm::Source::SSTR

// ---- the rest of what CelCmp, FastCmp, D2Uni and SMem reference: never reached by the tested paths ----
// Named by their linker symbols, so the test links whole (a symbol left to dynamic lookup that is
// taken by address fails at load). The data symbols are zeroed storage. Storm's heap itself is linked
// (SMem.cpp, for uniSmack's SMemFree and the CELLIST table); its Storm neighbours are supplied above.

[[noreturn]] static void Unreached(const char * szSymbol) {
    fprintf(stderr, "unreached: %s\n", szSymbol);
    abort();
}

// The names as C and the Itanium ABI spell them; Mach-O puts an underscore before each, ELF none.
#if defined(__APPLE__)
#define UNI_TEST_SYMBOL(sym) "_" sym
#else
#define UNI_TEST_SYMBOL(sym) sym
#endif
#define UNI_TEST_UNREACHED(id, sym)                                                                \
    extern "C" void id() __asm__(UNI_TEST_SYMBOL(sym));                                            \
    extern "C" void id() {                                                                         \
        Unreached(sym);                                                                            \
    }
#define UNI_TEST_DATA(id, sym)                                                                     \
    extern "C" unsigned char id[256] __asm__(UNI_TEST_SYMBOL(sym));                                \
    alignas(16) unsigned char id[256] = {};

UNI_TEST_UNREACHED(UniTestUnreached0, "_ZN11TSHashTableI7CELLIST12HASHKEY_NONEE3PtrEjPS1_")
UNI_TEST_UNREACHED(UniTestUnreached1, "_ZN11TSHashTableI7CELLIST12HASHKEY_NONEE6UnlinkEPS0_")
UNI_TEST_UNREACHED(UniTestUnreached2, "_ZN16TSHashTableReuseI7CELLIST12HASHKEY_NONELi0EE10DestructorEv")
UNI_TEST_UNREACHED(UniTestUnreached3, "_ZN16TSHashTableReuseI7CELLIST12HASHKEY_NONELi0EE11ConstructorEv")
UNI_TEST_UNREACHED(UniTestUnreached4, "_ZN3Fog6Memory16FreeClientMemoryEPvPcii")
UNI_TEST_UNREACHED(UniTestUnreached5, "_ZN3Fog6Memory17AllocClientMemoryEmPcii")
UNI_TEST_UNREACHED(UniTestUnreached6, "_ZN3Fog6Source5SFile19GetUseDirectCommandEv")
UNI_TEST_UNREACHED(UniTestUnreached7, "_ZN5D2CMP14CountRunLengthEPcS0_iPiPj")
UNI_TEST_UNREACHED(UniTestUnreached8, "_ZN5D2CMP28SubtileCountRunLengthForByteEPcS0_ciPiPj")
UNI_TEST_UNREACHED(UniTestUnreached9, "_ZN5D2CMP3SRC11SpriteCache20SetFreeEntryCallbackEPFvPvE")
UNI_TEST_UNREACHED(UniTestUnreached10, "_ZN5D2CMP3SRC3Raw15CreateCelFramesEP7CELLISTP3DC6")
UNI_TEST_UNREACHED(UniTestUnreached11, "_ZN5D2Win3Src9D2WinFont20SetAndReturnLastFontEi")
UNI_TEST_UNREACHED(UniTestUnreached12, "_ZN5D2Win3Src9D2WinFont17D2WinFontDrawTextEPtiiii")
UNI_TEST_UNREACHED(UniTestUnreached13, "_ZN5Storm6Source4SBMP15SBmpDecodeImageEiPvjS2_PhiPjS4_S4_")
UNI_TEST_UNREACHED(UniTestUnreached14, "_ZN5Storm6Source4SMem8SMemFreeEPvPcij")
UNI_TEST_UNREACHED(UniTestUnreached16, "_ZN5Storm6Source5SFile15SFileLoadFileExEP13D2ArchiveStrcPcPPvPjjjP11_OVERLAPPED")
UNI_TEST_UNREACHED(UniTestUnreached17, "_ZN5Storm6Source5SFile15SFileOpenFileExEP13D2ArchiveStrcPcjPPv")
UNI_TEST_UNREACHED(UniTestUnreached18, "_ZN6D2Hell13D2MemCopyRowsEPcPhiiij")
UNI_TEST_UNREACHED(UniTestUnreached19, "_ZN6D2Lang7Unicode6UNISYS24StringConvertCharToWcharEPtPci")
UNI_TEST_UNREACHED(UniTestUnreached20, "_ZN6TSListI9TCELENTRY9TSGetLinkIS0_EE5ClearEv")
UNI_TEST_UNREACHED(UniTestUnreached21, "BinkClose")
UNI_TEST_UNREACHED(UniTestUnreached22, "BinkCopyToBuffer")
UNI_TEST_UNREACHED(UniTestUnreached23, "BinkDoFrame")
UNI_TEST_UNREACHED(UniTestUnreached24, "BinkNextFrame")
UNI_TEST_UNREACHED(UniTestUnreached25, "BinkOpen")
UNI_TEST_UNREACHED(UniTestUnreached26, "BinkOpenDirectSound")
UNI_TEST_UNREACHED(UniTestUnreached27, "BinkSetSoundSystem")
UNI_TEST_UNREACHED(UniTestUnreached28, "BinkWait")
UNI_TEST_UNREACHED(UniTestUnreached29, "SmackClose")
UNI_TEST_UNREACHED(UniTestUnreached30, "SmackDoFrame")
UNI_TEST_UNREACHED(UniTestUnreached31, "SmackNextFrame")
UNI_TEST_UNREACHED(UniTestUnreached32, "SmackOpen")
UNI_TEST_UNREACHED(UniTestUnreached33, "SmackToBuffer")
UNI_TEST_UNREACHED(UniTestUnreached34, "SmackWait")
UNI_TEST_DATA(gUniTestData0, "_ZN17TSExportTableSyncI7CELLISTP10HCELLIST__P16HLOCKEDCELLIST__9CCritSectLi0EE7vftableE")
UNI_TEST_DATA(gUniTestData4, "gnSSystemOption3")

// ---- the checks ----

static int s_nChecks;
static int s_nFailures;

#define CHECK(cond, ...)                                                                           \
    do {                                                                                           \
        s_nChecks++;                                                                               \
        if (!(cond)) {                                                                             \
            s_nFailures++;                                                                         \
            fprintf(stderr, "FAIL %s:%d: %s: ", __FILE__, __LINE__, #cond);                       \
            fprintf(stderr, __VA_ARGS__);                                                          \
            fputc('\n', stderr);                                                                   \
        }                                                                                          \
    } while (0)

// ---- D2gfx's side: the helpers and the settings ----

static void * s_pYBufferBits;
static int s_nYBufferWidth;
static int s_nYBufferHeight;
static void __fastcall TestFillYBufferTable(void * ppvBits, int nWidth, int nHeight, int a4) {
    s_pYBufferBits = ppvBits;
    s_nYBufferWidth = nWidth;
    s_nYBufferHeight = nHeight;
    D2gfx::FillYBufferTable(ppvBits, nWidth, nHeight, a4);  // the real tile blitters' clip state
}

// D2gfx's settings (D2GFX.cpp defines them in the game), which its tile blitters read.
D2GfxSettingsStrc D2GFXRenderedData = {};
namespace D2gfx::D2GFX {
void __fastcall PaletteInitColorLookupTables(BYTE ** ppPaletteTable);
}

// ---- the sprite: a DC6 file image, widened as D2CMP's loader widens it ----

// On disk (D2CMP CelCmp.cpp): a 0x18-byte header, one 32-bit offset per frame, and per frame a
// 0x20-byte block header, the RLE rows (bottom row first; 0x80 ends a row, 0x80|n skips n, n < 0x80
// copies n bytes) and a 3-byte terminator. Little-endian, as the files are.
enum {
    kDc6FileHeader = 0x18,
    kDc6FileBlockHeader = 0x20,
    kDc6FileTerminator = 3,
};

static uint32_t ReadLe32(const uint8_t * p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void WriteLe32(uint8_t * p, uint32_t n) {
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
    p[2] = (uint8_t)(n >> 16);
    p[3] = (uint8_t)(n >> 24);
}

// A 24x20 frame: a diamond of colours 0x20 + row, transparent around it, offset (2, -1).
static uint8_t * BuildDc6File(size_t * pnSize) {
    const int nWidth = 24;
    const int nHeight = 20;
    uint8_t aRle[4096];
    int nRle = 0;
    for (int nRow = 0; nRow < nHeight; nRow++) {
        int nHalf = nRow < nHeight / 2 ? nRow + 1 : nHeight - nRow;
        int nLeft = nWidth / 2 - nHalf;
        if (nLeft > 0) {
            aRle[nRle++] = (uint8_t)(0x80 | nLeft);
        }
        aRle[nRle++] = (uint8_t)(nHalf * 2);
        for (int i = 0; i < nHalf * 2; i++) {
            aRle[nRle++] = (uint8_t)(0x20 + nRow + (i & 1) * 0x40);
        }
        aRle[nRle++] = 0x80;
    }
    size_t nSize = kDc6FileHeader + 4 + kDc6FileBlockHeader + (size_t)nRle + kDc6FileTerminator;
    uint8_t * pFile = (uint8_t *)calloc(1, nSize);
    WriteLe32(pFile + 0x00, 6);          // nVersion
    WriteLe32(pFile + 0x04, 1);          // nFlags
    WriteLe32(pFile + 0x08, 0);          // nFormat
    WriteLe32(pFile + 0x0c, 0xEEEEEEEE); // nTerm
    WriteLe32(pFile + 0x10, 1);          // nDirections
    WriteLe32(pFile + 0x14, 1);          // nFrames
    WriteLe32(pFile + 0x18, kDc6FileHeader + 4);
    uint8_t * pBlock = pFile + kDc6FileHeader + 4;
    WriteLe32(pBlock + 0x00, 0);         // nFlip
    WriteLe32(pBlock + 0x04, nWidth);
    WriteLe32(pBlock + 0x08, nHeight);
    WriteLe32(pBlock + 0x0c, 2);         // nOffsetX
    WriteLe32(pBlock + 0x10, (uint32_t)-1); // nOffsetY
    WriteLe32(pBlock + 0x1c, (uint32_t)nRle);
    memcpy(pBlock + kDc6FileBlockHeader, aRle, (size_t)nRle);
    memset(pBlock + kDc6FileBlockHeader + nRle, 0xEE, kDc6FileTerminator);
    *pnSize = nSize;
    return pFile;
}

// The native image the renderers draw: the header with its pointer table, then native blocks.
static DC6 * WidenDc6(const uint8_t * pFile, size_t nFileSize) {
    if (nFileSize < kDc6FileHeader || ReadLe32(pFile) != 6) {
        return nullptr;
    }
    uint32_t nDirections = ReadLe32(pFile + 0x10);
    uint32_t nFrames = ReadLe32(pFile + 0x14);
    uint32_t nBlocks = nDirections * nFrames;
    size_t nAlloc = sizeof(DC6) + nBlocks * sizeof(DC6Block *);
    for (uint32_t i = 0; i < nBlocks; i++) {
        const uint8_t * pSrc = pFile + ReadLe32(pFile + kDc6FileHeader + 4 * i);
        nAlloc += sizeof(DC6Block) + ReadLe32(pSrc + 0x1c) + kDc6FileTerminator;
    }
    DC6 * pDc6 = (DC6 *)calloc(1, nAlloc);
    pDc6->nVersion = (int)ReadLe32(pFile + 0x00);
    pDc6->nFlags = (int)ReadLe32(pFile + 0x04);
    pDc6->nFormat = (int)ReadLe32(pFile + 0x08);
    pDc6->nDirections = (int)nDirections;
    pDc6->nFrames = (int)nFrames;
    uint8_t * pCursor = (uint8_t *)&pDc6->pBlocks[nBlocks];
    for (uint32_t i = 0; i < nBlocks; i++) {
        const uint8_t * pSrc = pFile + ReadLe32(pFile + kDc6FileHeader + 4 * i);
        DC6Block * pBlock = (DC6Block *)pCursor;
        pBlock->nFlip = (int)ReadLe32(pSrc + 0x00);
        pBlock->nWidth = (int)ReadLe32(pSrc + 0x04);
        pBlock->nHeight = (int)ReadLe32(pSrc + 0x08);
        pBlock->nOffsetX = (int)ReadLe32(pSrc + 0x0c);
        pBlock->nOffsetY = (int)ReadLe32(pSrc + 0x10);
        pBlock->nAllocSize = (int)ReadLe32(pSrc + 0x14);
        pBlock->nNextBlock = 0;
        pBlock->nLength = (int)ReadLe32(pSrc + 0x1c);
        memcpy(pBlock->data, pSrc + kDc6FileBlockHeader, (size_t)pBlock->nLength + kDc6FileTerminator);
        pDc6->pBlocks[i] = pBlock;
        pCursor += sizeof(DC6Block) + (size_t)pBlock->nLength + kDc6FileTerminator;
    }
    // The renderers draw flags-1 (relocated) images of version 6 without raw data.
    pDc6->nFlags &= ~4;
    return pDc6;
}

// The frame decoded independently into pDest (pitch nPitch) with its bottom-left at (nX, nY).
static void DecodeFrame(const DC6Block * pBlock, uint8_t * pDest, int nPitch, int nX, int nY, int nHeight) {
    const uint8_t * p = (const uint8_t *)pBlock->data;
    const uint8_t * pEnd = p + pBlock->nLength;
    int nCol = 0;
    int nRow = nY;
    int nStep = (pBlock->nFlip & 1) ? 1 : -1;
    while (p < pEnd) {
        uint8_t b = *p++;
        if (b == 0x80) {
            nRow += nStep;
            nCol = 0;
        } else if (b & 0x80) {
            nCol += b & 0x7F;
        } else {
            for (int i = 0; i < b; i++) {
                int nPx = nX + nCol++;
                if (nRow >= 0 && nRow < nHeight && nPx >= 0 && nPx < nPitch) {
                    pDest[nRow * nPitch + nPx] = p[i];
                }
            }
            p += b;
        }
    }
}

// ---- the scene ----

static PALETTEENTRY s_aPalette[256];
static BYTE s_abRemap[256 * 256];  // slot 0x41 is a 256x256 table (only its first row is used here)
static BYTE s_abBlend[256 * 256];
static BYTE * s_apTables[72];

static BYTE s_abPalFile[768];
static bool s_bPalFile;

static void BuildPalette(int nShift) {
    if (s_bPalFile) {
        for (int i = 0; i < 256; i++) {
            s_aPalette[i].peBlue = s_abPalFile[i * 3 + 0];
            s_aPalette[i].peGreen = s_abPalFile[i * 3 + 1];
            s_aPalette[i].peRed = s_abPalFile[i * 3 + 2];
            s_aPalette[i].peFlags = 0;
        }
        return;
    }
    for (int i = 0; i < 256; i++) {
        s_aPalette[i].peRed = (BYTE)(i + nShift);
        s_aPalette[i].peGreen = (BYTE)(255 - i);
        s_aPalette[i].peBlue = (BYTE)(i * 7 + nShift * 3);
        s_aPalette[i].peFlags = 0;
    }
}

static void DrawScene(D2RendererFunctionsStrc * pTable, D2GfxDataStrc * pSprite, int nFrame) {
    pTable->nfpBeginScene(1, 0, 0, 0);
    pTable->nfpClearScreen(0);
    RECT tSolid = {10, 10, 50, 30};
    pTable->nfpDrawSolidRect(&tSolid, 7);
    pTable->nfpDrawLine(0, 100, 99, 100, 9, 0xFF);
    RECT tOutline = {200, 200, 260, 240};
    pTable->nfpDrawRectEx(&tOutline, 11);
    pTable->nfpDrawSolidRectEx(300, 10, 340, 50, 0, 3); // remap of the pixel there
    pTable->nfpDrawSolidRectEx(400, 10, 440, 50, 5, 0); // blend of colour 5 over the pixel there
    POINT tCentre = {500, 400};
    pTable->nfpDrawSolidSquare(&tCentre, 4, 13);
    pTable->nfpDrawImage(pSprite, 320 + nFrame % 200, 300, 0xFF, 5, nullptr);
    pTable->fpEndScene1();
    pTable->fpEndScene2();
}

// ---- the GPU compositor's scene (--gpu-draw) ----

// Every palette table slot filled, at the size D2Win gives it, with numbers that do not repeat.
static BYTE * s_apGpuTables[72];

static void BuildGpuTables() {
    uint32_t nSeed = 12345;
    for (int nSlot = 0; nSlot < 72; nSlot++) {
        size_t nSize = (nSlot <= 2 || (nSlot >= 0x41 && nSlot <= 0x43)) ? 0x10000 : 0x100;
        s_apGpuTables[nSlot] = (BYTE *)malloc(nSize);
        for (size_t i = 0; i < nSize; i++) {
            nSeed = nSeed * 1103515245u + 12345u;
            s_apGpuTables[nSlot][i] = (BYTE)(nSeed >> 16);
        }
    }
}

// Everything the recorder records, over a background of many colours so the blends see
// different pixels: rects of each kind, lines, sprites in every draw mode with and without a
// light and a palette shift, flipped, cropped, clipped, a shadow, and sprites half off each edge.
static void DrawTiles(D2RendererFunctionsStrc * pTable, struct TestTiles * t, int nFrame);

static void DrawGpuScene(D2RendererFunctionsStrc * pTable, D2GfxDataStrc * pSprite, D2GfxDataStrc * pFlipped,
                         int nFrame, struct TestTiles * pTiles = nullptr) {
    static BYTE s_abShift[256];
    for (int i = 0; i < 256; i++) {
        s_abShift[i] = (BYTE)(i * 3 + 1);
    }
    const int nW = gnUniBackBufferWidth, nH = gnUniBackBufferHeight;
    pTable->nfpBeginScene(1, 0, 0, 0);
    pTable->nfpClearScreen(0);
    for (int y = 0; y < nH; y += 16) {
        for (int x = 0; x < nW; x += 16) {
            RECT tCell = {x, y, x + 16, y + 16};
            pTable->nfpDrawSolidRect(&tCell, (BYTE)((x / 16 * 7 + y / 16 * 13 + nFrame) & 0xFF));
        }
    }
    if (pTiles) {
        DrawTiles(pTable, pTiles, nFrame);
    }
    for (int nMode = 0; nMode <= 7; nMode++) {
        pTable->nfpDrawSolidRectEx(20 + nMode * 30, 20, 45 + nMode * 30, 60, (BYTE)(40 + nMode), (DRAWMODE)nMode);
    }
    pTable->nfpDrawLine(5, 70, 300, 75, 17, 0xFF);
    pTable->nfpDrawLine(5, 80, 5, 140, 18, 0xFF);
    RECT tOutline = {320, 20, 400, 70};
    pTable->nfpDrawRectEx(&tOutline, 19);
    const DWORD anGamma[] = {0xFF, 0, 40, 255 - 7, 128};
    for (int nMode = 0; nMode <= 7; nMode++) {
        for (int g = 0; g < 5; g++) {
            int x = 30 + nMode * 40, y = 120 + g * 30;
            pTable->nfpDrawImage(pSprite, x, y, anGamma[g], nMode, nullptr);
            pTable->nfpDrawImage(pFlipped, x + 16, y + 8, anGamma[g], nMode, g & 1 ? s_abShift : nullptr);
        }
        pTable->nfpDrawShiftedImage(pSprite, 30 + nMode * 40, 300, nMode & 1 ? 0xFF : 64, (DRAWMODE)nMode,
                                    (GLOBALPALLETE)(nMode % 4));
        pTable->nfpDrawVerticalCropImage(pSprite, 30 + nMode * 40, 340, nMode, 12 - nMode, nMode);
        int aCrop[4] = {20 + nMode * 40 + 6, 350, 20 + nMode * 40 + 20, 380};
        pTable->nfpDrawClippedImage(pFlipped, 30 + nMode * 40, 380, aCrop, nMode);
    }
    for (int i = 0; i < 6; i++) {
        pTable->nfpDrawShadow(pSprite, 400 + i * 30, 300 + (i & 1) * 9);
        pTable->nfpDrawShadow(pFlipped, 410 + i * 30, 350);
    }
    // Half off each edge.
    pTable->nfpDrawImage(pSprite, -10, 200, 0xFF, 5, nullptr);
    pTable->nfpDrawImage(pSprite, nW - 8, 200, 0xFF, 2, nullptr);
    pTable->nfpDrawImage(pFlipped, 300, 4, 0xFF, 5, nullptr);
    pTable->nfpDrawImage(pSprite, 300, nH + 6, 0xFF, 5, nullptr);
    pTable->nfpDrawShadow(pSprite, 3, nH + 4);
    pTable->nfpDrawShadow(pSprite, nW - 3, 20);
    pTable->fpEndScene1();
    pTable->fpEndScene2();
}


// ---- tiles, through D2gfx's blitters (--gpu-draw) ----

static uint32_t s_nTileSeed = 777;
static BYTE TileRandom() {
    s_nTileSeed = s_nTileSeed * 1103515245u + 12345u;
    return (BYTE)(s_nTileSeed >> 16);
}

// A run-length block of nRows rows (pairs of a gap and a count, then the bytes; 0,0 ends a row),
// with runs that start and stop anywhere in the 32 columns and rows left empty.
static BYTE * BuildRunLengthBlock(int nRows) {
    BYTE * pData = (BYTE *)calloc(1, 4096);
    BYTE * p = pData;
    for (int nRow = 0; nRow < nRows; nRow++) {
        int nX = 0;
        while (nRow % 7 != 3) {
            int nGap = TileRandom() % 9, nCount = 1 + TileRandom() % 14;
            if (nX + nGap + nCount > 32) {
                break;
            }
            *p++ = (BYTE)nGap;
            *p++ = (BYTE)nCount;
            for (int i = 0; i < nCount; i++) {
                *p++ = TileRandom();
            }
            nX += nGap + nCount;
        }
        *p++ = 0;
        *p++ = 0;
    }
    return pData;
}

static BYTE * BuildIsometricBlock() {
    BYTE * pData = (BYTE *)calloc(1, 512);
    for (int i = 0; i < 512; i++) {
        pData[i] = TileRandom();
    }
    return pData;
}

struct TestTiles {
    D2GroundSubTileStrc aFloorBlocks[25];
    D2TileLibraryEntryStrc tFloor;
    D2GroundSubTileStrc aWallBlocks[8];
    D2TileLibraryEntryStrc tWall;
    D2GfxLightExStrc aLight[12 * 8];  // the floor's light grid, 8 cells a row
    DWORD aColumnLight[8];            // a wall's light, one a 32-pixel column
};

static TestTiles * BuildTestTiles() {
    TestTiles * t = (TestTiles *)calloc(1, sizeof(TestTiles));
    // A floor tile: 5 x 5 blocks of the three kinds, one of them not drawn (format bit 0 clear).
    for (int i = 0; i < 25; i++) {
        D2GroundSubTileStrc & b = t->aFloorBlocks[i];
        int nRow = i / 5, nColumn = i % 5;
        b.nOffsetX = (short)((nColumn - nRow) * 16 + 64);
        b.nOffsetY = (short)((nColumn + nRow) * 8);
        b.nSubIdxHi = (uint8_t)nRow;
        b.nSubIdxLo = (uint8_t)nColumn;
        b.wFormat = i == 12 ? 0 : (i % 3 == 1 ? 5 : 1);
        b.pPixelData = (b.wFormat & 4) ? BuildRunLengthBlock(15) : BuildIsometricBlock();
    }
    t->tFloor.nSubTiles = 25;
    t->tFloor.pSubTiles = t->aFloorBlocks;
    // A wall: two columns of four 32 x 32 blocks.
    for (int i = 0; i < 8; i++) {
        D2GroundSubTileStrc & b = t->aWallBlocks[i];
        b.nOffsetX = (short)((i % 2) * 32);
        b.nOffsetY = (short)((i / 2) * 32 - 96);
        b.wFormat = 5;
        b.pPixelData = BuildRunLengthBlock(32);
    }
    t->tWall.nSubTiles = 8;
    t->tWall.pSubTiles = t->aWallBlocks;
    return t;
}

// The lights: a smooth grid (one level a block), or a steep one (gradients), and one at full
// strength (the unlit path).
static void SetTileLights(TestTiles * t, int nStyle) {
    for (int i = 0; i < 12 * 8; i++) {
        int nLevel = nStyle == 0 ? 120 + (i % 3) : nStyle == 1 ? TileRandom() : 255;
        memset(&t->aLight[i], 0, sizeof(t->aLight[i]));
        t->aLight[i].sLight.nIntensity = (BYTE)nLevel;
    }
    for (int i = 0; i < 8; i++) {
        t->aColumnLight[i] = nStyle == 0 ? 90u : nStyle == 1 ? (DWORD)TileRandom() | 0xAB00u : 0xFFu;
    }
}

static void DrawTiles(D2RendererFunctionsStrc * pTable, TestTiles * t, int nFrame) {
    const int nW = gnUniBackBufferWidth, nH = gnUniBackBufferHeight;
    // Across the screen and over each edge (and under the control panel's band at the bottom).
    const int aX[] = {-40, 60, 200, 330, nW - 70, nW + 10};
    const int aY[] = {-50, 40, 180, nH - 90, nH - 30};
    s_nTileSeed = 1000u + (uint32_t)nFrame;  // the same lights when a frame is drawn again
    int n = 0;
    for (int y : aY) {
        for (int x : aX) {
            SetTileLights(t, (n + nFrame) % 3);
            int nPanels = (n / 5 + nFrame) % 3;
            pTable->nfpDrawGroundTile(&t->tFloor, t->aLight, x + 0x50, y, 0, 0, 0xFF, nPanels, nullptr);
            pTable->nfpDrawWallTile(&t->tWall, x + 20, y + 40, (D2GfxLightStrc *)t->aColumnLight, nPanels);
            const BYTE anAlpha[] = {0xFF, 0x90, 0x50, 0x20};
            pTable->nfpDrawTransWallTile(&t->tWall, x + 50, y + 70, (D2GfxLightStrc *)t->aColumnLight, nPanels,
                                         anAlpha[n % 4]);
            gpUniSettings->bBlendedShadows = n & 1;
            pTable->nfpDrawShadowTile(&t->tWall, x + 5, y + 100, 0, nPanels);
            n++;
        }
    }
    gpUniSettings->bBlendedShadows = 0;
}

// The pixel the presented frame has at (nX, nY) of the renderer's output, as ARGB8888.
// The picture as presented, from whichever presenter drew it (D2Gpu or the SDL renderer).
static bool ReadPresented(SDL_Window * pWindow, SDL_Surface ** ppOut) {
    (void)pWindow;
    *ppOut = SdlReadPresented();
    return *ppOut != nullptr;
}

static uint32_t PixelAt(SDL_Surface * pSurface, int nX, int nY) {
    return *(const uint32_t *)((const uint8_t *)pSurface->pixels + (size_t)nY * (size_t)pSurface->pitch + (size_t)nX * 4);
}

static uint32_t Argb(BYTE nIndex) {
    return 0xFF000000u | (uint32_t)s_aPalette[nIndex].peRed << 16 | (uint32_t)s_aPalette[nIndex].peGreen << 8 |
           s_aPalette[nIndex].peBlue;
}

// ---- Post-processing (--gpu; post.frag, Win32Posix_Post) ----

struct PostRgb {
    float r, g, b;
};

static PostRgb PostOf(uint32_t n) {
    return PostRgb{(float)((n >> 16) & 0xFF) / 255.0f, (float)((n >> 8) & 0xFF) / 255.0f, (float)(n & 0xFF) / 255.0f};
}

static float PostClamp(float f) {
    return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

// post.frag's grading, on the CPU.
static PostRgb PostGrade(PostRgb c, const Win32PosixPost & p) {
    float * a[3] = {&c.r, &c.g, &c.b};
    for (float * f : a) {
        *f = powf(PostClamp(*f), 1.0f / p.fGamma);
        *f = (*f - 0.5f) * p.fContrast + 0.5f + p.fBrightness;
    }
    float l = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
    for (float * f : a) {
        *f = l + (*f - l) * p.fSaturation;
    }
    return c;
}

static bool PostNear(uint32_t nGot, PostRgb tWant, int * pnWorst) {
    int nWorst = 0;
    const float af[3] = {tWant.r, tWant.g, tWant.b};
    for (int i = 0; i < 3; i++) {
        int nGot8 = (int)((nGot >> (16 - 8 * i)) & 0xFF);
        int nWant8 = (int)(PostClamp(af[i]) * 255.0f + 0.5f);
        nWorst = abs(nGot8 - nWant8) > nWorst ? abs(nGot8 - nWant8) : nWorst;
    }
    *pnWorst = nWorst > *pnWorst ? nWorst : *pnWorst;
    return nWorst <= 2;
}

template <typename AtFn>
static void CheckPost(D2RendererFunctionsStrc * pTable, SDL_Window * pWindow, D2GfxDataStrc * pSprite, int nVx, int nVy,
                      int nVw, int nVh, AtFn At) {
    Win32PosixPost tPost;
    CHECK(Win32Posix_ParsePost("crt,vignette=0,sharpen=9", &tPost) && tPost.fScanlines == 0.35f &&
              tPost.fVignette == 0.0f && tPost.fSharpen == 2.0f && tPost.fGamma == 1.1f,
          "D2_POST's list: a preset, then values over it, clamped");
    CHECK(!Win32Posix_ParsePost("glow=1", &tPost) && !Win32Posix_ParsePost("bogus", &tPost), "unknown names refused");
    if (nVw != 1280 || nVh != 960) {
        printf("SKIP: post-processing needs the 2x viewport (%dx%d)\n", nVw, nVh);
        return;
    }
    SDL_Surface * pShot = nullptr;
    // A pixel's block on screen at 2x: its top left.
    auto Sx = [&](int x) { return nVx + 2 * x; };
    auto Sy = [&](int y) { return nVy + 2 * y; };

    // Grading: every sampled pixel as the CPU grades it; the bars stay black.
    Win32PosixPost tGrade = {0.0f, 0.0f, 0.0f, 0.0f, 0.1f, 1.5f, 0.5f, 1.4f};
    GpuPresentSetPost(&tGrade);
    DrawScene(pTable, pSprite, 0);
    if (ReadPresented(pWindow, &pShot)) {
        int nBad = 0, nWorst = 0, nChanged = 0;
        for (int y = 1; y < 479; y += 7) {
            for (int x = 1; x < 639; x += 5) {
                uint32_t nGot = PixelAt(pShot, Sx(x) + 1, Sy(y) + 1);
                nBad += !PostNear(nGot, PostGrade(PostOf(Argb(At(x, y))), tGrade), &nWorst);
                nChanged += nGot != Argb(At(x, y));
            }
        }
        CHECK(nBad == 0 && nChanged > 100, "graded: %d sampled pixels off (worst by %d), %d changed", nBad, nWorst,
              nChanged);
        CHECK(nVx == 0 || PixelAt(pShot, nVx / 2, 480) == 0xFF000000u, "graded: the bar stays black");
        SDL_DestroySurface(pShot);
    }

    // Sharpen: each pixel against its four neighbours, one game pixel away.
    Win32PosixPost tSharp = {0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    GpuPresentSetPost(&tSharp);
    DrawScene(pTable, pSprite, 0);
    if (ReadPresented(pWindow, &pShot)) {
        int nBad = 0, nWorst = 0, nChanged = 0;
        for (int y = 1; y < 479; y += 3) {
            for (int x = 1; x < 639; x += 3) {
                PostRgb c = PostOf(Argb(At(x, y)));
                PostRgb n[4] = {PostOf(Argb(At(x + 1, y))), PostOf(Argb(At(x - 1, y))), PostOf(Argb(At(x, y + 1))),
                                PostOf(Argb(At(x, y - 1)))};
                PostRgb w = {c.r + 0.5f * (c.r - 0.25f * (n[0].r + n[1].r + n[2].r + n[3].r)),
                             c.g + 0.5f * (c.g - 0.25f * (n[0].g + n[1].g + n[2].g + n[3].g)),
                             c.b + 0.5f * (c.b - 0.25f * (n[0].b + n[1].b + n[2].b + n[3].b))};
                uint32_t nGot = PixelAt(pShot, Sx(x), Sy(y));
                nBad += !PostNear(nGot, w, &nWorst);
                nChanged += nGot != Argb(At(x, y));
            }
        }
        CHECK(nBad == 0 && nChanged > 20, "sharpened: %d sampled pixels off (worst by %d), %d changed", nBad, nWorst,
              nChanged);
        SDL_DestroySurface(pShot);
    }

    // Scanlines at 1: both screen rows of a game row sit a quarter from its middle, sin(pi/4) bright.
    Win32PosixPost tLines = {0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    GpuPresentSetPost(&tLines);
    DrawScene(pTable, pSprite, 0);
    if (ReadPresented(pWindow, &pShot)) {
        int nBad = 0, nWorst = 0;
        for (int y = 0; y < 480; y += 7) {
            for (int x = 0; x < 640; x += 5) {
                PostRgb c = PostOf(Argb(At(x, y)));
                PostRgb w = {c.r * 0.7071f, c.g * 0.7071f, c.b * 0.7071f};
                nBad += !PostNear(PixelAt(pShot, Sx(x), Sy(y)), w, &nWorst);
                nBad += !PostNear(PixelAt(pShot, Sx(x) + 1, Sy(y) + 1), w, &nWorst);
            }
        }
        CHECK(nBad == 0, "scanlines: %d sampled pixels off (worst by %d)", nBad, nWorst);
        SDL_DestroySurface(pShot);
    }

    // Off again: the picture as the game drew it.
    GpuPresentSetPost(nullptr);
    DrawScene(pTable, pSprite, 0);
    if (ReadPresented(pWindow, &pShot)) {
        int nBad = 0;
        for (int y = 0; y < 480; y += 7) {
            for (int x = 0; x < 640; x += 5) {
                nBad += PixelAt(pShot, Sx(x), Sy(y)) != Argb(At(x, y));
            }
        }
        CHECK(nBad == 0, "post-processing off: %d sampled pixels differ", nBad);
        SDL_DestroySurface(pShot);
    }
}

// ---- HD text (--gpu-draw, "on"; gpuText.h) ----

static ::D2GfxHelperStrc * s_tHelpersForText;

// A font image: frame 0 an "H" (10 rows tall on the cel's bottom row, two stems and a bar), frame 1
// an "o", frame 2 a block (a character the TrueType font lacks); each 8 x 12, colour kTextMain.
constexpr BYTE kTextMain = 0x60;
constexpr int kGlyphW = 8, kGlyphH = 12;

static bool GlyphPixel(int nFrame, int x, int nRow) {  // nRow 0 is the bottom row
    switch (nFrame) {
        case 0:
            return nRow < 10 && (x == 1 || x == 2 || x == 5 || x == 6 || (nRow == 5 && x >= 1 && x <= 6));
        case 1:
            return nRow < 7 && x >= 1 && x <= 6 && (nRow == 0 || nRow == 6 || x == 1 || x == 6);
        default:
            return nRow < 8 && x >= 1 && x <= 6;
    }
}

static uint8_t * BuildFontDc6(size_t * pnSize) {
    const int nFrames = 3;
    std::vector<uint8_t> aBlocks[nFrames];
    for (int f = 0; f < nFrames; f++) {
        std::vector<uint8_t> & r = aBlocks[f];
        for (int nRow = 0; nRow < kGlyphH; nRow++) {
            int x = 0;
            while (x < kGlyphW) {
                int n = 0;
                if (!GlyphPixel(f, x, nRow)) {
                    while (x + n < kGlyphW && !GlyphPixel(f, x + n, nRow)) {
                        n++;
                    }
                    if (x + n < kGlyphW) {
                        r.push_back((uint8_t)(0x80 | n));
                    }
                } else {
                    while (x + n < kGlyphW && GlyphPixel(f, x + n, nRow)) {
                        n++;
                    }
                    r.push_back((uint8_t)n);
                    for (int i = 0; i < n; i++) {
                        r.push_back(kTextMain);
                    }
                }
                x += n;
            }
            r.push_back(0x80);
        }
    }
    size_t nSize = kDc6FileHeader + 4 * nFrames;
    for (int f = 0; f < nFrames; f++) {
        nSize += kDc6FileBlockHeader + aBlocks[f].size() + kDc6FileTerminator;
    }
    uint8_t * pFile = (uint8_t *)calloc(1, nSize);
    WriteLe32(pFile + 0x00, 6);
    WriteLe32(pFile + 0x04, 1);
    WriteLe32(pFile + 0x0c, 0xEEEEEEEE);
    WriteLe32(pFile + 0x10, 1);
    WriteLe32(pFile + 0x14, nFrames);
    size_t nAt = kDc6FileHeader + 4 * nFrames;
    for (int f = 0; f < nFrames; f++) {
        WriteLe32(pFile + kDc6FileHeader + 4 * f, (uint32_t)nAt);
        uint8_t * pBlock = pFile + nAt;
        WriteLe32(pBlock + 0x04, kGlyphW);
        WriteLe32(pBlock + 0x08, kGlyphH);
        WriteLe32(pBlock + 0x1c, (uint32_t)aBlocks[f].size());
        memcpy(pBlock + kDc6FileBlockHeader, aBlocks[f].data(), aBlocks[f].size());
        memset(pBlock + kDc6FileBlockHeader + aBlocks[f].size(), 0xEE, kDc6FileTerminator);
        nAt += kDc6FileBlockHeader + aBlocks[f].size() + kDc6FileTerminator;
    }
    *pnSize = nSize;
    return pFile;
}

// One character as D2Win draws it: the hint, then the frame through DrawShiftedImage.
static void DrawGlyph(D2RendererFunctionsStrc * pTable, DC6 * pFont, int nFrame, uint16_t wChar, int x, int y,
                      int nShift, bool bHint, DRAWMODE eMode = 5) {
    D2GfxDataStrc tGlyph = {};
    tGlyph.pDC6 = pFont;
    tGlyph.nFrameNumber = nFrame;
    D2GfxTextGlyphStrc tHint = {};
    tHint.pDC6 = pFont;
    tHint.nFrame = nFrame;
    tHint.nRefFrame = 0;
    tHint.wChar = wChar;
    tHint.nAdvance = 10;
    tHint.nFontSlot = 1;
    tHint.nLineHeight = 14;
    D2gfx::SetTextGlyph(bHint ? &tHint : nullptr);
    pTable->nfpDrawShiftedImage(&tGlyph, x, y, 0xFF, eMode, (GLOBALPALLETE)nShift);
}

constexpr BYTE kTextBack = 3, kTextCover = 5;

static void DrawTextScene(D2RendererFunctionsStrc * pTable, DC6 * pFont) {
    pTable->nfpBeginScene(1, 0, 0, 0);
    pTable->nfpClearScreen(0);
    RECT tAll = {0, 0, 640, 480};
    pTable->nfpDrawSolidRect(&tAll, kTextBack);
    DrawGlyph(pTable, pFont, 0, 'H', 100, 100, 0, true);    // HD
    DrawGlyph(pTable, pFont, 1, 'o', 110, 100, 2, true);    // HD, palette shift 2
    DrawGlyph(pTable, pFont, 0, 'H', 200, 100, 0, true);    // HD, half covered by the rect below
    RECT tCover = {204, 80, 230, 110};
    pTable->nfpDrawSolidRect(&tCover, kTextCover);
    DrawGlyph(pTable, pFont, 2, 0xFFFF, 300, 100, 0, true); // not in the font: D2's glyph
    DrawGlyph(pTable, pFont, 0, 'H', 400, 100, 0, false);   // no hint: D2's glyph
    DrawGlyph(pTable, pFont, 0, 'H', 500, 100, 0, true, 1); // HD at 50%
    D2gfx::SetTextGlyph(nullptr);
    pTable->fpEndScene1();
    pTable->fpEndScene2();
}

// Pixels in the rectangle (the shot's pixels) not of the background colour and their rows' span;
// how many are not a blend of the background and nArgb (nOff), and the strongest blend (fMax, 1:
// nArgb itself).
struct TextInk {
    int nPixels = 0, nTop = -1, nBottom = -1, nOff = 0;
    float fMax = 0;
};
static TextInk Ink(SDL_Surface * pShot, int x0, int y0, int x1, int y1, uint32_t nBack, uint32_t nArgb) {
    TextInk t;
    for (int y = y0; y < y1 && y < pShot->h; y++) {
        for (int x = x0; x < x1 && x < pShot->w; x++) {
            uint32_t n = *(const uint32_t *)((const uint8_t *)pShot->pixels + (size_t)y * pShot->pitch + (size_t)x * 4);
            if (n != nBack) {
                t.nPixels++;
                t.nTop = t.nTop < 0 ? y : t.nTop;
                t.nBottom = y;
                // n = back + a * (colour - back), channel by channel, within rounding.
                float fNum = 0, fDen = 0, afD[3], afP[3];
                for (int c = 0; c < 3; c++) {
                    afD[c] = (float)((nArgb >> (c * 8)) & 0xFF) - (float)((nBack >> (c * 8)) & 0xFF);
                    afP[c] = (float)((n >> (c * 8)) & 0xFF) - (float)((nBack >> (c * 8)) & 0xFF);
                    fNum += afD[c] * afP[c];
                    fDen += afD[c] * afD[c];
                }
                float a = fDen > 0 ? fNum / fDen : 0;
                bool bOff = false;
                for (int c = 0; c < 3; c++) {
                    bOff |= afP[c] - a * afD[c] > 2.5f || a * afD[c] - afP[c] > 2.5f;
                }
                t.nOff += bOff;
                t.fMax = a > t.fMax ? a : t.fMax;
            }
        }
    }
    return t;
}

static void CheckHdText(D2RendererFunctionsStrc * pTable, SDL_Window * pWindow, HWND hWnd) {
    const char * szFont = getenv("D2UNI_TEST_FONT");
    if (!szFont) {
        szFont = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf";
    }
    FILE * f = fopen(szFont, "rb");
    if (!f) {
        printf("SKIP: HD text: no font at %s (D2UNI_TEST_FONT)\n", szFont);
        return;
    }
    fclose(f);
    setenv("D2_FONT", szFont, 1);
    GpuTextReset();
    CHECK(GpuTextHasGlyph(1, 'H') && !GpuTextHasGlyph(1, 0xFFFF), "the font has H and not U+FFFF");
    s_tHelpersForText->nfpGetTextGlyph = &D2gfx::GetTextGlyph;

    size_t nSize = 0;
    uint8_t * pFile = BuildFontDc6(&nSize);
    DC6 * pFont = WidenDc6(pFile, nSize);
    free(pFile);
    DrawTextScene(pTable, pFont);

    // The frame: D2's glyph is drawn only where no TrueType one replaced it.
    static BYTE s_abRgbText[640 * 480 * 3];
    CHECK(pTable->nfpGetBackBuffer(s_abRgbText), "GetBackBuffer, HD text");
    auto Count = [&](int x0, int x1, BYTE n) {
        int c = 0;
        for (int y = 80; y < 110; y++) {
            for (int x = x0; x < x1; x++) {
                c += gpUniBackBuffer[y * 640 + x] == n;
            }
        }
        return c;
    };
    CHECK(Count(95, 125, kTextMain) == 0 && Count(195, 215, kTextMain) == 0 && Count(495, 515, kTextMain) == 0,
          "HD glyphs are not drawn into the frame");
    CHECK(Count(295, 315, kTextMain) > 30 && Count(395, 415, kTextMain) > 30,
          "D2's glyph for a character the font lacks, and without a hint (%d, %d)", Count(295, 315, kTextMain),
          Count(395, 415, kTextMain));

    // The picture at 1:1.
    SDL_Surface * pShot = nullptr;
    bool bShot = ReadPresented(pWindow, &pShot);
    CHECK(bShot, "the HD text shot");
    if (bShot) {
        const uint32_t nBack = Argb(kTextBack);
        TextInk tH = Ink(pShot, 95, 80, 110, 106, nBack, Argb(kTextMain));
        printf("HD text 1x: H %d pixels, rows %d-%d, strongest %.2f\n", tH.nPixels, tH.nTop, tH.nBottom, tH.fMax);
        CHECK(tH.nPixels > 20 && tH.nOff == 0 && tH.fMax > 0.9f,
              "the H is drawn in the font's colour (%d pixels, %d off it, strongest %.2f)", tH.nPixels, tH.nOff,
              tH.fMax);
        CHECK(tH.nBottom >= 99 && tH.nBottom <= 101 && tH.nBottom - tH.nTop + 1 >= 9 && tH.nBottom - tH.nTop + 1 <= 12,
              "the H stands on D2's baseline, as tall as D2's (rows %d-%d)", tH.nTop, tH.nBottom);
        TextInk tO = Ink(pShot, 110, 80, 122, 106, nBack, Argb(s_apGpuTables[0x34 + 2][kTextMain]));
        CHECK(tO.nPixels > 10 && tO.nOff == 0 && tO.fMax > 0.9f,
              "the o in the shifted colour (%d pixels, %d off it, strongest %.2f)", tO.nPixels, tO.nOff, tO.fMax);
        // Covered: right of x 204 only the rect shows.
        TextInk tLeft = Ink(pShot, 195, 80, 204, 106, nBack, Argb(kTextMain));
        TextInk tRight = Ink(pShot, 204, 80, 230, 110, Argb(kTextCover), Argb(kTextMain));
        CHECK(tLeft.nPixels > 5 && tRight.nPixels == 0,
              "a rect drawn after the text covers it (%d left, %d under the rect)", tLeft.nPixels, tRight.nPixels);
        TextInk tHalf = Ink(pShot, 495, 80, 510, 106, nBack, Argb(kTextMain));
        CHECK(tHalf.nPixels > 20 && tHalf.nOff == 0 && tHalf.fMax > 0.4f && tHalf.fMax < 0.56f,
              "the 50%% H is half blended (%d pixels, %d off, strongest %.2f)", tHalf.nPixels, tHalf.nOff, tHalf.fMax);
        SDL_DestroySurface(pShot);
    }

    // At 2x: drawn at the window's resolution, twice as tall, not a scaled 1x glyph.
    SDL_SetWindowSize(pWindow, 1280, 960);
    MSG tMsg;
    while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&tMsg);
    }
    int nVx = 0, nVy = 0, nVw = 0, nVh = 0;
    Win32Posix_GetViewport(hWnd, &nVx, &nVy, &nVw, &nVh);
    DrawTextScene(pTable, pFont);
    bShot = nVw == 1280 && nVh == 960 && ReadPresented(pWindow, &pShot);
    CHECK(bShot, "the 2x HD text shot (%dx%d)", nVw, nVh);
    if (bShot) {
        TextInk tH = Ink(pShot, 190, 160, 220, 212, Argb(kTextBack), Argb(kTextMain));
        printf("HD text 2x: H %d pixels, rows %d-%d\n", tH.nPixels, tH.nTop, tH.nBottom);
        CHECK(tH.nBottom >= 199 && tH.nBottom <= 202 && tH.nBottom - tH.nTop + 1 >= 18 &&
                  tH.nBottom - tH.nTop + 1 <= 23,
              "the 2x H is twice as tall on the baseline (rows %d-%d)", tH.nTop, tH.nBottom);
        // Odd rows differ from the even ones above them somewhere: not a doubled 1x picture.
        int nDiffer = 0;
        for (int y = 161; y < 212; y += 2) {
            for (int x = 190; x < 220; x++) {
                nDiffer += PixelAt(pShot, x, y) != PixelAt(pShot, x, y - 1);
            }
        }
        CHECK(nDiffer > 0, "the 2x text is rasterised at 2x");
        SDL_DestroySurface(pShot);
    }
    SDL_SetWindowSize(pWindow, 640, 480);
    while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&tMsg);
    }
    unsetenv("D2_FONT");
    GpuTextReset();
    free(pFont);
}

// ---- HD asset packs (--gpu-draw, "on"; gpuHd.h) ----

// bLit: a fourth draw at light level 0x40 (palette table 11, which the caller sets).
static void DrawHdScene(D2RendererFunctionsStrc * pTable, D2GfxDataStrc * pSprite, bool bLit) {
    pTable->nfpBeginScene(1, 0, 0, 0);
    pTable->nfpClearScreen(0);
    RECT tAll = {0, 0, 640, 480};
    pTable->nfpDrawSolidRect(&tAll, kTextBack);
    // The 24x20 frame at offset (2, -1): x 102-125, rows 80-99, and so on.
    pTable->nfpDrawImage(pSprite, 100, 100, 0xFF, 5, nullptr);
    pTable->nfpDrawImage(pSprite, 200, 100, 0xFF, 5, nullptr);
    RECT tCover = {214, 70, 240, 110};
    pTable->nfpDrawSolidRect(&tCover, kTextCover);
    pTable->nfpDrawImage(pSprite, 300, 100, 0xFF, 1, nullptr);  // 50%
    if (bLit) {
        pTable->nfpDrawImage(pSprite, 400, 100, 0x40, 5, nullptr);
        pTable->nfpDrawImage(pSprite, 500, 100, 0xFF, 5, s_apGpuTables[0x10]);  // a palette shift: D2's own
    }
    pTable->fpEndScene1();
    pTable->fpEndScene2();
}

static std::vector<std::string> PngsIn(const char * szDir) {
    std::vector<std::string> a;
    int nCount = 0;
    char ** apNames = SDL_GlobDirectory(szDir, "*.png", 0, &nCount);
    for (int i = 0; apNames && i < nCount; i++) {
        a.push_back(std::string(szDir) + "/" + apNames[i]);
    }
    SDL_free(apNames);
    return a;
}

// The pack's picture of the test frame at 2x: magenta and cyan by texel.
static uint32_t HdChecker(int x, int y) {
    return ((x + y) & 1) ? 0xFF00FFFFu : 0xFFFF00FFu;
}

static void CheckHdPack(D2RendererFunctionsStrc * pTable, SDL_Window * pWindow, D2GfxDataStrc * pSprite) {
    const char * szTmp = getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp";
    char szRoot[512];
    snprintf(szRoot, sizeof(szRoot), "%s/d2uni_hd_XXXXXX", szTmp);
    if (!mkdtemp(szRoot)) {
        printf("SKIP: HD packs: no temporary folder in %s\n", szTmp);
        return;
    }
    std::string sDump = std::string(szRoot) + "/dump", sPack = std::string(szRoot) + "/pack";
    SDL_CreateDirectory(sPack.c_str());

    // The dump: the one frame drawn, the right way up, in the palette's colours.
    setenv("D2_HD", "0", 1);
    setenv("D2_HD_DUMP", sDump.c_str(), 1);
    GpuHdReset();
    DrawHdScene(pTable, pSprite, false);
    std::vector<std::string> aDumped = PngsIn(sDump.c_str());
    CHECK(aDumped.size() == 1, "one frame dumped (%d)", (int)aDumped.size());
    if (aDumped.size() != 1) {
        return;
    }
    std::string sName = aDumped[0].substr(aDumped[0].rfind('/') + 1);
    int nW = 0, nH = 0, nChannels = 0;
    stbi_uc * pDumped = stbi_load(aDumped[0].c_str(), &nW, &nH, &nChannels, 4);
    CHECK(pDumped && nW == 24 && nH == 20 && sName.size() == 20, "the dump %s is 24x20 (%dx%d)", sName.c_str(), nW, nH);
    if (pDumped && nW == 24 && nH == 20) {
        // Top row: the diamond's tip, stored last (row 19: colours 0x33 and 0x73 at x 11, 12).
        const stbi_uc * p = pDumped + (0 * 24 + 12) * 4;
        uint32_t nTip = 0xFF000000u | (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
        CHECK(p[3] == 0xFF && nTip == Argb(0x73) && pDumped[3] == 0,
              "the dump: the tip on top in colour 0x73 (%08x, alpha %d), the corner clear", nTip, p[3]);
        const stbi_uc * q = pDumped + (19 * 24 + 11) * 4;
        uint32_t nBase = 0xFF000000u | (uint32_t)q[0] << 16 | (uint32_t)q[1] << 8 | q[2];
        CHECK(q[3] == 0xFF && nBase == Argb(0x20), "the dump: the bottom row in colour 0x20 (%08x)", nBase);
    }
    stbi_image_free(pDumped);

    // The pack: a 48x40 picture under that name.
    std::vector<uint8_t> aPicture(48 * 40 * 4);
    for (int y = 0; y < 40; y++) {
        for (int x = 0; x < 48; x++) {
            uint32_t n = HdChecker(x, y);
            uint8_t * p = &aPicture[(size_t)(y * 48 + x) * 4];
            p[0] = (uint8_t)(n >> 16);
            p[1] = (uint8_t)(n >> 8);
            p[2] = (uint8_t)n;
            p[3] = 0xFF;
        }
    }
    CHECK(stbi_write_png((sPack + "/" + sName).c_str(), 48, 40, 4, aPicture.data(), 48 * 4) != 0, "the pack's picture");
    unsetenv("D2_HD_DUMP");
    setenv("D2_HD", sPack.c_str(), 1);
    GpuHdReset();

    SDL_SetWindowSize(pWindow, 1280, 960);
    MSG tMsg;
    while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&tMsg);
    }
    // A light table that halves each index: the tint is each channel's average through it
    // against the palette's own (gpuHd.h).
    static BYTE s_abLight[256];
    uint32_t anLit[3] = {}, anBase[3] = {}, anTint[3];
    for (int i = 0; i < 256; i++) {
        s_abLight[i] = (BYTE)(i >> 1);
        for (int c = 0; c < 3 && i > 0; c++) {
            anBase[c] += (Argb((BYTE)i) >> (8 * c)) & 0xFF;
            anLit[c] += (Argb((BYTE)(i >> 1)) >> (8 * c)) & 0xFF;
        }
    }
    for (int c = 0; c < 3; c++) {
        anTint[c] = anBase[c] ? (anLit[c] * 255u + anBase[c] / 2) / anBase[c] : 255u;
        anTint[c] = anTint[c] > 255u ? 255u : anTint[c];
    }
    printf("HD packs: the light table's tint %u %u %u (blue, green, red)\n", anTint[0], anTint[1], anTint[2]);
    BYTE * pSavedLight = gapUniPaletteTables[11];
    gapUniPaletteTables[11] = s_abLight;
    DrawHdScene(pTable, pSprite, true);
    gapUniPaletteTables[11] = pSavedLight;
    static BYTE s_abRgbHd[640 * 480 * 3];
    CHECK(pTable->nfpGetBackBuffer(s_abRgbHd), "GetBackBuffer, HD packs");
    CHECK(gpUniBackBuffer[90 * 640 + 112] == kTextBack && gpUniBackBuffer[99 * 640 + 113] == kTextBack,
          "the replaced frame is not drawn into the 8-bit frame");
    CHECK(gpUniBackBuffer[90 * 640 + 513] != kTextBack, "a draw with a palette shift keeps D2's frame");
    SDL_Surface * pShot = nullptr;
    if (ReadPresented(pWindow, &pShot)) {
        CHECK(pShot->w == 1280 && pShot->h == 960, "HD shot %dx%d", pShot->w, pShot->h);
        int nBad = 0, nCovered = 0, nHalf = 0, nLit = 0;
        const uint32_t nBack = Argb(kTextBack);
        for (int y = 0; y < 40; y++) {
            for (int x = 0; x < 48; x++) {
                // Solid, texel for texel at 2x, corners too (the picture is opaque there).
                nBad += PixelAt(pShot, 204 + x, 160 + y) != HdChecker(x, y);
                // The second: the rect drawn after it covers its right part (x 214 on).
                uint32_t nSecond = PixelAt(pShot, 404 + x, 160 + y);
                nCovered += 404 + x < 428 ? nSecond != HdChecker(x, y) : nSecond != Argb(kTextCover);
                // 50%: half of it over the background.
                uint32_t nThird = PixelAt(pShot, 604 + x, 160 + y), nWant = HdChecker(x, y);
                for (int c = 0; c < 3; c++) {
                    int nGot = (int)((nThird >> (8 * c)) & 0xFF);
                    int nMix = (int)(((nWant >> (8 * c)) & 0xFF) + ((nBack >> (8 * c)) & 0xFF)) / 2;
                    nHalf += abs(nGot - nMix) > 2;
                }
                // Lit: the picture times the light table's tint.
                uint32_t nFourth = PixelAt(pShot, 804 + x, 160 + y);
                for (int c = 0; c < 3; c++) {
                    int nGot = (int)((nFourth >> (8 * c)) & 0xFF);
                    int nTinted = (int)(((nWant >> (8 * c)) & 0xFF) * anTint[c] / 255u);
                    nLit += abs(nGot - nTinted) > 2;
                }
            }
        }
        CHECK(nBad == 0, "the HD picture replaces the frame at 2x: %d pixels off", nBad);
        CHECK(nCovered == 0, "a rect drawn after it covers it: %d pixels off", nCovered);
        CHECK(nHalf == 0, "the 50%% draw is half blended: %d channels off", nHalf);
        CHECK(nLit == 0, "the lit draw is tinted by its light table: %d channels off", nLit);
        if (const char * szShot = getenv("D2UNI_TEST_HD_SHOT")) {
            SDL_SaveBMP(pShot, szShot);
        }
        SDL_DestroySurface(pShot);
    }
    SDL_SetWindowSize(pWindow, 640, 480);
    while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
        DispatchMessageA(&tMsg);
    }
    unsetenv("D2_HD");
    GpuHdReset();
    remove((sPack + "/" + sName).c_str());
    remove(aDumped[0].c_str());
    rmdir(sPack.c_str());
    rmdir(sDump.c_str());
    rmdir(szRoot);
}

static LRESULT __stdcall TestWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    return DefWindowProcA(hWnd, uMsg, wParam, lParam);
}

static BOOL TestInGame(void) {
    return TRUE;
}

int main(int argc, char ** argv) {
    bool bLive = argc > 1 && strcmp(argv[1], "--live") == 0;
    // --gpu: the same checks through D2Gpu, on SDL's offscreen video driver (which has a Vulkan
    // swapchain where a Vulkan driver is installed: Mesa's lavapipe will do). Without it the SDL
    // renderer's path is tested.
    // --gpu-draw: as --gpu, with D2Uni's draws also recorded and run by D2Gpu's compositor
    // (D2_GPU_DRAW=shadow), whose frames must match the software renderer's pixel for pixel; then
    // the compositor alone ("on").
    bool bGpuDraw = argc > 1 && strcmp(argv[1], "--gpu-draw") == 0;
    bool bGpu = bGpuDraw || (argc > 1 && strcmp(argv[1], "--gpu") == 0);
    if (bGpuDraw) {
        setenv("D2_GPU_DRAW", "shadow", 1);
    }
    setenv("D2_RENDERER", bGpu || bLive ? "gpu" : "sdl", 1);
    int nSeconds = bLive && argc > 2 ? atoi(argv[2]) : 5;
    const char * szShot = bLive && argc > 3 ? argv[3] : nullptr;
    if (!bLive) {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, bGpu ? "offscreen" : "dummy");
    }
    setenv("D2_POSIX_TOUCH", "1", 1);  // the touch buttons, drawn and checked below
    setenv("D2_WIDE", "16:9", 1);      // mode 3 is widescreen (1066 x 600), checked last

    // The sprite.
    size_t nFileSize = 0;
    uint8_t * pFile = nullptr;
    const char * szDc6 = getenv("D2UNI_TEST_DC6");
    if (szDc6) {
        FILE * f = fopen(szDc6, "rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            nFileSize = (size_t)ftell(f);
            fseek(f, 0, SEEK_SET);
            pFile = (uint8_t *)malloc(nFileSize);
            nFileSize = fread(pFile, 1, nFileSize, f);
            fclose(f);
        }
        CHECK(pFile != nullptr, "cannot read %s", szDc6);
    }
    if (!pFile) {
        pFile = BuildDc6File(&nFileSize);
    }
    DC6 * pDc6 = WidenDc6(pFile, nFileSize);
    CHECK(pDc6 != nullptr, "not a DC6 image");
    if (!pDc6) {
        return 1;
    }
    D2GfxDataStrc tSprite = {};
    tSprite.pDC6 = pDc6;

    // The window D2gfx would make.
    WNDCLASSA tClass = {};
    tClass.lpfnWndProc = TestWndProc;
    tClass.lpszClassName = "D2UniTest";
    CHECK(RegisterClassA(&tClass) != 0, "RegisterClassA");

    D2RendererFunctionsStrc * pTable = &UniFunctionTable;
    D2GfxSettingsStrc & s_tSettings = D2GFXRenderedData;
    s_tSettings.bVSync = bLive ? 1 : 0;
    static ::D2GfxHelperStrc s_tHelpers = {};
    s_tHelpersForText = &s_tHelpers;
    s_tHelpers.nfpFillYBufferTable = (::fpFillYBufferTable)TestFillYBufferTable;
    // D2gfx's own tile blitters (D2GFXTiles.cpp), as D2gfx hands them to a renderer.
    s_tHelpers.nfpDrawVisTile = &D2gfx::DrawVisTile;
    s_tHelpers.nfpDrawGroundTile = (decltype(s_tHelpers.nfpDrawGroundTile))&D2gfx::DrawGroundTile;
    s_tHelpers.nfpDrawWallTile = &D2gfx::DrawWallTile;
    s_tHelpers.nfpDrawBlendedVisTile = &D2gfx::DrawBlendedVisTile;
    s_tHelpers.nfpDrawRoofTile = &D2gfx::DrawRoofTile;
    s_tHelpers.nfpGetTileState = &D2gfx::GetTileState;
    D2gfx::InitRenderFuncs();

    CHECK(pTable->nfpSetOption(8, 1), "SetOption 8");
    CHECK(gnUniMode == UNIMODE_SDL, "gnUniMode %d", gnUniMode);
    CHECK(pTable->nfpInitialize(nullptr), "Initialize (UniDetect)");
    CHECK(pTable->nfpInitPerspective(&s_tSettings, &s_tHelpers), "InitPerspective (UniInit)");
    CHECK(ghUniColorTable && (*ghUniColorTable)->ctSize == 255, "the colour table");

    HWND hWnd = CreateWindowExA(0, "D2UniTest", "D2Uni on SDL3", 0xcb0000, 0, 0, 640, 480, nullptr, nullptr,
                                nullptr, nullptr);
    CHECK(hWnd != nullptr, "CreateWindowExA");
    ShowWindow(hWnd, 1);
    CHECK(pTable->nfpCreateWindow(hWnd, 0), "CreateWindow (UniCreateSurface)");
    if (bGpu) {
        if (!GpuPresentActive()) {
            printf("SKIP: no GPU device here (a Vulkan driver, or Metal)\n");
            return 0;
        }
        printf("D2Gpu on %s\n", GpuPresentDriver());
        if (bGpuDraw && !UniGpuRecording()) {
            printf("SKIP: no GPU compositor here\n");
            return 0;
        }
    }
    int nWidth = 0, nHeight = 0;
    pTable->nfpGetScreenSize(&nWidth, &nHeight);
    CHECK(nWidth == 640 && nHeight == 480, "screen %dx%d", nWidth, nHeight);
    CHECK(gnUniBackBufferDepth == 8 && gnUniBackBufferWidth == 640, "back buffer %d bits, %d wide",
          gnUniBackBufferDepth, gnUniBackBufferWidth);

    BuildPalette(0);
    pTable->nfpSetPalette(s_aPalette);
    for (int i = 0; i < 256; i++) {
        s_abRemap[i] = (BYTE)(200 + i);
        for (int j = 0; j < 256; j++) {
            s_abBlend[i * 256 + j] = (BYTE)(i + j);
        }
    }
    s_apTables[0x41] = s_abRemap; // draw mode 3
    s_apTables[2] = s_abBlend;    // draw mode 0
    pTable->nfpSetPaletteTable(s_apTables);
    CHECK(gapUniPaletteTables[0x41] == s_abRemap && gapUniPaletteTables[2] == s_abBlend &&
              gapUniPaletteTables[71] == nullptr,
          "the palette tables are copied pointer by pointer");

    SDL_Window * pWindow = Win32Posix_GetSdlWindow(hWnd);
    CHECK(pWindow != nullptr, "the SDL window");

    if (bLive) {
        const char * szPal = getenv("D2UNI_TEST_PAL");
        FILE * f = szPal ? fopen(szPal, "rb") : nullptr;
        if (f) {
            s_bPalFile = fread(s_abPalFile, 1, sizeof(s_abPalFile), f) == sizeof(s_abPalFile);
            fclose(f);
        }
        Uint64 nEnd = SDL_GetTicks() + (Uint64)nSeconds * 1000;
        int nFrame = 0;
        MSG tMsg;
        while (SDL_GetTicks() < nEnd) {
            while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
                DispatchMessageA(&tMsg);
            }
            BuildPalette(nFrame);
            pTable->nfpSetPalette(s_aPalette);
            DrawScene(pTable, &tSprite, nFrame++);
        }
        if (szShot) {
            SDL_Surface * pShot = nullptr;
            CHECK(ReadPresented(pWindow, &pShot) && SDL_SaveBMP(pShot, szShot), "the shot: %s", SDL_GetError());
            if (pShot) {
                printf("shot: %dx%d -> %s\n", pShot->w, pShot->h, szShot);
                SDL_DestroySurface(pShot);
            }
        }
        printf("live: %d frames in %d s (%s)\n", nFrame, nSeconds,
               SDL_GetRendererName(SDL_GetRenderer(pWindow)));
    } else {
        DrawScene(pTable, &tSprite, 0);

        // The 8-bit back buffer, slot by slot.
        CHECK(s_pYBufferBits == nullptr, "EndScene1 drops D2gfx's row table");
        const BYTE * pBack = gpUniBackBuffer;
        auto At = [&](int nX, int nY) { return pBack[nY * gnUniBackBufferWidth + nX]; };
        CHECK(At(10, 10) == 7 && At(49, 29) == 7 && At(50, 30) == 0 && At(9, 10) == 0, "DrawSolidRect");
        CHECK(At(0, 100) == 9 && At(99, 100) == 9 && At(100, 100) == 0, "DrawLine");
        CHECK(At(200, 200) == 11 && At(259, 200) == 11 && At(200, 239) == 11 && At(230, 220) == 0, "DrawRectEx");
        CHECK(At(300, 10) == 200 && At(339, 49) == 200 && At(340, 10) == 0, "DrawSolidRectEx through the remap");
        CHECK(At(400, 10) == 5 && At(439, 49) == 5, "DrawSolidRectEx through the blend table");
        CHECK(At(497, 397) == 13 && At(503, 403) == 13 && At(504, 404) == 0, "DrawSolidSquare");

        // The sprite against the independent decode.
        static BYTE s_abExpected[640 * 480];
        memset(s_abExpected, 0, sizeof(s_abExpected));
        const DC6Block * pBlock = pDc6->pBlocks[0];
        DecodeFrame(pBlock, s_abExpected, 640, 320 + pBlock->nOffsetX, 300 + pBlock->nOffsetY, 480);
        int nSpriteBad = 0, nSpritePixels = 0;
        for (int y = 0; y < 480; y++) {
            for (int x = 0; x < 640; x++) {
                if (s_abExpected[y * 640 + x]) {
                    nSpritePixels++;
                    nSpriteBad += At(x, y) != s_abExpected[y * 640 + x];
                }
            }
        }
        CHECK(nSpritePixels > 0 && nSpriteBad == 0, "DrawImage: %d of %d sprite pixels differ", nSpriteBad,
              nSpritePixels);

        // The screenshot slot: 24-bit rows through the colour table.
        static BYTE s_abRgb[640 * 480 * 3];
        CHECK(pTable->nfpGetBackBuffer(s_abRgb), "GetBackBuffer");
        const BYTE * pRgb = &s_abRgb[(10 * 640 + 10) * 3];
        CHECK(pRgb[0] == s_aPalette[7].peRed && pRgb[1] == s_aPalette[7].peGreen && pRgb[2] == s_aPalette[7].peBlue,
              "GetBackBuffer RGB %02x%02x%02x", pRgb[0], pRgb[1], pRgb[2]);

        // The presented frame, 1:1.
        SDL_Surface * pShot = nullptr;
        CHECK(ReadPresented(pWindow, &pShot), "SDL_RenderReadPixels: %s", SDL_GetError());
        if (pShot) {
            CHECK(pShot->w == 640 && pShot->h == 480, "output %dx%d", pShot->w, pShot->h);
            int nBad = 0;
            for (int y = 0; y < 480 && pShot->h == 480; y++) {
                for (int x = 0; x < 640 && pShot->w == 640; x++) {
                    nBad += PixelAt(pShot, x, y) != Argb(At(x, y));
                }
            }
            CHECK(nBad == 0, "%d presented pixels are not the palette's ARGB of the back buffer", nBad);
            SDL_DestroySurface(pShot);
        }

        // The palette changes, the frame follows.
        BuildPalette(40);
        pTable->nfpSetPalette(s_aPalette);
        DrawScene(pTable, &tSprite, 0);
        if (ReadPresented(pWindow, &pShot)) {
            CHECK(PixelAt(pShot, 10, 10) == Argb(7), "after SetPalette %08x", PixelAt(pShot, 10, 10));
            SDL_DestroySurface(pShot);
        }

        if (bGpuDraw) {
            // The tests above ran in shadow mode too: their frames compared equal.
            const UniGpuShadowStats * pStats = UniGpuShadow();
            CHECK(pStats->nCompared >= 2 && pStats->nDiffering == 0 && pStats->nSkipped == 0,
                  "the simple scenes on the GPU: %d frames, %d compared, %d differ, %d skipped", pStats->nFrames,
                  pStats->nCompared, pStats->nDiffering, pStats->nSkipped);

            BuildGpuTables();
            pTable->nfpSetPaletteTable(s_apGpuTables);
            DC6 * pFlippedDc6 = WidenDc6(pFile, nFileSize);
            for (int i = 0; i < pFlippedDc6->nDirections * pFlippedDc6->nFrames; i++) {
                pFlippedDc6->pBlocks[i]->nFlip ^= 1;
            }
            D2GfxDataStrc tFlipped = {};
            tFlipped.pDC6 = pFlippedDc6;
            // D2gfx's tile tables from the same palette tables, as its SetPaletteTable does.
            D2gfx::D2GFX::PaletteInitColorLookupTables(s_apGpuTables);
            TestTiles * pTiles = BuildTestTiles();
            // Frame by frame: no side panel, the left one, the right one; low quality in frame 4.
            auto TileFrame = [&](int nFrame) {
                D2gfx::D2GFX::gnGfxOverlayMode = (uint32_t)(nFrame % 3);
                D2GFXRenderedData.bLowQuality = nFrame == 4;
            };
            int nBefore = pStats->nDiffering;
            for (int nFrame = 0; nFrame < 6; nFrame++) {
                TileFrame(nFrame);
                DrawGpuScene(pTable, &tSprite, &tFlipped, nFrame, pTiles);
            }
            printf("GPU compositor: %d frames compared, %d commands in the last\n", pStats->nCompared,
                   pStats->nLastCommands);
            CHECK(pStats->nDiffering == nBefore && pStats->nSkipped == 0 && pStats->nLastCommands > 1000,
                  "the full scene on the GPU: %d frames differ (%d differing pixels in the last), %d commands",
                  pStats->nDiffering - nBefore, pStats->nLastDiffering, pStats->nLastCommands);

            // "on": the software renderer draws nothing; the GPU's frame is presented and read back.
            static BYTE s_abSoftware[640 * 480];
            memcpy(s_abSoftware, gpUniBackBuffer, sizeof(s_abSoftware));
            UniGpuSetMode(2);
            memset(gpUniBackBuffer, 0, sizeof(s_abSoftware));
            TileFrame(5);
            DrawGpuScene(pTable, &tSprite, &tFlipped, 5, pTiles);
            int nUntouched = 0;
            for (size_t i = 0; i < sizeof(s_abSoftware); i++) {
                nUntouched += gpUniBackBuffer[i] != 0;
            }
            CHECK(nUntouched == 0, "\"on\": the software renderer drew %d pixels", nUntouched);
            CHECK(pTable->nfpGetBackBuffer(s_abRgb), "GetBackBuffer, \"on\"");
            int nOnBad = 0;
            for (size_t i = 0; i < sizeof(s_abSoftware); i++) {
                nOnBad += gpUniBackBuffer[i] != s_abSoftware[i];
            }
            CHECK(nOnBad == 0, "\"on\": %d pixels of the GPU's frame differ from the software one", nOnBad);
            if (ReadPresented(pWindow, &pShot)) {
                int nBad = 0;
                for (int y = 0; y < 480 && pShot->h == 480; y++) {
                    for (int x = 0; x < 640 && pShot->w == 640; x++) {
                        nBad += PixelAt(pShot, x, y) != Argb(s_abSoftware[y * 640 + x]);
                    }
                }
                CHECK(pShot->w == 640 && nBad == 0, "\"on\": %d presented pixels differ", nBad);
                SDL_DestroySurface(pShot);
            }
            CheckHdText(pTable, pWindow, hWnd);
            CheckHdPack(pTable, pWindow, &tSprite);
            UniGpuSetMode(1);
            TileFrame(0);
            D2GFXRenderedData.bLowQuality = 0;
            pTable->nfpSetPaletteTable(s_apTables);
            free(pFlippedDc6);
        }

        // Scaled: a window 2.25 by 2 times the client, so the frame is 2x, centred.
        SDL_SetWindowSize(pWindow, 1440, 960);
        MSG tMsg;
        while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&tMsg);
        }
        int nVx = 0, nVy = 0, nVw = 0, nVh = 0;
        CHECK(Win32Posix_GetViewport(hWnd, &nVx, &nVy, &nVw, &nVh), "Win32Posix_GetViewport");
        printf("viewport in a 1440x960 window: %d,%d %dx%d\n", nVx, nVy, nVw, nVh);
        CHECK(nVw * 480 == nVh * 640, "the viewport keeps 4:3 (%dx%d)", nVw, nVh);
        DrawScene(pTable, &tSprite, 0);
        if (ReadPresented(pWindow, &pShot)) {
            CHECK(pShot->w == 1440 && pShot->h == 960, "scaled output %dx%d", pShot->w, pShot->h);
            if (pShot->w == 1440 && pShot->h == 960 && nVw > 0 && nVh > 0) {
                int nBad = 0;
                for (int y = 0; y < 480; y += 7) {
                    for (int x = 0; x < 640; x += 5) {
                        // the centre of the game pixel's block on screen
                        int sx = nVx + (2 * x + 1) * nVw / 1280;
                        int sy = nVy + (2 * y + 1) * nVh / 960;
                        nBad += PixelAt(pShot, sx, sy) != Argb(At(x, y));
                    }
                }
                CHECK(nBad == 0, "%d sampled scaled pixels differ", nBad);
                if (nVx > 0) {
                    CHECK(PixelAt(pShot, nVx / 2, 480) == 0xFF000000u, "the bar left of the frame is black: %08x",
                          PixelAt(pShot, nVx / 2, 480));
                }
            }
            SDL_DestroySurface(pShot);
        }
        if (GpuPresentActive()) {
            CheckPost(pTable, pWindow, &tSprite, nVx, nVy, nVw, nVh, At);
        }

        // Touch mode's buttons (UserOverlay.cpp) over the picture: a phone-shaped window (844 x 390
        // points), a finger to enter touch mode, a game running. D2UNI_TEST_OVERLAY_SHOT=<file.bmp>
        // keeps the frame to look at.
        SDL_SetWindowSize(pWindow, 844, 390);
        Win32Posix_SetTouchInGameQuery(TestInGame);
        SDL_Event tFinger;
        SDL_zero(tFinger);
        tFinger.type = SDL_EVENT_FINGER_DOWN;
        tFinger.tfinger.windowID = SDL_GetWindowID(pWindow);
        tFinger.tfinger.fingerID = 1;
        tFinger.tfinger.x = tFinger.tfinger.y = 0.5f;
        SDL_PushEvent(&tFinger);
        tFinger.type = SDL_EVENT_FINGER_CANCELED;
        SDL_PushEvent(&tFinger);
        while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&tMsg);
        }
        CHECK(Win32Posix_TouchMode(), "a finger enters touch mode");
        Win32PosixTouchButton aButtons[32];
        int nButtons = Win32Posix_TouchOverlayButtons(aButtons, 32);
        CHECK(nButtons == 22, "22 buttons to draw (%d)", nButtons);
        DrawScene(pTable, &tSprite, 0);
        if (ReadPresented(pWindow, &pShot)) {
            if (const char * szOverlayShot = getenv("D2UNI_TEST_OVERLAY_SHOT")) {
                SDL_SaveBMP(pShot, szOverlayShot);
            }
            float fScale = (float)pShot->w / 844.0f;
            int nOnButtons = 0;
            for (int i = 0; i < nButtons; i++) {
                // A point inside the box, off its label: not the black bars, not the game's pixel.
                int sx = (int)((aButtons[i].fX + 3) * fScale), sy = (int)((aButtons[i].fY + 3) * fScale);
                nOnButtons += PixelAt(pShot, sx, sy) != 0xFF000000u;
            }
            CHECK(nOnButtons == nButtons, "%d of %d buttons drawn", nOnButtons, nButtons);
            SDL_DestroySurface(pShot);
        }
        Win32Posix_SetTouchInGameQuery(nullptr);

        // Widescreen: mode 3 is Win32Posix_WideWidth x 600 (x 480 with D2_LARGE_UI=1, the large
        // layout), the sprites clip at its right edge, not 800's, and the frame is presented whole.
        const int nRows = Win32Posix_WideHeight();
        const bool bLarge = getenv("D2_LARGE_UI") && atoi(getenv("D2_LARGE_UI")) != 0;
        CHECK(nRows == (bLarge ? 480 : 600), "the wide mode's rows %d", nRows);
        int nWide = Win32Posix_WideWidth(nRows);
        CHECK(nWide == (bLarge ? 854 : 1066), "the 16:9 width %d", nWide);
        SetWindowPos(hWnd, HWND_NOTOPMOST, 0, 0, nWide, nRows, 0x16);  // as D2gfx's ResizeWindow does
        CHECK(pTable->nfpResizeWindow(hWnd, 3), "ResizeWindow to mode 3");
        pTable->nfpGetScreenSize(&nWidth, &nHeight);
        CHECK(nWidth == nWide && nHeight == nRows, "wide screen %dx%d", nWidth, nHeight);
        CHECK(gnUniBackBufferWidth == nWide, "wide back buffer %d", gnUniBackBufferWidth);
        while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
            DispatchMessageA(&tMsg);
        }
        pTable->nfpBeginScene(1, 0, 0, 0);
        pTable->nfpClearScreen(0);
        RECT tRight = {nWide - 30, 10, nWide - 10, 30};
        pTable->nfpDrawSolidRect(&tRight, 7);
        pTable->nfpDrawImage(&tSprite, nWide - 20, 300, 0xFF, 5, nullptr);
        pTable->fpEndScene1();
        pTable->fpEndScene2();
        pBack = gpUniBackBuffer;
        CHECK(At(nWide - 20, 20) == 7 && At(nWide - 31, 20) == 0, "a rect at the wide frame's right edge");
        int nRightSprite = 0;
        for (int y = 200; y < 400 && y < nRows; y++) {
            for (int x = 800; x < nWide; x++) {
                nRightSprite += At(x, y) != 0;
            }
        }
        CHECK(nWide == 800 || nRightSprite > 0, "the sprite is drawn right of x 800 (%d pixels)", nRightSprite);
        if (ReadPresented(pWindow, &pShot)) {
            CHECK(pShot->w == nWide && pShot->h == nRows, "wide output %dx%d", pShot->w, pShot->h);
            if (pShot->w == nWide && pShot->h == nRows) {
                CHECK(PixelAt(pShot, nWide - 20, 20) == Argb(7), "the right edge presented %08x",
                      PixelAt(pShot, nWide - 20, 20));
            }
            SDL_DestroySurface(pShot);
        }
    }

    CHECK(pTable->nfpDestroyWindow(), "DestroyWindow (UniCloseSurface)");
    CHECK(gpUniBackBuffer == nullptr && gnUniScreenWidth == 0, "the surface is down");
    CHECK(pTable->nfpRelease(), "Release");
    DestroyWindow(hWnd);
    free(pDc6);
    free(pFile);

    printf("%d checks, %d failures\n", s_nChecks, s_nFailures);
    return s_nFailures ? 1 : 0;
}

#endif // !defined(_WIN32) && D2_BACKEND_POSIX
