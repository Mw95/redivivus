// D2Gpu's compositor (docs/ios-port-plan.md, stage 4.1b): D2's drawing done on the GPU, in
// palette indices with D2's own tables, so the frame is the software renderer's pixel for pixel.
//
// D2Uni records each draw as a GpuCommand (uniGpu.cpp). At the end of the frame
// GpuCompositeFrame sorts the commands into 8x8 tiles of the screen, uploads what is new (the
// commands, the sources decoded since the last frame, the tables when they changed) and runs
// composite.comp over the frame, which stays on the GPU. The presenter then reads it from there
// (GpuFrame::bComposited), or the caller reads it back (GpuCompositeRead) to check it.
//
// Win32Posix build only.
#pragma once
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdint.h>

constexpr uint32_t kGpuNone = 0xFFFFFFFFu;

// One draw, as composite.comp reads it (16 words).
enum GpuCommandKind : uint32_t {
    kGpuFill = 0,       // the colour
    kGpuRemap = 1,      // the pixel there through the 256-entry table at nBlend
    kGpuFillBlend = 2,  // the colour over the pixel there through the 256x256 table at nBlend
    kGpuSprite = 3,     // a source through nShift, nLight, then nBlend over the pixel there
    kGpuShadow = 4,     // a source's shadow: every other row, sheared left, the colour (blended)
    kGpuTile = 5,       // a floor, wall or roof block (D2gfx's tile blitters): see below
};

// A tile (kGpuTile) uses the fields its own way. The rows go down from (nOriginX, nStartY);
// nDirY holds flags: the low 4 bits the light gradient's shift (0: no gradient), and
// kGpuTileBlendSourceMajor when the blend table is read [source][there] rather than [there][source];
// the high half is the tile clip's left edge. A tile source's pixels carry their run's first
// column in bits 9-15.
// With a gradient, nColor and nShift hold the row's light coordinates as two 16-bit halves each:
// x at row 0 and its step a row (signed, high half), then the same for y; nFirstRow is the line
// buffer's offset in the tables, and nLight the 49 light tables'. Without one, nLight is one light
// table (or kGpuNone) and nFirstRow 0.
constexpr int32_t kGpuTileBlendSourceMajor = 0x100;

struct GpuCommand {
    uint32_t nKind;
    int32_t nX0, nY0, nX1, nY1;  // the pixels it may touch; the ends exclusive, inside the frame
    int32_t nOriginX;            // the screen column of the source's column 0 (row 0's, a shadow)
    int32_t nStartY;             // the screen row of the first row drawn
    int32_t nDirY;               // +1: the rows go down; -1: up (DC6 cels are stored bottom up)
    uint32_t nSource;            // the source's first pixel (GpuSourceAdd)
    uint32_t nSourceWidth;
    int32_t nFirstRow;           // the source row drawn first
    int32_t nRows;               // how many rows are drawn
    uint32_t nColor;
    uint32_t nShift, nLight, nBlend;  // table byte offsets (GpuTables*) or kGpuNone
};
static_assert(sizeof(GpuCommand) == 64, "composite.comp reads 16 words a command");

// Whether the compositor can run (the presenter's device is up and the pipeline was made).
bool GpuCompositeAvailable();

// Sources: decoded pixels (index | 0x100 where covered), kept on the GPU, found by a key the
// caller makes from the source's contents. GpuSourceAdd copies them; both give the first pixel.
uint32_t GpuSourceFind(uint64_t nKey);
uint32_t GpuSourceAdd(uint64_t nKey, const uint16_t * pPixels, uint32_t nCount);
// Pixels held; GpuSourceReset drops them all (between frames only: commands hold offsets).
uint32_t GpuSourcePixels();
void GpuSourceReset();

// Tables: D2's palette tables, one block of bytes, uploaded when it changes. Inline tables (a
// unit's own palette shift) are added for one frame after it; both give byte offsets.
void GpuTablesSet(const uint8_t * pBytes, uint32_t nBytes);
uint32_t GpuTablesInline(const uint8_t * pBytes, uint32_t nBytes);

// Runs the frame's commands over the frame (nWidth x nHeight, kept from the last frame; made
// again, black, when the size changes). pSeed, when given, replaces the frame first (one index a
// byte). Submits the work; false when it could not.
bool GpuCompositeFrame(int nWidth, int nHeight, const GpuCommand * pCommands, int nCommands, const uint8_t * pSeed);
// The frame as it is after the last GpuCompositeFrame, one index a byte (waits for the GPU).
bool GpuCompositeRead(uint8_t * pOut);
// The frame's buffer (one index a word) and size, for the presenter.
SDL_GPUBuffer * GpuCompositeFrameBuffer(int * pnWidth, int * pnHeight);
// Per pixel of that frame, one word: the number of the last command of its frame that changed the
// pixel, plus 1; 0 when none did (HD text, gpuText.cpp, is hidden under what was drawn after it).
SDL_GPUBuffer * GpuCompositeWriterBuffer();

// Made and dropped with the presenter's device (gpuPresent.cpp).
bool GpuCompositeCreate(SDL_GPUDevice * pDevice);
void GpuCompositeDestroy();

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
