// GpuRenderer.cpp - the GPU renderer (GpuRenderer.h, docs/rendering-plan.md M1).
//
// The game draws as it does through D2Uni: sprites, tiles and primitives in palette indices,
// through the palette tables D2gfx hands the renderer. This renderer keeps that model and moves
// the work to the GPU:
//
//   - every draw is one instance: a screen rectangle, already clipped, and what to fill it with
//     (draw.vert, draw.frag). The fragment shader finds the texel each pixel shows by whole-pixel
//     arithmetic, so a sprite lands exactly where the software blitter puts it;
//   - sprites and tile blocks are decoded once into an atlas of (index, covered, light column)
//     texels, keyed by their content;
//   - the 256-entry palette tables (light levels, gamma, shifts, remaps) are rows of a table
//     texture, and the shader applies them exactly as FastCmp and D2gfx's tile blitters do,
//     including the floor and wall light ramps (D2gfx's line buffer, rebuilt per pixel);
//   - the 256x256 blend tables are not used: their draw modes become RGB blend states (25%, 50%
//     and 75% alpha, additive, multiplicative, the larger component), which is the one place the
//     result can differ from D2Uni (the "option A" of the plan: no 8-bit quantisation);
//   - the frame is drawn into an RGBA8 target at the game's resolution, which is presented scaled
//     into the window and read back for screenshots and the render traces.
//
// The software blitters this follows: CelCmp.cpp (CELCMP_DrawCelFrame and its two siblings),
// FastCmp.cpp (FASTCMP_DecompressRLEWithAlpha), D2GFX.cpp (fpDrawGroundTile, fpDrawWallTile,
// fpDrawRoofTile, fpDrawVisTile, fpDrawBlendedVisTile and the tile blitters under them), and
// D2Uni's slots (Source/D2Uni/Src), whose visibility tests and table choices are repeated here.
//
// Win32Posix builds only.
#if D2_BACKEND_SDL

#include "Redivivus/Render/Gpu/GpuRenderer.h"

#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <unordered_map>
#include <vector>

// D2Uni's view of the game (the records, the sprite cache, the text calls, Bink and Smacker).
#include "Source/D2Uni/Src/uniInternal.h"
#include "Source/D2Multi/D2Multi.h"
#include "Source/D2Win/DC6Block.h"
#include "Source/D2gfx/D2gfx.globals.h"
#include "Redivivus/Render/Host/RenderHost.h"

#include "Redivivus/Render/Gpu/shaders/generated/kDraw_frag_dxil.h"
#include "Redivivus/Render/Gpu/shaders/generated/kDraw_frag_msl.h"
#include "Redivivus/Render/Gpu/shaders/generated/kDraw_frag_spv.h"
#include "Redivivus/Render/Gpu/shaders/generated/kDraw_vert_dxil.h"
#include "Redivivus/Render/Gpu/shaders/generated/kDraw_vert_msl.h"
#include "Redivivus/Render/Gpu/shaders/generated/kDraw_vert_spv.h"

// D2Uni's Bink quit test (sdlCore.cpp): a key or mouse press waiting.
BOOL SdlInputPending();

namespace Redivivus::Render::Gpu {
namespace {

// ---- constants shared with the shaders ----

enum : int {
    KIND_SOLID = 0,
    KIND_IMAGE = 1,
    KIND_SHADOW = 2,
};
enum : int {
    LIGHT_NONE = 0,
    LIGHT_FLAT = 1,
    LIGHT_RAMP = 2,
    COLUMN_FROM_ATLAS = 4,
    SHIFT_SHIFT = 4,
};

// The instance record (draw.vert's Instance).
struct GpuInstance {
    int32_t rect[4];
    int32_t src[4];
    int32_t shape[4];
    int32_t lut[4];
    int32_t light[4];
};
static_assert(sizeof(GpuInstance) == 80, "draw.vert reads 5 ivec4 an instance");

// The blend states, one pipeline each.
enum Blend : int {
    BLEND_OPAQUE,
    BLEND_ALPHA, // src * a + dst * (1 - a), a from the instance
    BLEND_ADD,
    BLEND_MUL,
    BLEND_MAX,
    BLEND_COUNT,
};

constexpr int kAlphaOpaque = 256;
constexpr int kAtlasSize = 4096;
constexpr int kTableRows = 1024;
constexpr int kStaticTables = 72;     // D2gfx's palette tables, row i = table i's first 256 bytes
constexpr int kLightRows = 49;        // D2gfx's gaPaletteColorLUT: tables 3-51 as SetPaletteTable found them
constexpr int kLightBase = kStaticTables;
constexpr int kFirstRemapRow = kLightBase + kLightRows;
constexpr int kTextTableIndex = 0x45; // 39 bytes, the only table shorter than 256
constexpr int kNoTable = -1;

// The resolutions D2gfx asks for (0 = 640x480, 1 = 800x600), as D2Uni's.
const int kScreenWidths[2] = {640, 800};
const int kScreenHeights[2] = {480, 600};

// ---- a content hash (64-bit, 8 bytes at a time) ----

uint64_t Hash(const void * pData, size_t nSize, uint64_t nSeed) {
    const uint8_t * p = (const uint8_t *)pData;
    uint64_t h = nSeed ^ (nSize * 0x9E3779B97F4A7C15ull);
    while (nSize >= 8) {
        uint64_t v;
        memcpy(&v, p, 8);
        h = (h ^ (v * 0xBF58476D1CE4E5B9ull)) * 0x94D049BB133111EBull;
        h ^= h >> 31;
        p += 8;
        nSize -= 8;
    }
    uint64_t v = 0;
    memcpy(&v, p, nSize);
    h = (h ^ (v * 0xBF58476D1CE4E5B9ull)) * 0x94D049BB133111EBull;
    return h ^ (h >> 29);
}

// ---- state ----

struct AtlasEntry {
    int nX, nY, nWidth, nHeight;
};

struct Upload {
    int nX, nY, nWidth, nHeight;
    size_t nOffset; // into gStaging, RGBA8 texels
};

struct Batch {
    Blend eBlend;
    uint32_t nFirst;
    uint32_t nCount;
};

struct State {
    // D2gfx's
    D2GfxSettingsStrc * pSettings = nullptr;
    BYTE * apTables[kStaticTables] = {};
    PALETTEENTRY aPalette[256] = {};

    // the device
    SDL_GPUDevice * pDevice = nullptr;
    SDL_Window * pWindow = nullptr; // claimed for presenting; NULL headless
    HWND hWnd = nullptr;
    SDL_GPUGraphicsPipeline * apPipelines[BLEND_COUNT] = {};
    SDL_GPUSampler * pSampler = nullptr;
    SDL_GPUTexture * pTarget = nullptr;
    SDL_GPUTexture * pAtlas = nullptr;
    SDL_GPUTexture * pTablesTex = nullptr;
    SDL_GPUTexture * pPaletteTex = nullptr;
    SDL_GPUTexture * pVideo = nullptr; // the cutscene frame, B8G8R8A8
    SDL_GPUBuffer * pInstanceBuffer = nullptr;
    uint32_t nInstanceCapacity = 0;
    SDL_GPUTransferBuffer * pTransfer = nullptr;
    uint32_t nTransferCapacity = 0;
    bool bTargetCleared = false;

    // the screen
    int nWidth = 0;
    int nHeight = 0;
    bool bInScene = false;
    bool bReleased = false; // EndCutScene released the surface
    int nGamma = 0x9B;
    int nContrast = 100;
    int nDisplayMode = 0;
    GDHandle hDevice = nullptr;

    // the frame being recorded
    std::vector<GpuInstance> instances;
    std::vector<Batch> batches;
    std::vector<uint8_t> staging;
    std::vector<Upload> uploads;
    bool bPlotRun = false; // the last instance is a run of points another may extend

    // the atlas: a shelf packer over kAtlasSize squared
    std::unordered_map<uint64_t, AtlasEntry> atlas;
    int nShelfX = 0, nShelfY = 0, nShelfHeight = 0;

    // the table rows: 0-71 D2gfx's as they are now (the sprite blitters read them live), 72-120
    // the tile light levels as D2gfx copied them (PALETTE_InitColorLookupTables, at
    // SetPaletteTable), then the remaps draws pass, by content
    uint8_t aTableRows[kTableRows][256] = {};
    std::unordered_map<uint64_t, int> remapRows;
    int nNextRow = kFirstRemapRow;
    int nDirtyRows = 0; // rows [0, nDirtyRows) to upload, 0 for none
    uint64_t nTablesHash = 0;
    bool bPaletteDirty = true;

    // cutscenes
    bool bCutsceneQuit = false;
    bool bInCutscene = false;
    std::vector<uint8_t> video; // 640x480 B, G, R, A
    int nVideoWidth = 0, nVideoHeight = 0;

    // Smacker
    BYTE * pSmackBuffer = nullptr;
    BYTE abSmackRemap[256] = {};
    bool bSmackPaletteReady = false;
};

State & S() {
    static State * p = new State;
    return *p;
}

void Log(const char * szFormat, ...) {
    char szLine[1024];
    va_list va;
    va_start(va, szFormat);
    vsnprintf(szLine, sizeof(szLine), szFormat, va);
    va_end(va);
    fprintf(stderr, "D2Gpu: %s\n", szLine);
}

// ---- the device ----

SDL_GPUShader * MakeShader(SDL_GPUShaderStage eStage) {
    State & s = S();
    SDL_GPUShaderFormat nFormats = SDL_GetGPUShaderFormats(s.pDevice);
    SDL_GPUShaderCreateInfo ci = {};
    ci.stage = eStage;
    bool bVertex = eStage == SDL_GPU_SHADERSTAGE_VERTEX;
    if (nFormats & SDL_GPU_SHADERFORMAT_SPIRV) {
        ci.format = SDL_GPU_SHADERFORMAT_SPIRV;
        ci.code = bVertex ? kDraw_vert_spv : kDraw_frag_spv;
        ci.code_size = bVertex ? sizeof(kDraw_vert_spv) : sizeof(kDraw_frag_spv);
        ci.entrypoint = "main";
    } else if (nFormats & SDL_GPU_SHADERFORMAT_MSL) {
        ci.format = SDL_GPU_SHADERFORMAT_MSL;
        ci.code = bVertex ? kDraw_vert_msl : kDraw_frag_msl;
        ci.code_size = (bVertex ? sizeof(kDraw_vert_msl) : sizeof(kDraw_frag_msl)) - 1;
        ci.entrypoint = "main0";
    } else if (nFormats & SDL_GPU_SHADERFORMAT_DXIL) {
        ci.format = SDL_GPU_SHADERFORMAT_DXIL;
        ci.code = bVertex ? kDraw_vert_dxil : kDraw_frag_dxil;
        ci.code_size = bVertex ? sizeof(kDraw_vert_dxil) : sizeof(kDraw_frag_dxil);
        ci.entrypoint = "main";
    } else {
        Log("no shader format this device takes");
        return nullptr;
    }
    if (bVertex) {
        ci.num_storage_buffers = 1;
        ci.num_uniform_buffers = 1;
    } else {
        ci.num_samplers = 3;
    }
    SDL_GPUShader * pShader = SDL_CreateGPUShader(s.pDevice, &ci);
    if (!pShader) {
        Log("SDL_CreateGPUShader: %s", SDL_GetError());
    }
    return pShader;
}

bool MakePipelines() {
    State & s = S();
    SDL_GPUShader * pVertex = MakeShader(SDL_GPU_SHADERSTAGE_VERTEX);
    SDL_GPUShader * pFragment = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT);
    bool bOk = pVertex && pFragment;
    for (int i = 0; bOk && i < BLEND_COUNT; i++) {
        SDL_GPUColorTargetDescription target = {};
        target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        SDL_GPUColorTargetBlendState & b = target.blend_state;
        b.enable_color_write_mask = true;
        b.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        b.enable_blend = i != BLEND_OPAQUE;
        b.color_blend_op = SDL_GPU_BLENDOP_ADD;
        b.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        b.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
        b.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        switch (i) {
            case BLEND_ALPHA:
                b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
                b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
                break;
            case BLEND_ADD:
                b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                break;
            case BLEND_MUL:
                b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_COLOR;
                break;
            case BLEND_MAX:
                b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                b.color_blend_op = SDL_GPU_BLENDOP_MAX;
                b.alpha_blend_op = SDL_GPU_BLENDOP_MAX;
                break;
            default:
                b.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                b.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
        }
        SDL_GPUGraphicsPipelineCreateInfo ci = {};
        ci.vertex_shader = pVertex;
        ci.fragment_shader = pFragment;
        ci.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        ci.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        ci.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        ci.target_info.color_target_descriptions = &target;
        ci.target_info.num_color_targets = 1;
        s.apPipelines[i] = SDL_CreateGPUGraphicsPipeline(s.pDevice, &ci);
        if (!s.apPipelines[i]) {
            Log("SDL_CreateGPUGraphicsPipeline: %s", SDL_GetError());
            bOk = false;
        }
    }
    if (pVertex) {
        SDL_ReleaseGPUShader(s.pDevice, pVertex);
    }
    if (pFragment) {
        SDL_ReleaseGPUShader(s.pDevice, pFragment);
    }
    return bOk;
}

SDL_GPUTexture * MakeTexture(SDL_GPUTextureFormat eFormat, int nWidth, int nHeight, SDL_GPUTextureUsageFlags nUsage) {
    SDL_GPUTextureCreateInfo ci = {};
    ci.type = SDL_GPU_TEXTURETYPE_2D;
    ci.format = eFormat;
    ci.usage = nUsage;
    ci.width = (Uint32)nWidth;
    ci.height = (Uint32)nHeight;
    ci.layer_count_or_depth = 1;
    ci.num_levels = 1;
    SDL_GPUTexture * p = SDL_CreateGPUTexture(S().pDevice, &ci);
    if (!p) {
        Log("SDL_CreateGPUTexture %dx%d: %s", nWidth, nHeight, SDL_GetError());
    }
    return p;
}

void DestroyDevice() {
    State & s = S();
    if (!s.pDevice) {
        return;
    }
    SDL_WaitForGPUIdle(s.pDevice);
    if (s.pWindow) {
        SDL_ReleaseWindowFromGPUDevice(s.pDevice, s.pWindow);
        s.pWindow = nullptr;
    }
    for (SDL_GPUGraphicsPipeline *& p : s.apPipelines) {
        if (p) {
            SDL_ReleaseGPUGraphicsPipeline(s.pDevice, p);
            p = nullptr;
        }
    }
    for (SDL_GPUTexture ** pp : {&s.pTarget, &s.pAtlas, &s.pTablesTex, &s.pPaletteTex, &s.pVideo}) {
        if (*pp) {
            SDL_ReleaseGPUTexture(s.pDevice, *pp);
            *pp = nullptr;
        }
    }
    if (s.pSampler) {
        SDL_ReleaseGPUSampler(s.pDevice, s.pSampler);
        s.pSampler = nullptr;
    }
    if (s.pInstanceBuffer) {
        SDL_ReleaseGPUBuffer(s.pDevice, s.pInstanceBuffer);
        s.pInstanceBuffer = nullptr;
        s.nInstanceCapacity = 0;
    }
    if (s.pTransfer) {
        SDL_ReleaseGPUTransferBuffer(s.pDevice, s.pTransfer);
        s.pTransfer = nullptr;
        s.nTransferCapacity = 0;
    }
    SDL_DestroyGPUDevice(s.pDevice);
    s.pDevice = nullptr;
}

void ResetAtlas() {
    State & s = S();
    s.atlas.clear();
    s.nShelfX = s.nShelfY = s.nShelfHeight = 0;
}

void ResetRemaps() {
    State & s = S();
    s.remapRows.clear();
    s.nNextRow = kFirstRemapRow;
}

bool CreateDevice() {
    State & s = S();
    if (s.pDevice) {
        return true;
    }
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        Log("SDL video: %s", SDL_GetError());
        return false;
    }
    bool bDebug = getenv("D2_GPU_DEBUG") && atoi(getenv("D2_GPU_DEBUG"));
    s.pDevice = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_DXIL,
                                     bDebug, nullptr);
    if (!s.pDevice) {
        Log("no GPU device: %s", SDL_GetError());
        return false;
    }
    Log("GPU device on %s.", SDL_GetGPUDeviceDriver(s.pDevice));
    SDL_GPUSamplerCreateInfo si = {};
    si.min_filter = SDL_GPU_FILTER_NEAREST;
    si.mag_filter = SDL_GPU_FILTER_NEAREST;
    si.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    si.address_mode_u = si.address_mode_v = si.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    s.pSampler = SDL_CreateGPUSampler(s.pDevice, &si);
    s.pAtlas = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UINT, kAtlasSize, kAtlasSize, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    s.pTablesTex = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8_UINT, 256, kTableRows, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    s.pPaletteTex = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 256, 1, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    if (!s.pSampler || !s.pAtlas || !s.pTablesTex || !s.pPaletteTex || !MakePipelines()) {
        DestroyDevice();
        return false;
    }
    ResetAtlas();
    ResetRemaps();
    s.nDirtyRows = kTableRows;
    s.bPaletteDirty = true;
    return true;
}

// The render target at the screen size; cleared to black on its first pass.
bool MakeTarget(int nWidth, int nHeight) {
    State & s = S();
    if (s.pTarget && s.nWidth == nWidth && s.nHeight == nHeight) {
        return true;
    }
    if (s.pTarget) {
        SDL_ReleaseGPUTexture(s.pDevice, s.pTarget);
        s.pTarget = nullptr;
    }
    s.nWidth = nWidth;
    s.nHeight = nHeight;
    s.pTarget = MakeTexture(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, nWidth, nHeight,
                            SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER);
    s.bTargetCleared = false;
    return s.pTarget != nullptr;
}

// Claims the game window for presenting. Headless (a dummy or offscreen video driver) the claim
// can fail: the renderer then draws and reads back without presenting.
void ClaimWindow(HWND hWnd) {
    State & s = S();
    s.hWnd = hWnd;
    SDL_Window * pWindow = Win32Posix_GetSdlWindow(hWnd);
    if (pWindow == s.pWindow) {
        return;
    }
    if (s.pWindow) {
        SDL_ReleaseWindowFromGPUDevice(s.pDevice, s.pWindow);
        s.pWindow = nullptr;
    }
    if (!pWindow) {
        return;
    }
    if (!SDL_ClaimWindowForGPUDevice(s.pDevice, pWindow)) {
        Log("no window to present to (%s): drawing off screen", SDL_GetError());
        return;
    }
    s.pWindow = pWindow;
    bool bVSync = s.pSettings && s.pSettings->bVSync;
    SDL_GPUPresentMode eMode = SDL_GPU_PRESENTMODE_VSYNC;
    if (!bVSync) {
        if (SDL_WindowSupportsGPUPresentMode(s.pDevice, pWindow, SDL_GPU_PRESENTMODE_IMMEDIATE)) {
            eMode = SDL_GPU_PRESENTMODE_IMMEDIATE;
        } else if (SDL_WindowSupportsGPUPresentMode(s.pDevice, pWindow, SDL_GPU_PRESENTMODE_MAILBOX)) {
            eMode = SDL_GPU_PRESENTMODE_MAILBOX;
        }
    }
    SDL_SetGPUSwapchainParameters(s.pDevice, pWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, eMode);
}

// ---- the tables and the palette ----

uint32_t StaticTableBytes(int i) {
    return i == kTextTableIndex ? 39 : 256;
}

// Re-reads D2gfx's tables (the renderer gets pointers, the game may change what they hold). True
// when a row changed.
bool ReadTables() {
    State & s = S();
    uint64_t h = 0;
    for (int i = 0; i < kStaticTables; i++) {
        if (s.apTables[i]) {
            h = Hash(s.apTables[i], StaticTableBytes(i), h + (uint64_t)i);
        }
    }
    if (h == s.nTablesHash && s.nTablesHash) {
        return false;
    }
    s.nTablesHash = h;
    for (int i = 0; i < kStaticTables; i++) {
        memset(s.aTableRows[i], 0, 256);
        if (s.apTables[i]) {
            memcpy(s.aTableRows[i], s.apTables[i], StaticTableBytes(i));
        }
    }
    if (s.nDirtyRows < kStaticTables) {
        s.nDirtyRows = kStaticTables;
    }
    return true;
}

void Flush();

// The row holding a 256-entry remap a draw passes, added for this frame when new.
int RemapRow(const BYTE * pRemap) {
    State & s = S();
    if (!pRemap) {
        return kNoTable;
    }
    uint64_t h = Hash(pRemap, 256, 0x52454D41);
    auto it = s.remapRows.find(h);
    if (it != s.remapRows.end()) {
        return it->second;
    }
    if (s.nNextRow >= kTableRows) {
        Flush();
        ResetRemaps();
    }
    int nRow = s.nNextRow++;
    memcpy(s.aTableRows[nRow], pRemap, 256);
    s.remapRows[h] = nRow;
    if (s.nDirtyRows < nRow + 1) {
        s.nDirtyRows = nRow + 1;
    }
    return nRow;
}

// The row of one of D2gfx's tables when the pointer is one of them, else a remap row.
int TableRow(const BYTE * pTable) {
    State & s = S();
    if (!pTable) {
        return kNoTable;
    }
    for (int i = 3; i < kStaticTables; i++) {
        if (s.apTables[i] == pTable && i != kTextTableIndex) {
            return i;
        }
    }
    return RemapRow(pTable);
}

// ---- the atlas ----

// Space for a w x h block, or false when the atlas is full.
bool AtlasAlloc(int nWidth, int nHeight, AtlasEntry & e) {
    State & s = S();
    if (nWidth > kAtlasSize || nHeight > kAtlasSize) {
        return false;
    }
    if (s.nShelfX + nWidth > kAtlasSize) {
        s.nShelfY += s.nShelfHeight;
        s.nShelfX = 0;
        s.nShelfHeight = 0;
    }
    if (s.nShelfY + nHeight > kAtlasSize) {
        return false;
    }
    e = AtlasEntry{s.nShelfX, s.nShelfY, nWidth, nHeight};
    s.nShelfX += nWidth;
    if (nHeight > s.nShelfHeight) {
        s.nShelfHeight = nHeight;
    }
    return true;
}

// Looks a block up by its key, or decodes it: fnDecode fills w x h RGBA texels (zeroed first).
template <typename F>
bool AtlasGet(uint64_t nKey, int nWidth, int nHeight, AtlasEntry & e, F fnDecode) {
    State & s = S();
    auto it = s.atlas.find(nKey);
    if (it != s.atlas.end()) {
        e = it->second;
        return true;
    }
    if (nWidth <= 0 || nHeight <= 0) {
        return false;
    }
    if (!AtlasAlloc(nWidth, nHeight, e)) {
        Flush();
        ResetAtlas();
        if (!AtlasAlloc(nWidth, nHeight, e)) {
            Log("a %dx%d block does not fit the atlas", nWidth, nHeight);
            return false;
        }
    }
    size_t nOffset = s.staging.size();
    s.staging.resize(nOffset + (size_t)nWidth * (size_t)nHeight * 4, 0);
    fnDecode(&s.staging[nOffset]);
    s.uploads.push_back(Upload{e.nX, e.nY, nWidth, nHeight, nOffset});
    s.atlas[nKey] = e;
    return true;
}

// A DC6 frame (RLE format 0: 0x80 ends a row, 0x80|n skips n, n copies n bytes; rows bottom
// first), into the atlas top row first.
bool SpriteEntry(DC6Block * pCel, AtlasEntry & e) {
    int nWidth = pCel->nWidth;
    int nHeight = pCel->nHeight;
    const uint8_t * pData = (const uint8_t *)pCel->data;
    uint32_t nLength = (uint32_t)pCel->nLength;
    uint64_t nKey = Hash(pData, nLength, ((uint64_t)nWidth << 32 | (uint32_t)nHeight) ^ 0x53505249);
    return AtlasGet(nKey, nWidth, nHeight, e, [&](uint8_t * pOut) {
        const uint8_t * p = pData;
        const uint8_t * pEnd = pData + nLength;
        int x = 0;
        int nRow = 0; // from the bottom
        while (p < pEnd && nRow < nHeight) {
            uint8_t b = *p++;
            if (b == 0x80) {
                x = 0;
                nRow++;
            } else if (b & 0x80) {
                x += b & 0x7F;
            } else {
                for (int i = 0; i < b && p < pEnd; i++, x++) {
                    uint8_t nIndex = *p++;
                    if (x >= 0 && x < nWidth) {
                        uint8_t * t = pOut + ((size_t)(nHeight - 1 - nRow) * (size_t)nWidth + (size_t)x) * 4;
                        t[0] = nIndex;
                        t[1] = 1;
                        t[2] = (uint8_t)x;
                    }
                }
            }
        }
    });
}

// A tile block of D2gfx's RLE form: nRows rows of (gap, count, pixels), (0, 0) ending a row, 32
// wide. The light column is the one D2GFX_DrawWallTileWithPerspective reads: the run's own gap
// plus the place in the run, not the place in the row.
bool RleBlockEntry(const uint8_t * pData, int nRows, AtlasEntry & e) {
    // The block's length: walk it.
    const uint8_t * p = pData;
    for (int nRow = 0; nRow < nRows;) {
        uint8_t nGap = p[0];
        uint8_t nCount = p[1];
        p += 2;
        if (!nGap && !nCount) {
            nRow++;
        } else {
            p += nCount;
        }
    }
    size_t nLength = (size_t)(p - pData);
    uint64_t nKey = Hash(pData, nLength, 0x524C4500ull + (uint64_t)nRows);
    return AtlasGet(nKey, 32, nRows, e, [&](uint8_t * pOut) {
        const uint8_t * q = pData;
        int x = 0;
        for (int nRow = 0; nRow < nRows;) {
            uint8_t nGap = q[0];
            uint8_t nCount = q[1];
            q += 2;
            if (!nGap && !nCount) {
                nRow++;
                x = 0;
                continue;
            }
            x += nGap;
            for (int i = 0; i < nCount; i++, x++) {
                if (x >= 0 && x < 32) {
                    uint8_t * t = pOut + ((size_t)nRow * 32 + (size_t)x) * 4;
                    t[0] = q[i];
                    t[1] = 1;
                    t[2] = (uint8_t)(nGap + i);
                }
            }
            q += nCount;
        }
    });
}

// The 32x15 isometric block: 256 bytes, rows centred (gaGroundTileRowOffsets / RowWidths).
bool IsoBlockEntry(const uint8_t * pData, AtlasEntry & e) {
    uint64_t nKey = Hash(pData, 256, 0x49534F00ull);
    return AtlasGet(nKey, 32, 15, e, [&](uint8_t * pOut) {
        const uint8_t * q = pData;
        for (int nRow = 0; nRow < 15; nRow++) {
            int nStart = D2gfx::D2GFX::gaGroundTileRowOffsets[nRow];
            int nCount = D2gfx::D2GFX::gaGroundTileRowWidths[nRow];
            for (int i = 0; i < nCount; i++) {
                int x = nStart + i;
                uint8_t * t = pOut + ((size_t)nRow * 32 + (size_t)x) * 4;
                t[0] = *q++;
                t[1] = 1;
                t[2] = (uint8_t)x;
            }
        }
    });
}

// ---- recording draws ----

struct Clip {
    int nLeft, nTop, nRight, nBottom; // [left, right) x [top, bottom)
};

Clip ScreenClip() {
    return Clip{0, 0, S().nWidth, S().nHeight};
}

// D2gfx's tile clip (D2GFX_FillYBufferFast): the control panel's 47 rows are left alone, and the
// overlay mode keeps a half of the screen.
Clip TileClip() {
    State & s = S();
    Clip c{0, 0, s.nWidth, s.nHeight - 0x2F};
    if (D2gfx::D2GFX::gnGfxOverlayMode == 1) {
        c.nRight -= s.nWidth / 2;
    } else if (D2gfx::D2GFX::gnGfxOverlayMode == 2) {
        c.nLeft = s.nWidth / 2;
    }
    return c;
}

void Push(Blend eBlend, const GpuInstance & in) {
    State & s = S();
    if (!s.pTarget) {
        return;
    }
    s.bPlotRun = false;
    if (s.batches.empty() || s.batches.back().eBlend != eBlend) {
        s.batches.push_back(Batch{eBlend, (uint32_t)s.instances.size(), 0});
    }
    s.instances.push_back(in);
    s.batches.back().nCount++;
}

// One draw over [x0, x1) x [y0, y1), clipped; false when nothing is left.
bool Rect(GpuInstance & in, int x0, int y0, int x1, int y1, const Clip & c) {
    in.rect[0] = x0 > c.nLeft ? x0 : c.nLeft;
    in.rect[1] = y0 > c.nTop ? y0 : c.nTop;
    in.rect[2] = x1 < c.nRight ? x1 : c.nRight;
    in.rect[3] = y1 < c.nBottom ? y1 : c.nBottom;
    return in.rect[0] < in.rect[2] && in.rect[1] < in.rect[3];
}

GpuInstance Blank() {
    GpuInstance in = {};
    in.lut[0] = kNoTable;
    in.lut[1] = kNoTable;
    in.lut[2] = kAlphaOpaque;
    return in;
}

// A draw mode's blend: the table D2Uni would blend through (UniPaletteTableForMode), as RGB.
void ModeBlend(int nDrawMode, Blend & eBlend, int & nAlpha) {
    nAlpha = kAlphaOpaque;
    switch (nDrawMode) {
        case 0: // table 2, 25%
            eBlend = BLEND_ALPHA;
            nAlpha = 64;
            return;
        case 1: // table 1, 50%
            eBlend = BLEND_ALPHA;
            nAlpha = 128;
            return;
        case 2: // table 0, 75%
            eBlend = BLEND_ALPHA;
            nAlpha = 192;
            return;
        case 3: // table 0x41, additive
            eBlend = BLEND_ADD;
            return;
        case 4: // table 0x42, multiplicative
            eBlend = BLEND_MUL;
            return;
        case 6: // table 0x43, the larger component
            eBlend = BLEND_MAX;
            return;
    }
    eBlend = BLEND_OPAQUE;
}

// The alpha bands of D2gfx's blended tiles (fpDrawBlendedVisTile, fpDrawRoofTile): 0 for none.
int TileAlpha(int nAlpha) {
    return nAlpha >= 0xC0 ? 192 : nAlpha >= 0x80 ? 128 : nAlpha >= 0x40 ? 64 : 0;
}

void SolidRect(int x0, int y0, int x1, int y1, int nColor, Blend eBlend, int nAlpha) {
    GpuInstance in = Blank();
    if (!Rect(in, x0, y0, x1, y1, ScreenClip())) {
        return;
    }
    in.shape[2] = KIND_SOLID;
    in.lut[2] = nAlpha;
    in.lut[3] = nColor;
    Push(eBlend, in);
}

// One point of a line, merged into the run before it when it continues it.
void Plot(int x, int y, int nColor) {
    State & s = S();
    if (x < 0 || y < 0 || x >= s.nWidth || y >= s.nHeight || !s.pTarget) {
        return;
    }
    if (s.bPlotRun && !s.instances.empty()) {
        GpuInstance & last = s.instances.back();
        if (last.rect[1] == y && last.lut[3] == nColor) {
            if (last.rect[2] == x) {
                last.rect[2]++;
                return;
            }
            if (last.rect[0] == x + 1) {
                last.rect[0]--;
                return;
            }
        }
    }
    SolidRect(x, y, x + 1, y + 1, nColor, BLEND_OPAQUE, kAlphaOpaque);
    s.bPlotRun = true;
}

// A cel drawn as CELCMP_DrawCelFrame draws it: the bottom row at nPosY + nOffsetY, rows
// [nRowFirst, nRowLast] of the screen, columns [nClipLeft, nClipRight).
void Cel(DC6Block * pCel, int nPosX, int nPosY, int nClipLeft, int nClipRight, int nRowFirst, int nRowLast,
         int nL2, int nL1, int nDrawMode) {
    AtlasEntry e;
    if (!SpriteEntry(pCel, e)) {
        return;
    }
    int nX = nPosX + pCel->nOffsetX;
    int nBottom = nPosY + pCel->nOffsetY;
    int nTop = nBottom - pCel->nHeight + 1;
    GpuInstance in = Blank();
    Clip c = ScreenClip();
    c.nLeft = nClipLeft > c.nLeft ? nClipLeft : c.nLeft;
    c.nRight = nClipRight < c.nRight ? nClipRight : c.nRight;
    c.nTop = nRowFirst > c.nTop ? nRowFirst : c.nTop;
    c.nBottom = nRowLast + 1 < c.nBottom ? nRowLast + 1 : c.nBottom;
    if (!Rect(in, nX, nTop, nX + pCel->nWidth, nBottom + 1, c)) {
        return;
    }
    in.src[0] = nX;
    in.src[1] = nTop;
    in.src[2] = e.nX;
    in.src[3] = e.nY;
    in.shape[0] = e.nWidth;
    in.shape[1] = e.nHeight;
    in.shape[2] = KIND_IMAGE;
    in.lut[0] = nL2;
    in.lut[1] = nL1;
    Blend eBlend;
    ModeBlend(nDrawMode, eBlend, in.lut[2]);
    Push(eBlend, in);
}

// A tile block at (nX, nY): the atlas entry, light as given, through the tile clip.
void Block(const AtlasEntry & e, int nX, int nY, int nLightFlags, const int aLight[4], Blend eBlend, int nAlpha) {
    GpuInstance in = Blank();
    if (!Rect(in, nX, nY, nX + e.nWidth, nY + e.nHeight, TileClip())) {
        return;
    }
    in.src[0] = nX;
    in.src[1] = nY;
    in.src[2] = e.nX;
    in.src[3] = e.nY;
    in.shape[0] = e.nWidth;
    in.shape[1] = e.nHeight;
    in.shape[2] = KIND_IMAGE;
    in.shape[3] = nLightFlags;
    in.lut[2] = nAlpha;
    if (aLight) {
        memcpy(in.light, aLight, sizeof(in.light));
    }
    Push(eBlend, in);
}

// fpDrawWallTile's choice for one 32x32 block, the corners as UniDrawWallTile builds them.
void WallBlock(const uint8_t * pData, int nX, int nY, const int32_t * pCorners) {
    State & s = S();
    Clip c = TileClip();
    if (nY < -0x20 || nY >= c.nBottom || nX < c.nLeft - 0x20 || nX >= c.nRight) {
        return;
    }
    AtlasEntry e;
    if (!RleBlockEntry(pData, 32, e)) {
        return;
    }
    int nStepX = pCorners[3] - pCorners[0];
    int nStepY = pCorners[2] - pCorners[1];
    int nDelta = pCorners[1] - pCorners[0];
    bool bLowQuality = s.pSettings && s.pSettings->bLowQuality;
    if (!bLowQuality && abs(nStepY) + abs(nStepX) + abs(nDelta) >= 10) {
        int aLight[4] = {pCorners[0] << 5, nStepX, pCorners[1] << 5, nStepY};
        Block(e, nX, nY, LIGHT_RAMP | COLUMN_FROM_ATLAS | (8 << SHIFT_SHIFT), aLight, BLEND_OPAQUE, kAlphaOpaque);
        return;
    }
    if ((pCorners[0] << 5 >> 8) == 0x1F) {
        Block(e, nX, nY, LIGHT_NONE, nullptr, BLEND_OPAQUE, kAlphaOpaque);
        return;
    }
    int aLight[4] = {(uint8_t)pCorners[0] >> 3, 0, 0, 0};
    Block(e, nX, nY, LIGHT_FLAT, aLight, BLEND_OPAQUE, kAlphaOpaque);
}

// ---- recording a frame onto the GPU ----

bool EnsureTransfer(uint32_t nSize) {
    State & s = S();
    if (s.pTransfer && s.nTransferCapacity >= nSize) {
        return true;
    }
    if (s.pTransfer) {
        SDL_ReleaseGPUTransferBuffer(s.pDevice, s.pTransfer);
    }
    uint32_t nCapacity = s.nTransferCapacity ? s.nTransferCapacity : (1u << 20);
    while (nCapacity < nSize) {
        nCapacity *= 2;
    }
    SDL_GPUTransferBufferCreateInfo ci = {};
    ci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    ci.size = nCapacity;
    s.pTransfer = SDL_CreateGPUTransferBuffer(s.pDevice, &ci);
    s.nTransferCapacity = s.pTransfer ? nCapacity : 0;
    return s.pTransfer != nullptr;
}

bool EnsureInstanceBuffer(uint32_t nCount) {
    State & s = S();
    if (s.pInstanceBuffer && s.nInstanceCapacity >= nCount) {
        return true;
    }
    if (s.pInstanceBuffer) {
        SDL_ReleaseGPUBuffer(s.pDevice, s.pInstanceBuffer);
    }
    uint32_t nCapacity = s.nInstanceCapacity ? s.nInstanceCapacity : 4096;
    while (nCapacity < nCount) {
        nCapacity *= 2;
    }
    SDL_GPUBufferCreateInfo ci = {};
    ci.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    ci.size = nCapacity * (uint32_t)sizeof(GpuInstance);
    s.pInstanceBuffer = SDL_CreateGPUBuffer(s.pDevice, &ci);
    s.nInstanceCapacity = s.pInstanceBuffer ? nCapacity : 0;
    return s.pInstanceBuffer != nullptr;
}

// Uploads what changed and draws what was recorded into the target, in one command buffer.
// Returns the command buffer unsubmitted when the caller has more to add (a readback, a present).
SDL_GPUCommandBuffer * Record() {
    State & s = S();
    if (!s.pDevice) {
        return nullptr;
    }
    SDL_GPUCommandBuffer * pCmd = SDL_AcquireGPUCommandBuffer(s.pDevice);
    if (!pCmd) {
        Log("SDL_AcquireGPUCommandBuffer: %s", SDL_GetError());
        return nullptr;
    }

    uint32_t nTables = (uint32_t)s.nDirtyRows * 256;
    uint32_t nPalette = s.bPaletteDirty ? 256 * 4 : 0;
    uint32_t nInstances = (uint32_t)(s.instances.size() * sizeof(GpuInstance));
    uint32_t nTotal = (uint32_t)s.staging.size() + nTables + nPalette + nInstances;
    if (nTotal && EnsureTransfer(nTotal) && EnsureInstanceBuffer((uint32_t)s.instances.size())) {
        uint8_t * pMap = (uint8_t *)SDL_MapGPUTransferBuffer(s.pDevice, s.pTransfer, true);
        uint32_t nAt = 0;
        uint32_t nStagingAt = nAt;
        if (!s.staging.empty()) {
            memcpy(pMap + nAt, s.staging.data(), s.staging.size());
            nAt += (uint32_t)s.staging.size();
        }
        uint32_t nTablesAt = nAt;
        if (nTables) {
            memcpy(pMap + nAt, s.aTableRows, nTables);
            nAt += nTables;
        }
        uint32_t nPaletteAt = nAt;
        if (nPalette) {
            for (int i = 0; i < 256; i++) {
                pMap[nAt + i * 4 + 0] = s.aPalette[i].peRed;
                pMap[nAt + i * 4 + 1] = s.aPalette[i].peGreen;
                pMap[nAt + i * 4 + 2] = s.aPalette[i].peBlue;
                pMap[nAt + i * 4 + 3] = 255;
            }
            nAt += nPalette;
        }
        uint32_t nInstancesAt = nAt;
        if (nInstances) {
            memcpy(pMap + nAt, s.instances.data(), nInstances);
            nAt += nInstances;
        }
        SDL_UnmapGPUTransferBuffer(s.pDevice, s.pTransfer);

        SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCmd);
        for (const Upload & u : s.uploads) {
            SDL_GPUTextureTransferInfo src = {s.pTransfer, nStagingAt + (uint32_t)u.nOffset, (Uint32)u.nWidth,
                                              (Uint32)u.nHeight};
            SDL_GPUTextureRegion dst = {};
            dst.texture = s.pAtlas;
            dst.x = (Uint32)u.nX;
            dst.y = (Uint32)u.nY;
            dst.w = (Uint32)u.nWidth;
            dst.h = (Uint32)u.nHeight;
            dst.d = 1;
            SDL_UploadToGPUTexture(pCopy, &src, &dst, false);
        }
        if (nTables) {
            SDL_GPUTextureTransferInfo src = {s.pTransfer, nTablesAt, 256, (Uint32)s.nDirtyRows};
            SDL_GPUTextureRegion dst = {};
            dst.texture = s.pTablesTex;
            dst.w = 256;
            dst.h = (Uint32)s.nDirtyRows;
            dst.d = 1;
            SDL_UploadToGPUTexture(pCopy, &src, &dst, false);
        }
        if (nPalette) {
            SDL_GPUTextureTransferInfo src = {s.pTransfer, nPaletteAt, 256, 1};
            SDL_GPUTextureRegion dst = {};
            dst.texture = s.pPaletteTex;
            dst.w = 256;
            dst.h = 1;
            dst.d = 1;
            SDL_UploadToGPUTexture(pCopy, &src, &dst, false);
        }
        if (nInstances) {
            SDL_GPUTransferBufferLocation src = {s.pTransfer, nInstancesAt};
            SDL_GPUBufferRegion dst = {s.pInstanceBuffer, 0, nInstances};
            SDL_UploadToGPUBuffer(pCopy, &src, &dst, true);
        }
        SDL_EndGPUCopyPass(pCopy);
        s.staging.clear();
        s.uploads.clear();
        s.nDirtyRows = 0;
        s.bPaletteDirty = false;
    }

    if ((!s.batches.empty() || !s.bTargetCleared) && s.pTarget) {
        SDL_GPUColorTargetInfo target = {};
        target.texture = s.pTarget;
        target.load_op = s.bTargetCleared ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_CLEAR;
        target.clear_color = SDL_FColor{0, 0, 0, 1};
        target.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass * pPass = SDL_BeginGPURenderPass(pCmd, &target, 1, nullptr);
        s.bTargetCleared = true;
        if (!s.batches.empty()) {
            SDL_GPUTextureSamplerBinding aBind[3] = {
                {s.pAtlas, s.pSampler}, {s.pTablesTex, s.pSampler}, {s.pPaletteTex, s.pSampler}};
            SDL_BindGPUFragmentSamplers(pPass, 0, aBind, 3);
            SDL_BindGPUVertexStorageBuffers(pPass, 0, &s.pInstanceBuffer, 1);
            Blend eBound = BLEND_COUNT;
            for (const Batch & b : s.batches) {
                if (b.eBlend != eBound) {
                    SDL_BindGPUGraphicsPipeline(pPass, s.apPipelines[b.eBlend]);
                    eBound = b.eBlend;
                }
                struct {
                    int32_t base[4];
                    float screen[4];
                } params = {{(int32_t)b.nFirst, 0, 0, 0}, {(float)s.nWidth, (float)s.nHeight, 0, 0}};
                SDL_PushGPUVertexUniformData(pCmd, 0, &params, sizeof(params));
                SDL_DrawGPUPrimitives(pPass, 6, b.nCount, 0, 0);
            }
        }
        SDL_EndGPURenderPass(pPass);
    }
    s.instances.clear();
    s.batches.clear();
    s.bPlotRun = false;
    return pCmd;
}

void Flush() {
    if (SDL_GPUCommandBuffer * pCmd = Record()) {
        SDL_SubmitGPUCommandBuffer(pCmd);
    }
}

// Reads the target back as RGB rows (GetBackBuffer's layout).
bool ReadBack(BYTE * pOut) {
    State & s = S();
    SDL_GPUCommandBuffer * pCmd = Record();
    if (!pCmd || !s.pTarget) {
        if (pCmd) {
            SDL_SubmitGPUCommandBuffer(pCmd);
        }
        return false;
    }
    uint32_t nSize = (uint32_t)s.nWidth * (uint32_t)s.nHeight * 4;
    SDL_GPUTransferBufferCreateInfo ci = {};
    ci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    ci.size = nSize;
    SDL_GPUTransferBuffer * pDownload = SDL_CreateGPUTransferBuffer(s.pDevice, &ci);
    if (!pDownload) {
        SDL_SubmitGPUCommandBuffer(pCmd);
        return false;
    }
    SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCmd);
    SDL_GPUTextureRegion src = {};
    src.texture = s.pTarget;
    src.w = (Uint32)s.nWidth;
    src.h = (Uint32)s.nHeight;
    src.d = 1;
    SDL_GPUTextureTransferInfo dst = {pDownload, 0, (Uint32)s.nWidth, (Uint32)s.nHeight};
    SDL_DownloadFromGPUTexture(pCopy, &src, &dst);
    SDL_EndGPUCopyPass(pCopy);
    SDL_GPUFence * pFence = SDL_SubmitGPUCommandBufferAndAcquireFence(pCmd);
    if (pFence) {
        SDL_WaitForGPUFences(s.pDevice, true, &pFence, 1);
        SDL_ReleaseGPUFence(s.pDevice, pFence);
    }
    const uint8_t * pMap = (const uint8_t *)SDL_MapGPUTransferBuffer(s.pDevice, pDownload, false);
    if (pMap) {
        for (uint32_t i = 0, n = (uint32_t)s.nWidth * (uint32_t)s.nHeight; i < n; i++) {
            pOut[i * 3 + 0] = pMap[i * 4 + 0];
            pOut[i * 3 + 1] = pMap[i * 4 + 1];
            pOut[i * 3 + 2] = pMap[i * 4 + 2];
        }
        SDL_UnmapGPUTransferBuffer(s.pDevice, pDownload);
    }
    SDL_ReleaseGPUTransferBuffer(s.pDevice, pDownload);
    return pMap != nullptr;
}

// A screenshot the run's script asked for (Win32Posix_TakeShotRequest): the frame at its size.
void TakeShot() {
    State & s = S();
    char szShot[1024];
    if (!Win32Posix_TakeShotRequest(szShot, sizeof(szShot)) || !s.nWidth) {
        return;
    }
    std::vector<BYTE> rgb((size_t)s.nWidth * (size_t)s.nHeight * 3);
    if (!ReadBack(rgb.data())) {
        Log("screenshot %s: no frame", szShot);
        return;
    }
    SDL_Surface * pShot = SDL_CreateSurfaceFrom(s.nWidth, s.nHeight, SDL_PIXELFORMAT_RGB24, rgb.data(), s.nWidth * 3);
    if (!pShot || !SDL_SaveBMP(pShot, szShot)) {
        Log("screenshot %s failed: %s", szShot, SDL_GetError());
    }
    SDL_DestroySurface(pShot);
}

// Draws the frame and scales a texture into the window's viewport (Win32Posix_GetViewport),
// black around it. Off screen it only draws.
bool Present(SDL_GPUTexture * pSource, int nWidth, int nHeight) {
    State & s = S();
    TakeShot();
    SDL_GPUCommandBuffer * pCmd = Record();
    if (!pCmd) {
        return false;
    }
    SDL_GPUTexture * pSwapchain = nullptr;
    Uint32 nSwapWidth = 0, nSwapHeight = 0;
    if (s.pWindow && pSource &&
        SDL_WaitAndAcquireGPUSwapchainTexture(pCmd, s.pWindow, &pSwapchain, &nSwapWidth, &nSwapHeight) && pSwapchain) {
        int nX = 0, nY = 0, nW = (int)nSwapWidth, nH = (int)nSwapHeight;
        if (!Win32Posix_GetViewport(s.hWnd, &nX, &nY, &nW, &nH) || nW <= 0 || nH <= 0) {
            nX = nY = 0;
            nW = (int)nSwapWidth;
            nH = (int)nSwapHeight;
        }
        bool bWhole = nW % nWidth == 0 && nH % nHeight == 0 && nW / nWidth == nH / nHeight;
        bool bNearest = bWhole || Win32Posix_GetScaleMode() != kWin32PosixScaleSmooth;
        SDL_GPUBlitInfo blit = {};
        blit.source.texture = pSource;
        blit.source.w = (Uint32)nWidth;
        blit.source.h = (Uint32)nHeight;
        blit.destination.texture = pSwapchain;
        blit.destination.x = (Uint32)nX;
        blit.destination.y = (Uint32)nY;
        blit.destination.w = (Uint32)nW;
        blit.destination.h = (Uint32)nH;
        blit.load_op = SDL_GPU_LOADOP_CLEAR;
        blit.clear_color = SDL_FColor{0, 0, 0, 1};
        blit.filter = bNearest ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
        SDL_BlitGPUTexture(pCmd, &blit);
    }
    SDL_SubmitGPUCommandBuffer(pCmd);
    return true;
}

// ---- the slots ----

BOOL __fastcall Detect(HINSTANCE) {
    return CreateDevice();
}

BOOL __fastcall Init(D2GfxSettingsStrc * pSettings, D2GfxHelperStrc *) {
    S().pSettings = pSettings;
    // The window D2gfx makes next needs no GL context; SDL's GPU device claims it as it is.
    Win32Posix_SetWindowCreateFlags(0);
    return CreateDevice();
}

void FreeSmacker();

BOOL __fastcall Release() {
    FreeSmacker();
    DestroyDevice();
    State & s = S();
    s.instances.clear();
    s.batches.clear();
    s.staging.clear();
    s.uploads.clear();
    s.nWidth = s.nHeight = 0;
    s.hWnd = nullptr;
    return 1;
}

BOOL __fastcall CreateWindowSlot(HWND hWnd, int nResolution) {
    State & s = S();
    if (nResolution == 2) {
        nResolution = 1;
    }
    if (nResolution < 0 || nResolution > 1 || !CreateDevice()) {
        return 0;
    }
    ClaimWindow(hWnd);
    s.bReleased = false;
    return MakeTarget(kScreenWidths[nResolution], kScreenHeights[nResolution]);
}

BOOL __stdcall DestroyWindowSlot() {
    State & s = S();
    s.bCutsceneQuit = true;
    if (s.pDevice) {
        Flush();
        SDL_WaitForGPUIdle(s.pDevice);
        if (s.pWindow) {
            SDL_ReleaseWindowFromGPUDevice(s.pDevice, s.pWindow);
            s.pWindow = nullptr;
        }
    }
    return 1;
}

BOOL __fastcall ResizeWindow(HWND hWnd, BOOL nResolution) {
    State & s = S();
    if (nResolution == 2) {
        nResolution = 1;
    }
    s.bCutsceneQuit = true;
    if (nResolution < 0 || nResolution > 1) {
        return 0;
    }
    Flush();
    ClaimWindow(hWnd);
    MakeTarget(kScreenWidths[nResolution], kScreenHeights[nResolution]);
    return 1;
}

void __fastcall EndCutScene(HWND hWnd, int nResolution, int bRelease) {
    State & s = S();
    if (nResolution == 2) {
        nResolution = 1;
    }
    if (!bRelease) {
        ClaimWindow(hWnd);
        if (nResolution >= 0 && nResolution <= 1) {
            MakeTarget(kScreenWidths[nResolution], kScreenHeights[nResolution]);
        }
        s.bReleased = false;
        return;
    }
    s.bCutsceneQuit = true;
    s.bReleased = true;
}

void __fastcall ClearScreen(BOOL bPartial) {
    State & s = S();
    SolidRect(0, 0, s.nWidth, bPartial ? s.nHeight - 0x2F : s.nHeight, 0, BLEND_OPAQUE, kAlphaOpaque);
}

BOOL __fastcall BeginScene(BOOL bClear, BYTE, BYTE, BYTE) {
    State & s = S();
    s.bInScene = true;
    ReadTables();
    if (bClear) {
        ClearScreen(1);
    }
    return 1;
}

BOOL __fastcall EndScene1() {
    S().bInScene = false;
    return 1;
}

BOOL __fastcall EndScene2() {
    State & s = S();
    return Present(s.pTarget, s.nWidth, s.nHeight);
}

BOOL __fastcall GetBackBuffer(BYTE * pBuffer) {
    return ReadBack(pBuffer);
}

BOOL __fastcall ActivateWindow(BOOL) {
    return 0;
}

BOOL __fastcall SetOption(int nOption, intptr_t nValue) {
    State & s = S();
    switch (nOption) {
        case 0:
            s.hDevice = (GDHandle)nValue;
            return 1;
        case 1:
            *(GDHandle *)nValue = s.hDevice;
            return 1;
        case 2:
        case 3:
            return 1;
        case 8:
            s.nDisplayMode = (int)nValue;
            return 1;
        case 10:
            *(BOOL *)nValue = s.bInScene;
            return 1;
        case 11:
            s.nContrast = (int)nValue;
            return 1;
    }
    return 0;
}

// ---- cutscenes: Bink into a 640x480 B, G, R, A frame, presented on its own ----

BOOL __stdcall BeginCutScene() {
    return S().bReleased ? 0 : 1;
}

void PresentVideo(HBINK hBink) {
    State & s = S();
    if (!s.pVideo) {
        s.pVideo = MakeTexture(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, s.nVideoWidth, s.nVideoHeight,
                               SDL_GPU_TEXTUREUSAGE_SAMPLER);
        if (!s.pVideo) {
            return;
        }
    }
    (void)hBink;
    uint32_t nSize = (uint32_t)s.video.size();
    if (!EnsureTransfer(nSize)) {
        return;
    }
    void * pMap = SDL_MapGPUTransferBuffer(s.pDevice, s.pTransfer, true);
    memcpy(pMap, s.video.data(), nSize);
    SDL_UnmapGPUTransferBuffer(s.pDevice, s.pTransfer);
    SDL_GPUCommandBuffer * pCmd = SDL_AcquireGPUCommandBuffer(s.pDevice);
    SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCmd);
    SDL_GPUTextureTransferInfo src = {s.pTransfer, 0, (Uint32)s.nVideoWidth, (Uint32)s.nVideoHeight};
    SDL_GPUTextureRegion dst = {};
    dst.texture = s.pVideo;
    dst.w = (Uint32)s.nVideoWidth;
    dst.h = (Uint32)s.nVideoHeight;
    dst.d = 1;
    SDL_UploadToGPUTexture(pCopy, &src, &dst, true);
    SDL_EndGPUCopyPass(pCopy);
    SDL_SubmitGPUCommandBuffer(pCmd);
    Present(s.pVideo, s.nVideoWidth, s.nVideoHeight);
}

// UniPlayBinkFile (uniEngine.cpp) with the frame kept here: open from the MPQ, centre it, decode
// until it ends or a key or mouse press asks to quit (500 ms more of it then).
void __fastcall PlayCutScene(char * szFile, int nResolution, fnBinkFrameCallback pfnFrame) {
    State & s = S();
    s.bInCutscene = true;
    s.bCutsceneQuit = false;
    s.nVideoWidth = kScreenWidths[0];
    s.nVideoHeight = kScreenHeights[0];
    s.video.assign((size_t)s.nVideoWidth * (size_t)s.nVideoHeight * 4, 0);
    BinkSetSoundSystem(BinkOpenDirectSound, 0);
    HANDLE hFile = nullptr;
    uint32_t dwOpenMode = Fog::GetUseDirectCommand() ? 5 : 4;
    Storm::Source::SFile::SFileOpenFileEx(nullptr, szFile, dwOpenMode, (void **)&hFile);
    HBINK hBink = nullptr;
    if (!hFile) {
        Log("PlayCutScene: no Bink movie \"%s\".", szFile);
    } else {
        uint32_t dwOpenFlags = 0;
        switch (nResolution) {
            case 1:
                dwOpenFlags = 0x30800000;
                break;
            case 2:
                dwOpenFlags = 0x10800000;
                break;
            case 3:
                dwOpenFlags = 0x40800000;
                break;
        }
        hBink = (HBINK)BinkOpen(hFile, dwOpenFlags);
        if (!hBink) {
            Log("PlayCutScene: Bink can't load \"%s\".", szFile);
        }
    }
    if (hBink) {
        int nDestX = (s.nVideoWidth - (int)hBink->Width) >> 1;
        if (nDestX & 3) {
            nDestX = (nDestX | 3) + 1;
        }
        int nDestY = (s.nVideoHeight - (int)hBink->Height) >> 1;
        DWORD dwStart = GetTickCount();
        while (!s.bCutsceneQuit || GetTickCount() < dwStart + 500) {
            if (pfnFrame) {
                pfnFrame();
            }
            if (Win32Posix_QuitPending()) {
                break;
            }
            if (SdlInputPending()) {
                s.bCutsceneQuit = true;
            } else if (!BinkWait(hBink)) {
                BinkDoFrame(hBink);
                BinkCopyToBuffer(hBink, s.video.data(), s.nVideoWidth * 4, hBink->Height, (uint32_t)nDestX,
                                 (uint32_t)nDestY, BINKSURFACE32);
                PresentVideo(hBink);
                if (hBink->FrameNum == hBink->Frames) {
                    s.bCutsceneQuit = true;
                } else {
                    BinkNextFrame(hBink);
                }
            }
        }
        BinkClose(hBink);
    }
    if (hFile) {
        CloseHandle(hFile);
    }
    s.bInCutscene = false;
}

BOOL __fastcall CheckCutScene() {
    return S().bInCutscene;
}

// ---- Smacker: UniDecodeSmacker and its siblings (uniSmack.cpp), the frame drawn as an image ----

enum { kBannerWidth = 468, kBannerHeight = 60 };

BYTE SmackNearest(const BYTE * pRGB) {
    State & s = S();
    int nBest = 0x7FFFFFFF;
    BYTE nBestIndex = 0;
    for (int i = 0; i < 256; i++) {
        int dr = s.aPalette[i].peRed - pRGB[0];
        int dg = s.aPalette[i].peGreen - pRGB[1];
        int db = s.aPalette[i].peBlue - pRGB[2];
        int d = dr * dr * 77 + dg * dg * 151 + db * db * 28;
        if (d < nBest) {
            nBest = d;
            nBestIndex = (BYTE)i;
        }
    }
    return nBestIndex;
}

void FreeSmacker() {
    State & s = S();
    if (s.pSmackBuffer) {
        Fog::Memory::FreeClientMemory(s.pSmackBuffer, (char *)"GpuRenderer.cpp", __LINE__, 0);
        s.pSmackBuffer = nullptr;
    }
}

void __fastcall CloseSmacker(D2SmackerContextStrc * pContext) {
    FreeSmacker();
    if (pContext->eMode == 's' && pContext->hSmack) {
        SmackClose(pContext->hSmack);
        pContext->hSmack = nullptr;
    }
    pContext->eMode = 0;
}

void __fastcall DecodeSmacker(char * szFile, D2SmackerContextStrc * pContext, int nMode) {
    State & s = S();
    pContext->eMode = (char)nMode;
    if (nMode == 's') {
        if (pContext->hSmack) {
            return;
        }
        pContext->hSmack = SmackOpen(szFile, SMACKTRACKS, 0xFFFFFFFF);
        Smack * pSmack = (Smack *)pContext->hSmack;
        if (pSmack) {
            size_t n = (size_t)pSmack->Width * (size_t)pSmack->Height;
            s.pSmackBuffer = (BYTE *)Fog::Memory::AllocClientMemory((int)n, (char *)"GpuRenderer.cpp", __LINE__, 0);
            memset(s.pSmackBuffer, 0, n);
            SmackToBuffer(pContext->hSmack, 0, 0, pSmack->Width, pSmack->Height, s.pSmackBuffer, 0);
            s.bSmackPaletteReady = false;
            return;
        }
    } else if (nMode == 'p') {
        size_t n = (size_t)kBannerWidth * kBannerHeight;
        s.pSmackBuffer = (BYTE *)Fog::Memory::AllocClientMemory((int)n, (char *)"GpuRenderer.cpp", __LINE__, 0);
        memset(s.pSmackBuffer, 0, n);
        void * pFileData = nullptr;
        DWORD dwFileSize = 0;
        BYTE abPalette[1024];
        uint32_t nWidth, nHeight, nBpp;
        if (Storm::Source::SFile::SFileLoadFileEx(nullptr, szFile, &pFileData, &dwFileSize, 0, 3, nullptr) && pFileData) {
            int bDecoded = Storm::Source::SBMP::SBmpDecodeImage(2, pFileData, dwFileSize, abPalette, s.pSmackBuffer,
                                                                (uint32_t)n, &nWidth, &nHeight, &nBpp);
            Storm::Source::SMem::SMemFree(pFileData, (char *)"GpuRenderer.cpp", __LINE__, 0);
            if (bDecoded && nWidth == kBannerWidth && nHeight == kBannerHeight && nBpp == 8) {
                for (int i = 0; i < 256; i++) {
                    s.abSmackRemap[i] = SmackNearest(&abPalette[i * 4]);
                }
                return;
            }
        }
    } else {
        return;
    }
    CloseSmacker(pContext);
}

// The frame or banner as an opaque image, its bottom-left at the context's position.
void SmackBlit(D2SmackerContextStrc * pContext, int nWidth, int nHeight) {
    State & s = S();
    if (!s.pSmackBuffer) {
        return;
    }
    std::vector<uint8_t> frame((size_t)nWidth * (size_t)nHeight);
    for (size_t i = 0; i < frame.size(); i++) {
        frame[i] = s.abSmackRemap[s.pSmackBuffer[i]];
    }
    AtlasEntry e;
    uint64_t nKey = Hash(frame.data(), frame.size(), ((uint64_t)nWidth << 32) ^ 0x534D4B00ull);
    if (!AtlasGet(nKey, nWidth, nHeight, e, [&](uint8_t * pOut) {
            for (size_t i = 0; i < frame.size(); i++) {
                pOut[i * 4] = frame[i];
                pOut[i * 4 + 1] = 1;
            }
        })) {
        return;
    }
    GpuInstance in = Blank();
    int nX = pContext->nX;
    int nY = pContext->nY - nHeight;
    if (!Rect(in, nX, nY, nX + nWidth, nY + nHeight, ScreenClip())) {
        return;
    }
    in.src[0] = nX;
    in.src[1] = nY;
    in.src[2] = e.nX;
    in.src[3] = e.nY;
    in.shape[0] = nWidth;
    in.shape[1] = nHeight;
    in.shape[2] = KIND_IMAGE;
    Push(BLEND_OPAQUE, in);
}

void __fastcall PlayerSmacker(D2SmackerContextStrc * pContext) {
    State & s = S();
    if (pContext->eMode == 's') {
        Smack * pSmack = (Smack *)pContext->hSmack;
        if (!pSmack) {
            return;
        }
        int nWidth = (int)pSmack->Width;
        int nHeight = (int)pSmack->Height;
        if (!SmackWait(pSmack)) {
            if (pSmack->NewPalette) {
                for (int i = 0; i < 256; i++) {
                    s.abSmackRemap[i] = SmackNearest(&pSmack->Palette[i * 3]);
                }
                s.bSmackPaletteReady = true;
            }
            SmackDoFrame(pSmack);
            if (pSmack->FrameNum == pSmack->Frames) {
                CloseSmacker(pContext);
            } else {
                SmackNextFrame(pSmack);
            }
        }
        if (!s.bReleased && s.bSmackPaletteReady) {
            SmackBlit(pContext, nWidth, nHeight);
        }
    } else if (pContext->eMode == 'p' && !s.bReleased) {
        SmackBlit(pContext, kBannerWidth, kBannerHeight);
    }
}

int * __fastcall GetRenderStatistics() {
    return nullptr;
}

int __fastcall GetScreenSize(int * pWidth, int * pHeight) {
    *pWidth = S().nWidth;
    *pHeight = S().nHeight;
    return 0;
}

void __fastcall UpdateScaleFactor(int) {
}

void __fastcall SetGamma(int nGamma) {
    S().nGamma = nGamma < 0x37 ? 0x37 : nGamma > 0xFF ? 0xFF : nGamma;
}

int __fastcall CheckGamma() {
    return 0;
}

void __fastcall SetPerspectiveScale(int, int) {
}

void __fastcall AdjustPerspectivePosition(int, int, int, int *, int *) {
}

void __fastcall PerspectiveScalePosition(int, int, int, int *, int *, BOOL) {
}

void __fastcall SetDefaultPerspectiveFactor() {
}

void __fastcall SetPalette(LPPALETTEENTRY pPalette) {
    State & s = S();
    if (!memcmp(s.aPalette, pPalette, sizeof(s.aPalette)) && !s.bPaletteDirty) {
        return;
    }
    Flush(); // what is drawn so far keeps the colours it was drawn with
    memcpy(s.aPalette, pPalette, sizeof(s.aPalette));
    s.bPaletteDirty = true;
}

void __fastcall SetPaletteTable(BYTE ** ppTables) {
    State & s = S();
    Flush();
    memcpy(s.apTables, ppTables, sizeof(s.apTables));
    s.nTablesHash = 0;
    ReadTables();
    // The tile blitters' light levels are D2gfx's copy, made now: later changes to the tables do
    // not reach them until the next call.
    for (int i = 0; i < kLightRows; i++) {
        memcpy(s.aTableRows[kLightBase + i], s.aTableRows[3 + i], 256);
    }
    if (s.nDirtyRows < kFirstRemapRow) {
        s.nDirtyRows = kFirstRemapRow;
    }
}

void __fastcall SetGlobalLight(int, int, int) {
}

// UniDrawGroundTile, then fpDrawGroundTile with the perspective off.
void __fastcall DrawGroundTile(D2TileLibraryEntryStrc * pTile, D2GfxLightExStrc * pLight, int nPosX, int nPosY, int,
                               int, BYTE, int nScreenPanels, void *) {
    State & s = S();
    if (!D2CMP::SRC::SpriteCache::SPRITECACHE_AllocEntry(pTile, 1, 0)) {
        return;
    }
    nPosX -= 0x50;
    if (nScreenPanels == 1) {
        nPosX -= s.nWidth / 4;
    } else if (nScreenPanels == 2) {
        nPosX += s.nWidth / 4;
    }
    Clip c = TileClip();
    bool bLowQuality = s.pSettings && s.pSettings->bLowQuality;
    for (int i = 0; i < pTile->nSubTiles; i++) {
        D2GroundSubTileStrc * pSub = &pTile->pSubTiles[i];
        if (!(pSub->wFormat & 1)) {
            continue;
        }
        int nX = nPosX + pSub->nOffsetX;
        int nY = nPosY + pSub->nOffsetY;
        if (nY < -0x10 || nY >= c.nBottom || nX < c.nLeft - 0x20 || nX >= c.nRight) {
            continue;
        }
        // The 8x8 grid of D2GfxLightExStrc (12 bytes, the intensity first), from the block's cell.
        const uint8_t * pCell = (const uint8_t *)pLight + (size_t)(pSub->nSubIdxHi * 8 + pSub->nSubIdxLo) * 12;
        auto at = [&](int i) { return (int)pCell[i * 12]; };
        int n11 = at(9);
        int n21 = at(10);
        int n12 = at(17);
        int n22 = at(18);
        bool bRle = (pSub->wFormat & 4) != 0;
        AtlasEntry e;
        if (bRle ? !RleBlockEntry(pSub->pPixelData, 15, e) : !IsoBlockEntry(pSub->pPixelData, e)) {
            continue;
        }
        if (bLowQuality || abs(n21 - n11) + abs(n12 - n11) + abs(n22 - n21) < 10) {
            int aLight[4] = {n11 >> 3, 0, 0, 0};
            Block(e, nX, nY, LIGHT_FLAT, aLight, BLEND_OPAQUE, kAlphaOpaque);
            continue;
        }
        int c0 = (n12 + at(16) + n11 + at(8)) >> 2;
        int c1 = (at(1) + at(2) + n21 + n11) >> 2;
        int c2 = (at(19) + n12 + at(11) + n21) >> 2;
        int c3 = (at(25) + at(26) + n22 + n12) >> 2;
        // D2GFXHELPER_DrawGroundTileDispatch2: D2GFX_DrawTileAdvanced / D2GFX_DrawWallTileWithPerspective, shift 7.
        int aLight[4] = {c0 << 4, c3 - c0, c1 << 4, c2 - c1};
        Block(e, nX, nY, LIGHT_RAMP | (bRle ? COLUMN_FROM_ATLAS : 0) | (7 << SHIFT_SHIFT), aLight, BLEND_OPAQUE,
              kAlphaOpaque);
    }
}

// UniIsCelOffScreen: the vertical test adds half the offset (the PEF code's srawi).
bool IsCelOffScreen(DC6Block * pCel, int nPosX, int nPosY) {
    State & s = S();
    int nX = nPosX + pCel->nOffsetX;
    if (!(nX < s.nWidth && nX + pCel->nWidth >= 0)) {
        return true;
    }
    int nY = nPosY + (pCel->nOffsetY >> 1);
    return nY < 0 || nY - pCel->nHeight >= s.nHeight;
}

DC6Block * LoadCel(D2GfxDataStrc * pData) {
    if (!D2CMP::SRC::SpriteCache::SPRITECACHE_GetOrLoadSprite(pData, 0, 1)) {
        return nullptr;
    }
    return pData->pDC6Block;
}

// The gamma byte's light table (UniDrawImage): none for 0xFF; draw mode 7 the brightened table.
int GammaRow(DWORD dwGamma, int nDrawMode) {
    if (nDrawMode == 7) {
        return 0x46;
    }
    if ((dwGamma & 0xFF) != 0xFF) {
        return (int)((dwGamma & 0xFF) >> 3) + 3;
    }
    return kNoTable;
}

BOOL __fastcall DrawImage(D2GfxDataStrc * pData, int nPosX, int nPosY, DWORD dwGamma, int nDrawMode, BYTE * pPalette) {
    State & s = S();
    DC6Block * pCel = LoadCel(pData);
    if (!pCel || IsCelOffScreen(pCel, nPosX, nPosY)) {
        return 0;
    }
    Cel(pCel, nPosX, nPosY, 0, s.nWidth, 0, s.nHeight - 1, TableRow(pPalette), GammaRow(dwGamma, nDrawMode), nDrawMode);
    return 1;
}

// The software renderer has no perspective: DrawImage (UniDrawPerspectiveImage).
void __fastcall DrawPerspectiveImage(D2GfxDataStrc * pData, int nPosX, int nPosY, DWORD dwGamma, int nDrawMode, int,
                                     BYTE * pPalette) {
    DrawImage(pData, nPosX, nPosY, dwGamma, nDrawMode, pPalette);
}

void __fastcall DrawShiftedImage(D2GfxDataStrc * pData, int nPosX, int nPosY, DWORD dwGamma, DRAWMODE eDrawMode,
                                 GLOBALPALLETE nShift) {
    State & s = S();
    DC6Block * pCel = LoadCel(pData);
    if (!pCel || IsCelOffScreen(pCel, nPosX, nPosY)) {
        return;
    }
    int nShiftRow = nShift ? (int)nShift + 0x34 : kNoTable;
    Cel(pCel, nPosX, nPosY, 0, s.nWidth, 0, s.nHeight - 1, nShiftRow, GammaRow(dwGamma, (int)eDrawMode),
        (int)eDrawMode);
}

// CELCMP_DrawCelFrameFromGfxData's rows: nSkip rows up from the bottom, then nDraw rows, the
// screen's top row never (its clamp leaves row 0 out).
void CroppedCel(DC6Block * pCel, int nPosX, int nPosY, int nClipLeft, int nClipRight, int nSkip, int nDraw, int nDrawMode) {
    State & s = S();
    int nDrawY = nPosY + pCel->nOffsetY;
    int nBottom = nDrawY - nSkip;
    int nTop = nBottom - nDraw;
    if (nBottom < 0 || nTop >= s.nHeight) {
        return;
    }
    if (nTop < 0) {
        nTop = 0;
    }
    if (nBottom >= s.nHeight) {
        nBottom = s.nHeight - 1;
    }
    if (nBottom == nTop) {
        return;
    }
    Cel(pCel, nPosX, nPosY, nClipLeft, nClipRight, nTop + 1, nBottom, kNoTable, kNoTable, nDrawMode);
}

void __fastcall DrawVerticalCropImage(D2GfxDataStrc * pData, int nPosX, int nPosY, int nSkipLines, int nDrawLines,
                                      int nDrawMode) {
    DC6Block * pCel = LoadCel(pData);
    if (!pCel || IsCelOffScreen(pCel, nPosX, nPosY)) {
        return;
    }
    CroppedCel(pCel, nPosX, nPosY, 0, S().nWidth, nSkipLines, nDrawLines, nDrawMode);
}

// sUniClipImage, then the cropped draw.
void __fastcall DrawClippedImage(D2GfxDataStrc * pData, int nPosX, int nPosY, void * pCropRect, int nDrawMode) {
    State & s = S();
    DC6Block * pCel = LoadCel(pData);
    if (!pCel) {
        return;
    }
    const int * pCrop = (const int *)pCropRect;
    int nLeft = pCrop[0] < 0 ? 0 : pCrop[0];
    int nRight = pCrop[1] < s.nWidth ? pCrop[1] : s.nWidth;
    if (nRight < nLeft) {
        return;
    }
    int nX = nPosX + pCel->nOffsetX;
    if (!(nX < nRight && nLeft <= nX + pCel->nWidth)) {
        return;
    }
    int nTop = pCrop[2] < 0 ? 0 : pCrop[2];
    int nBottom = pCrop[3] < s.nHeight ? pCrop[3] : s.nHeight;
    if (nBottom < nTop) {
        return;
    }
    int nY = nPosY + pCel->nOffsetY;
    if (nY < nTop || nBottom < nY - pCel->nHeight) {
        return;
    }
    int nSkip = nY > nBottom ? nY - nBottom - 1 : 0;
    int nDraw = nY - pCel->nHeight < nTop ? nY - nTop - nSkip + 1 : pCel->nHeight - nSkip;
    CroppedCel(pCel, nPosX, nPosY, nLeft, nRight, nSkip, nDraw, nDrawMode);
}

// UniDrawShadow, then CELCMP_DrawCelFrameCentered: half the rows, each one pixel further left,
// in colour 0 (or blended through table 0, 75%).
void __fastcall DrawShadow(D2GfxDataStrc * pData, int nPosX, int nPosY) {
    State & s = S();
    DC6Block * pCel = LoadCel(pData);
    if (!pCel) {
        return;
    }
    int nWidth = pCel->nWidth;
    int nHeight = pCel->nHeight;
    int nTestX = nPosX - nHeight + pCel->nOffsetX;
    if (!(nTestX < s.nWidth && nTestX + nWidth + nHeight >= 0)) {
        return;
    }
    int nTestY = nPosY + (pCel->nOffsetY >> 1);
    if (nTestY < 0 || nTestY - (nHeight >> 1) >= s.nHeight) {
        return;
    }
    AtlasEntry e;
    if (!SpriteEntry(pCel, e)) {
        return;
    }
    int nCentredY = pCel->nOffsetY / 2;
    int nDrawX = nPosX + pCel->nOffsetX + nCentredY;
    int nDrawY = nPosY + nCentredY;
    int nRows = nHeight >> 1;
    if (nRows <= 0) {
        return;
    }
    GpuInstance in = Blank();
    if (!Rect(in, nDrawX - nRows + 1, nDrawY - nRows + 1, nDrawX + nWidth, nDrawY + 1, ScreenClip())) {
        return;
    }
    in.src[0] = nDrawX;
    in.src[1] = nDrawY;
    in.src[2] = e.nX;
    in.src[3] = e.nY;
    in.shape[0] = nWidth;
    in.shape[1] = nHeight;
    in.shape[2] = KIND_SHADOW;
    in.lut[3] = 0;
    bool bBlended = s.pSettings && s.pSettings->bBlendedShadows;
    in.lut[2] = bBlended ? 192 : kAlphaOpaque;
    Push(bBlended ? BLEND_ALPHA : BLEND_OPAQUE, in);
}

void __fastcall DrawImageFast(D2GfxDataStrc *, int, int, BYTE) {
}

BOOL __fastcall DrawWallTile(D2TileLibraryEntryStrc * pTile, int nPosX, int nPosY, D2GfxLightStrc * pLight,
                             int nScreenPanels) {
    State & s = S();
    if (!D2CMP::SRC::SpriteCache::SPRITECACHE_AllocEntry(pTile, 1, 0)) {
        return 0;
    }
    int nClipLeft = -0x20;
    int nClipRight = s.nWidth;
    if (nScreenPanels == 2) {
        nClipLeft = nClipRight / 2 - 0x20;
    } else if (nScreenPanels == 1) {
        nClipRight -= nClipRight / 2;
    }
    const DWORD * pColumnLight = (const DWORD *)pLight;
    BOOL bDrawn = 0;
    for (int i = 0; i < pTile->nSubTiles; i++) {
        D2GroundSubTileStrc * pSub = &pTile->pSubTiles[i];
        int nX = nPosX + pSub->nOffsetX;
        int nY = nPosY + pSub->nOffsetY;
        if (nX >= nClipLeft && nX < nClipRight && nY > -0x21 && nY < s.nHeight + 0x20) {
            const DWORD * pEntry = &pColumnLight[pSub->nOffsetX >> 5];
            int32_t aCorners[4] = {(int32_t)(pEntry[0] & 0xFF), (int32_t)(pEntry[1] & 0xFF), 0, 0};
            aCorners[2] = aCorners[1];
            aCorners[3] = aCorners[0];
            bDrawn = 1;
            WallBlock(pSub->pPixelData, nX, nY, aCorners);
        }
    }
    return bDrawn;
}

// UniDrawTransWallTile, then fpDrawRoofTile: lit along the row, blended by the alpha's band.
BOOL __fastcall DrawTransWallTile(D2TileLibraryEntryStrc * pTile, int nPosX, int nPosY, D2GfxLightStrc * pLight,
                                  int nScreenPanels, BYTE nAlpha) {
    State & s = S();
    if (!D2CMP::SRC::SpriteCache::SPRITECACHE_AllocEntry(pTile, 1, 0)) {
        return 0;
    }
    int nClipLeft = -0x20;
    int nClipRight = s.nWidth;
    if (nScreenPanels == 1) {
        nClipRight -= 0x140;
    } else if (nScreenPanels == 2) {
        nClipLeft = 0x120;
    }
    const DWORD * pColumnLight = (const DWORD *)pLight;
    int nBand = TileAlpha(nAlpha);
    Clip c = TileClip();
    BOOL bDrawn = 0;
    for (int i = 0; i < pTile->nSubTiles; i++) {
        D2GroundSubTileStrc * pSub = &pTile->pSubTiles[i];
        int nX = nPosX + pSub->nOffsetX;
        int nY = nPosY + pSub->nOffsetY;
        if (!(nX >= nClipLeft && nX < nClipRight && nY > -0x21 && nY < s.nHeight + 0x20)) {
            continue;
        }
        bDrawn = 1;
        if (!nBand || nY < -0x20 || nY >= c.nBottom || nX < c.nLeft - 0x20 || nX >= c.nRight) {
            continue;
        }
        const DWORD * pEntry = &pColumnLight[pSub->nOffsetX >> 5];
        int c0 = (int)(pEntry[0] & 0xFF);
        int c1 = (int)(pEntry[1] & 0xFF);
        AtlasEntry e;
        if (!RleBlockEntry(pSub->pPixelData, 32, e)) {
            continue;
        }
        int aLight[4] = {c0 << 5, 0, c1 << 5, 0};
        Block(e, nX, nY, LIGHT_RAMP | (8 << SHIFT_SHIFT), aLight, BLEND_ALPHA, nBand);
    }
    return bDrawn;
}

// UniDrawShadowTile: the blocks copied, or blended at 0xC0 (fpDrawBlendedVisTile) when shadows are.
BOOL __fastcall DrawShadowTile(D2TileLibraryEntryStrc * pTile, int nPosX, int nPosY, int, int nScreenPanels) {
    State & s = S();
    if (!D2CMP::SRC::SpriteCache::SPRITECACHE_AllocEntry(pTile, 1, 0)) {
        return 0;
    }
    int nClipLeft = -0x20;
    int nClipRight = s.nWidth;
    if (nScreenPanels == 1) {
        nClipRight -= 0x140;
    } else if (nScreenPanels == 2) {
        nClipLeft = 0x120;
    }
    bool bBlended = s.pSettings && s.pSettings->bBlendedShadows;
    Clip c = TileClip();
    BOOL bDrawn = 0;
    for (int i = 0; i < pTile->nSubTiles; i++) {
        D2GroundSubTileStrc * pSub = &pTile->pSubTiles[i];
        int nX = nPosX + pSub->nOffsetX;
        int nY = nPosY + pSub->nOffsetY;
        if (!(nX >= nClipLeft && nX < nClipRight && nY > -0x21 && nY < s.nHeight + 0x20)) {
            continue;
        }
        bDrawn = 1;
        if (nY < -0x20 || nY >= c.nBottom || nX < c.nLeft - 0x20 || nX >= c.nRight) {
            continue;
        }
        AtlasEntry e;
        if (!RleBlockEntry(pSub->pPixelData, 32, e)) {
            continue;
        }
        Block(e, nX, nY, LIGHT_NONE, nullptr, bBlended ? BLEND_ALPHA : BLEND_OPAQUE, bBlended ? 192 : kAlphaOpaque);
    }
    return bDrawn;
}

// sUniDrawRectLine: 16.16 steps over the integer length; points outside are skipped until the
// line enters, and it stops at the first that leaves.
int StepFixed(int & nAccumulator, int nDelta) {
    nAccumulator += nDelta;
    if (nAccumulator > 0xFFFF || nAccumulator < -0xFFFF) {
        int nWhole = nAccumulator / 0x10000;
        nAccumulator -= nWhole * 0x10000;
        return nWhole;
    }
    return 0;
}

void RectLine(int nX, int nY, int nToX, int nToY, int nColor) {
    State & s = S();
    int nDX = nToX - nX;
    int nDY = nToY - nY;
    if (!nDX && !nDY) {
        return;
    }
    int nLength = 0;
    while (nLength * nLength < nDX * nDX + nDY * nDY) {
        nLength++;
    }
    int nStepX = (nDX << 16) / nLength;
    int nStepY = (nDY << 16) / nLength;
    int nFracX = 0, nFracY = 0, nStep = 0;
    for (;;) {
        if (nY >= 0 && nY < s.nHeight && nX >= 0 && nX < s.nWidth) {
            Plot(nX, nY, nColor);
            for (;;) {
                if (++nStep >= nLength) {
                    return;
                }
                nX += StepFixed(nFracX, nStepX);
                if (nX < 0 || nX >= s.nWidth) {
                    return;
                }
                nY += StepFixed(nFracY, nStepY);
                if (nY < 0 || nY >= s.nHeight) {
                    return;
                }
                Plot(nX, nY, nColor);
            }
        }
        nX += StepFixed(nFracX, nStepX);
        nY += StepFixed(nFracY, nStepY);
        if (nStep >= nLength) {
            return;
        }
        nStep++;
    }
}

void __fastcall DrawRect(RECT * pRect, BYTE nColor) {
    int nWidth = pRect->right - pRect->left;
    int nHeight = pRect->bottom - pRect->top;
    if (!nWidth || !nHeight) {
        return;
    }
    int nMidX = pRect->left + (int)((unsigned)nWidth >> 1);
    int nMidY = pRect->top + (int)((unsigned)nHeight >> 1);
    RectLine(nMidX, pRect->top, pRect->right, nMidY, nColor);
    RectLine(pRect->right, nMidY, nMidX, pRect->bottom, nColor);
    RectLine(nMidX, pRect->bottom, pRect->left, nMidY, nColor);
    RectLine(pRect->left, nMidY, nMidX, pRect->top, nColor);
}

void __fastcall DrawRectEx(RECT * pRect, BYTE nColor) {
    if (pRect->right == pRect->left || pRect->bottom == pRect->top) {
        return;
    }
    RectLine(pRect->left, pRect->top, pRect->right, pRect->top, nColor);
    RectLine(pRect->right, pRect->top, pRect->right, pRect->bottom, nColor);
    RectLine(pRect->right, pRect->bottom, pRect->left, pRect->bottom, nColor);
    RectLine(pRect->left, pRect->bottom, pRect->left, pRect->top, nColor);
}

// UniDrawSolidRect: the rectangle is clipped in place, as the caller may read it back.
void __fastcall DrawSolidRect(RECT * pRect, BYTE nColor) {
    State & s = S();
    if (pRect->right < 0 || pRect->left > s.nWidth || pRect->bottom < 0 || pRect->top > s.nHeight) {
        return;
    }
    if (pRect->left < 0) {
        pRect->left = 0;
    }
    if (pRect->right > s.nWidth) {
        pRect->right = s.nWidth;
    }
    if (pRect->top < 0) {
        pRect->top = 0;
    }
    if (pRect->bottom > s.nHeight) {
        pRect->bottom = s.nHeight;
    }
    SolidRect(pRect->left, pRect->top, pRect->right, pRect->bottom, nColor, BLEND_OPAQUE, kAlphaOpaque);
}

void __fastcall DrawSolidSquare(POINT * pCenter, BYTE nSize, BYTE nColor) {
    if (!nSize) {
        return;
    }
    int nHalf = (BYTE)(nSize - 1);
    RECT tRect = {pCenter->x - nHalf, pCenter->y - nHalf, pCenter->x + nHalf + 1, pCenter->y + nHalf + 1};
    DrawSolidRect(&tRect, nColor);
}

// UniDrawSolidRectEx: modes 0-2 blend the colour over the screen; 3, 4 and 6 pass the screen
// through the first row of their table, which is the screen blended with colour 0.
void __fastcall DrawSolidRectEx(int nXStart, int nYStart, int nXEnd, int nYEnd, BYTE nColor, DRAWMODE eDrawMode) {
    int nMode = (int)eDrawMode;
    Blend eBlend;
    int nAlpha;
    ModeBlend(nMode, eBlend, nAlpha);
    if (nMode == 3 || nMode == 4 || nMode == 6) {
        nColor = 0;
    }
    SolidRect(nXStart, nYStart, nXEnd, nYEnd, nColor, eBlend, nAlpha);
}

void __fastcall DrawSolidRectAlpha(int nXStart, int nYStart, int nXEnd, int nYEnd, DWORD dwColor, BYTE nAlpha) {
    int nMode;
    if (nAlpha >= 0xC0) {
        nMode = 5;
    } else if (nAlpha >= 0x80) {
        nMode = 2;
    } else if (nAlpha >= 0x40) {
        nMode = 1;
    } else if (nAlpha) {
        nMode = 0;
    } else {
        return;
    }
    DrawSolidRectEx(nXStart, nYStart, nXEnd, nYEnd, (BYTE)dwColor, (DRAWMODE)nMode);
}

// UniDrawLine: Bresenham, the points inside the screen.
void __fastcall DrawLine(int nXStart, int nYStart, int nXEnd, int nYEnd, BYTE nColor, BYTE) {
    int nDX = nXEnd - nXStart;
    int nDY = nYEnd - nYStart;
    int nStepX = nDX < 0 ? -1 : 1;
    int nStepY = nDY < 0 ? -1 : 1;
    nDX = abs(nDX);
    nDY = abs(nDY);
    int nX = nXStart;
    int nY = nYStart;
    Plot(nX, nY, nColor);
    int nError = 0;
    if (nDX < nDY) {
        for (int i = nDY; i > 0; i--) {
            nError += nDX;
            nY += nStepY;
            if (nError > nDY) {
                nX += nStepX;
                nError -= nDY;
            }
            Plot(nX, nY, nColor);
        }
    } else {
        for (int i = nDX; i > 0; i--) {
            nError += nDY;
            nX += nStepX;
            if (nError > nDX) {
                nY += nStepY;
                nError -= nDX;
            }
            Plot(nX, nY, nColor);
        }
    }
}

// UniDrawString: D2Win's font 13, twelve pixels lower.
void __fastcall DrawString(int nPosX, int nPosY, char * szFormat, va_list va) {
    char szBuffer[512];
    Unicode wszBuffer[512];
    vsnprintf(szBuffer, sizeof(szBuffer), szFormat, va);
    Unicode::toUnicode(wszBuffer, szBuffer, 512);
    int nOldFont = D2Win_SetTextFont(13);
    D2Win_DrawText(wszBuffer, nPosX, nPosY + 12, 0, 0);
    D2Win_SetTextFont(nOldFont);
}

void __fastcall DrawLight(DWORD *, DWORD *, int, int) {
}

void __fastcall DebugFillBackBuffer(int, int) {
}

void __fastcall ClearCaches() {
    Flush();
    ResetAtlas();
    ResetRemaps();
}

D2RendererFunctionsStrc gTable = {
    Detect,
    Init,
    Release,
    CreateWindowSlot,
    DestroyWindowSlot,
    EndCutScene,
    BeginScene,
    EndScene1,
    EndScene2,
    ResizeWindow,
    GetBackBuffer,
    ActivateWindow,
    SetOption,
    BeginCutScene,
    PlayCutScene,
    CheckCutScene,
    DecodeSmacker,
    PlayerSmacker,
    CloseSmacker,
    GetRenderStatistics,
    GetScreenSize,
    UpdateScaleFactor,
    SetGamma,
    CheckGamma,
    SetPerspectiveScale,
    AdjustPerspectivePosition,
    PerspectiveScalePosition,
    SetDefaultPerspectiveFactor,
    SetPalette,
    SetPaletteTable,
    SetGlobalLight,
    DrawGroundTile,
    DrawPerspectiveImage,
    DrawImage,
    DrawShiftedImage,
    DrawVerticalCropImage,
    DrawShadow,
    DrawImageFast,
    DrawClippedImage,
    DrawWallTile,
    DrawTransWallTile,
    DrawShadowTile,
    DrawRect,
    DrawRectEx,
    DrawSolidRect,
    DrawSolidSquare,
    DrawSolidRectEx,
    DrawSolidRectAlpha,
    DrawLine,
    ClearScreen,
    DrawString,
    DrawLight,
    DebugFillBackBuffer,
    ClearCaches,
};

} // namespace

bool IsRequested() {
    if (const char * szEnv = getenv("D2_GPU")) {
        return atoi(szEnv) != 0;
    }
    const char * szLine = GetCommandLineA();
    for (const char * p = szLine ? strstr(szLine, "-gpu") : nullptr; p; p = strstr(p + 1, "-gpu")) {
        bool bStart = p == szLine || p[-1] == ' ' || p[-1] == '"';
        bool bEnd = p[4] == 0 || p[4] == ' ' || p[4] == '"';
        if (bStart && bEnd) {
            return true;
        }
    }
    return false;
}

bool IsAvailable() {
    return CreateDevice();
}

D2RendererFunctionsStrc * FunctionTable() {
    return &gTable;
}

} // namespace Redivivus::Render::Gpu

#endif // D2_BACKEND_SDL
