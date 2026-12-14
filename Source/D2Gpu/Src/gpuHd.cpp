// D2Gpu's HD asset packs (gpuHd.h).
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include "Source/D2Gpu/Src/gpuHd.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Source/D2Gpu/Src/gpuComposite.h"
#include "Source/D2Gpu/Src/gpuShaders.h"
#include "Source/D2Uni/Src/uniInternal.h"

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshorten-64-to-32"
#pragma clang diagnostic ignored "-Wunused-function"
#elif defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_NO_STDIO_WRITE
#include "3rdparty/stb/stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "3rdparty/stb/stb_image_write.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#elif defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace {

constexpr Uint32 kAtlasSize = 2048;  // RGBA: 16 MB
constexpr int kPad = 1;

struct AtlasPicture {
    int nX = 0, nY = 0, nW = 0, nH = 0;
    bool bOk = false;  // false: it could not be read, or is larger than the atlas
};

// What text.vert reads per quad (64 bytes, std430).
struct GpuQuad {
    float afRect[4];
    float afUV[4];
    Uint32 anInfo[4];
    Sint32 anClip[4];
};
static_assert(sizeof(GpuQuad) == 64, "text.vert reads 16 words a quad");

struct Upload {
    int nX, nY, nW, nH;
    Uint32 nOffset;
};

struct State {
    bool bRead = false;
    char szPack[1024] = "";
    char szDump[1024] = "";
    std::unordered_set<uint64_t> tPack;    // the keys the pack has
    std::unordered_set<uint64_t> tDumped;  // the keys written this run

    std::vector<GpuHdSprite> aFrame;

    SDL_GPUDevice * pDevice = nullptr;
    SDL_GPUGraphicsPipeline * pPipeline = nullptr;
    SDL_GPUSampler * pSampler = nullptr;
    SDL_GPUTexture * pAtlas = nullptr;
    SDL_GPUBuffer * pQuads = nullptr;
    Uint32 nQuadBytes = 0;
    SDL_GPUTransferBuffer * pUpload = nullptr;
    Uint32 nUploadSize = 0;

    std::unordered_map<uint64_t, AtlasPicture> tAtlas;
    int nShelfX = 0, nShelfY = 0, nShelfH = 0;

    std::vector<GpuQuad> aQuads;
    std::vector<unsigned char> aPixels;
    std::vector<Upload> aUploads;
    float afView[4] = {};
    float afFrame[4] = {};
    float afTarget[4] = {};
    bool bLoggedFailure = false;
};

State g;

void Fail(const char * szWhat) {
    if (!g.bLoggedFailure) {
        LogPrintf("D2Gpu HD: %s: %s", szWhat, SDL_GetError());
        g.bLoggedFailure = true;
    }
}

void ReadSettings() {
    if (g.bRead) {
        return;
    }
    g.bRead = true;
    Win32Posix_HdFolders(g.szPack, sizeof(g.szPack), g.szDump, sizeof(g.szDump));
    int nCount = 0;
    char ** apNames = g.szPack[0] ? SDL_GlobDirectory(g.szPack, "*.png", SDL_GLOB_CASEINSENSITIVE, &nCount) : nullptr;
    for (int i = 0; apNames && i < nCount; i++) {
        const char * szName = strrchr(apNames[i], '/') ? strrchr(apNames[i], '/') + 1 : apNames[i];
        char * szEnd = nullptr;
        uint64_t nKey = strtoull(szName, &szEnd, 16);
        if (szEnd == szName + 16 && SDL_strcasecmp(szEnd, ".png") == 0) {
            g.tPack.insert(nKey);
        }
    }
    SDL_free(apNames);
    if (!g.tPack.empty()) {
        LogPrintf("D2Gpu HD: %d pictures in %s.", (int)g.tPack.size(), g.szPack);
    }
    if (g.szDump[0]) {
        SDL_CreateDirectory(g.szDump);
        LogPrintf("D2Gpu HD: writing the frames drawn to %s.", g.szDump);
    }
}

void ResetAtlas() {
    g.tAtlas.clear();
    g.nShelfX = g.nShelfY = g.nShelfH = 0;
}

// The picture in the atlas, read and queued for upload when new. False when the atlas is full.
bool AtlasFind(uint64_t nKey, const AtlasPicture ** ppPicture) {
    auto it = g.tAtlas.find(nKey);
    if (it != g.tAtlas.end()) {
        *ppPicture = &it->second;
        return true;
    }
    AtlasPicture a;
    char szPath[1100];
    snprintf(szPath, sizeof(szPath), "%s/%016" PRIx64 ".png", g.szPack, nKey);
    int nW = 0, nH = 0, nChannels = 0;
    stbi_uc * pPixels = stbi_load(szPath, &nW, &nH, &nChannels, 4);
    if (!pPixels) {
        LogPrintf("D2Gpu HD: cannot read %s: %s", szPath, stbi_failure_reason());
    } else if (nW + 2 * kPad > (int)kAtlasSize || nH + 2 * kPad > (int)kAtlasSize) {
        LogPrintf("D2Gpu HD: %s is %dx%d, larger than the atlas (%u).", szPath, nW, nH, kAtlasSize);
    } else {
        if (g.nShelfX + nW + 2 * kPad > (int)kAtlasSize) {
            g.nShelfY += g.nShelfH;
            g.nShelfX = g.nShelfH = 0;
        }
        if (g.nShelfY + nH + 2 * kPad > (int)kAtlasSize) {
            stbi_image_free(pPixels);
            return false;
        }
        a.nX = g.nShelfX + kPad;
        a.nY = g.nShelfY + kPad;
        a.nW = nW;
        a.nH = nH;
        a.bOk = true;
        g.nShelfX += nW + 2 * kPad;
        g.nShelfH = g.nShelfH > nH + 2 * kPad ? g.nShelfH : nH + 2 * kPad;
        Upload u = {a.nX, a.nY, nW, nH, (Uint32)g.aPixels.size()};
        g.aPixels.insert(g.aPixels.end(), pPixels, pPixels + (size_t)nW * (size_t)nH * 4);
        g.aUploads.push_back(u);
    }
    if (pPixels) {
        stbi_image_free(pPixels);
    }
    *ppPicture = &(g.tAtlas[nKey] = a);
    return true;
}

bool BuildQuads(const SDL_Rect & rcView, int nFrameW, int nFrameH) {
    const float fSx = (float)rcView.w / (float)nFrameW, fSy = (float)rcView.h / (float)nFrameH;
    g.aQuads.clear();
    g.aQuads.reserve(g.aFrame.size());
    for (const GpuHdSprite & s : g.aFrame) {
        const AtlasPicture * pPicture = nullptr;
        if (!AtlasFind(s.nKey, &pPicture)) {
            return false;
        }
        if (!pPicture->bOk) {
            continue;
        }
        GpuQuad q;
        q.afRect[0] = (float)rcView.x + (float)s.nX * fSx;
        q.afRect[1] = (float)rcView.y + (float)s.nY * fSy;
        q.afRect[2] = (float)rcView.x + (float)(s.nX + s.nW) * fSx;
        q.afRect[3] = (float)rcView.y + (float)(s.nY + s.nH) * fSy;
        q.afUV[0] = (float)pPicture->nX / (float)kAtlasSize;
        q.afUV[1] = (float)pPicture->nY / (float)kAtlasSize;
        q.afUV[2] = (float)(pPicture->nX + pPicture->nW) / (float)kAtlasSize;
        q.afUV[3] = (float)(pPicture->nY + pPicture->nH) / (float)kAtlasSize;
        q.anInfo[0] = s.nTint;
        memcpy(&q.anInfo[1], &s.fAlpha, 4);
        q.anInfo[2] = s.nSeq;
        q.anInfo[3] = 0;
        q.anClip[0] = s.nClipX0;
        q.anClip[1] = s.nClipY0;
        q.anClip[2] = s.nClipX1;
        q.anClip[3] = s.nClipY1;
        g.aQuads.push_back(q);
    }
    return true;
}

SDL_GPUShader * MakeShader(SDL_GPUShaderStage nStage, const unsigned char * pSpirv, size_t nSpirv,
                           const unsigned char * pMsl, size_t nMsl, Uint32 nSamplers, Uint32 nStorageBuffers) {
    SDL_GPUShaderFormat nFormats = SDL_GetGPUShaderFormats(g.pDevice);
    SDL_GPUShaderCreateInfo tInfo;
    SDL_zero(tInfo);
    if (nFormats & SDL_GPU_SHADERFORMAT_SPIRV) {
        tInfo.code = pSpirv;
        tInfo.code_size = nSpirv;
        tInfo.entrypoint = "main";
        tInfo.format = SDL_GPU_SHADERFORMAT_SPIRV;
    } else if (nFormats & SDL_GPU_SHADERFORMAT_MSL) {
        tInfo.code = pMsl;
        tInfo.code_size = nMsl - 1;
        tInfo.entrypoint = "main0";
        tInfo.format = SDL_GPU_SHADERFORMAT_MSL;
    } else {
        return nullptr;
    }
    tInfo.stage = nStage;
    tInfo.num_samplers = nSamplers;
    tInfo.num_uniform_buffers = 1;
    tInfo.num_storage_buffers = nStorageBuffers;
    return SDL_CreateGPUShader(g.pDevice, &tInfo);
}

// A buffer of at least nSize bytes, doubled from nFirst.
template <typename T, typename MakeFn>
bool Grow(T *& p, Uint32 & nHave, Uint32 nSize, Uint32 nFirst, MakeFn Make) {
    if (nHave >= nSize && p) {
        return true;
    }
    Uint32 nNew = nHave ? nHave : nFirst;
    while (nNew < nSize) {
        nNew *= 2;
    }
    p = Make(p, nNew);
    nHave = p ? nNew : 0;
    return p != nullptr;
}

}  // namespace

bool GpuHdHas(uint64_t nKey) {
    ReadSettings();
    return !g.tPack.empty() && g.tPack.count(nKey) != 0;
}

bool GpuHdDumping() {
    ReadSettings();
    return g.szDump[0] != 0;
}

bool GpuHdShouldDump(uint64_t nKey) {
    return GpuHdDumping() && g.tDumped.count(nKey) == 0;
}

void GpuHdDump(uint64_t nKey, const uint16_t * pPixels, int nWidth, int nHeight, const uint32_t * pPalette) {
    if (!GpuHdDumping() || nWidth <= 0 || nHeight <= 0 || !pPalette || !g.tDumped.insert(nKey).second) {
        return;
    }
    std::vector<uint8_t> aRgba((size_t)nWidth * (size_t)nHeight * 4);
    for (size_t i = 0; i < (size_t)nWidth * (size_t)nHeight; i++) {
        uint32_t n = pPalette[pPixels[i] & 0xFF];
        aRgba[i * 4 + 0] = (uint8_t)(n >> 16);
        aRgba[i * 4 + 1] = (uint8_t)(n >> 8);
        aRgba[i * 4 + 2] = (uint8_t)n;
        aRgba[i * 4 + 3] = (pPixels[i] & 0x100) ? 0xFF : 0;
    }
    char szPath[1100];
    snprintf(szPath, sizeof(szPath), "%s/%016" PRIx64 ".png", g.szDump, nKey);
    if (!stbi_write_png(szPath, nWidth, nHeight, 4, aRgba.data(), nWidth * 4)) {
        LogPrintf("D2Gpu HD: cannot write %s.", szPath);
    }
}

void GpuHdSetFrame(const GpuHdSprite * pSprites, int nSprites) {
    g.aFrame.assign(pSprites, pSprites + (nSprites > 0 ? nSprites : 0));
}

void GpuHdReset() {
    g.bRead = false;
    g.szPack[0] = g.szDump[0] = 0;
    g.tPack.clear();
    g.tDumped.clear();
    g.aFrame.clear();
    ResetAtlas();
}

bool GpuHdCreate(SDL_GPUDevice * pDevice, SDL_GPUTextureFormat nTargetFormat) {
    GpuHdDestroy();
    g.pDevice = pDevice;
    SDL_GPUShader * pVertex = MakeShader(SDL_GPU_SHADERSTAGE_VERTEX, kSpirv_text_vert, sizeof(kSpirv_text_vert),
                                         kMsl_text_vert, sizeof(kMsl_text_vert), 0, 1);
    SDL_GPUShader * pFragment = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT, kSpirv_hd_frag, sizeof(kSpirv_hd_frag),
                                           kMsl_hd_frag, sizeof(kMsl_hd_frag), 1, 1);
    if (pVertex && pFragment) {
        SDL_GPUColorTargetDescription tTarget;
        SDL_zero(tTarget);
        tTarget.format = nTargetFormat;
        tTarget.blend_state.enable_blend = true;
        tTarget.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        tTarget.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        tTarget.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        tTarget.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        tTarget.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        tTarget.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        SDL_GPUGraphicsPipelineCreateInfo tInfo;
        SDL_zero(tInfo);
        tInfo.vertex_shader = pVertex;
        tInfo.fragment_shader = pFragment;
        tInfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        tInfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
        tInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
        tInfo.target_info.color_target_descriptions = &tTarget;
        tInfo.target_info.num_color_targets = 1;
        g.pPipeline = SDL_CreateGPUGraphicsPipeline(pDevice, &tInfo);
    }
    for (SDL_GPUShader * p : {pVertex, pFragment}) {
        if (p) {
            SDL_ReleaseGPUShader(pDevice, p);
        }
    }
    SDL_GPUSamplerCreateInfo tSampler;
    SDL_zero(tSampler);
    tSampler.min_filter = SDL_GPU_FILTER_LINEAR;  // the pictures are any size: stretched smoothly
    tSampler.mag_filter = SDL_GPU_FILTER_LINEAR;
    tSampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    tSampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    tSampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    tSampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g.pSampler = SDL_CreateGPUSampler(pDevice, &tSampler);
    SDL_GPUTextureCreateInfo tAtlas;
    SDL_zero(tAtlas);
    tAtlas.type = SDL_GPU_TEXTURETYPE_2D;
    tAtlas.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tAtlas.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tAtlas.width = kAtlasSize;
    tAtlas.height = kAtlasSize;
    tAtlas.layer_count_or_depth = 1;
    tAtlas.num_levels = 1;
    g.pAtlas = SDL_CreateGPUTexture(pDevice, &tAtlas);
    ResetAtlas();
    if (!g.pPipeline || !g.pSampler || !g.pAtlas) {
        LogPrintf("D2Gpu HD: no pipeline, sampler or atlas (%s); D2's own frames draw.", SDL_GetError());
        GpuHdDestroy();
        return false;
    }
    return true;
}

void GpuHdDestroy() {
    if (!g.pDevice) {
        return;
    }
    if (g.pPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(g.pDevice, g.pPipeline);
    }
    if (g.pSampler) {
        SDL_ReleaseGPUSampler(g.pDevice, g.pSampler);
    }
    if (g.pAtlas) {
        SDL_ReleaseGPUTexture(g.pDevice, g.pAtlas);
    }
    if (g.pQuads) {
        SDL_ReleaseGPUBuffer(g.pDevice, g.pQuads);
    }
    if (g.pUpload) {
        SDL_ReleaseGPUTransferBuffer(g.pDevice, g.pUpload);
    }
    g.pDevice = nullptr;
    g.pPipeline = nullptr;
    g.pSampler = nullptr;
    g.pAtlas = nullptr;
    g.pQuads = nullptr;
    g.nQuadBytes = 0;
    g.pUpload = nullptr;
    g.nUploadSize = 0;
    g.aQuads.clear();
    ResetAtlas();
}

bool GpuHdPrepare(SDL_GPUCopyPass * pCopy, const SDL_Rect & rcView, int nFrameW, int nFrameH, Uint32 nTargetW,
                  Uint32 nTargetH) {
    g.aQuads.clear();
    if (!g.pPipeline || g.aFrame.empty() || nFrameW <= 0 || nFrameH <= 0 || rcView.w <= 0 || rcView.h <= 0) {
        return false;
    }
    g.aPixels.clear();
    g.aUploads.clear();
    if (!BuildQuads(rcView, nFrameW, nFrameH)) {
        // The atlas is full: start it over with this frame's pictures alone.
        ResetAtlas();
        g.aPixels.clear();
        g.aUploads.clear();
        if (!BuildQuads(rcView, nFrameW, nFrameH)) {
            Fail("one frame's pictures do not fit the atlas");
            g.aQuads.clear();
            ResetAtlas();
            return false;
        }
    }
    if (g.aQuads.empty()) {
        return false;
    }
    const Uint32 nQuadBytes = (Uint32)(g.aQuads.size() * sizeof(GpuQuad));
    SDL_GPUDevice * pDevice = g.pDevice;
    bool bOk = Grow(g.pQuads, g.nQuadBytes, nQuadBytes, 64u * 1024u, [&](SDL_GPUBuffer * pOld, Uint32 nSize) {
        if (pOld) {
            SDL_ReleaseGPUBuffer(pDevice, pOld);
        }
        SDL_GPUBufferCreateInfo tInfo;
        SDL_zero(tInfo);
        tInfo.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        tInfo.size = nSize;
        return SDL_CreateGPUBuffer(pDevice, &tInfo);
    });
    const Uint32 nTotal = nQuadBytes + (Uint32)g.aPixels.size();
    bOk = bOk && Grow(g.pUpload, g.nUploadSize, nTotal, 1024u * 1024u, [&](SDL_GPUTransferBuffer * pOld, Uint32 nSize) {
              if (pOld) {
                  SDL_ReleaseGPUTransferBuffer(pDevice, pOld);
              }
              SDL_GPUTransferBufferCreateInfo tInfo;
              SDL_zero(tInfo);
              tInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
              tInfo.size = nSize;
              return SDL_CreateGPUTransferBuffer(pDevice, &tInfo);
          });
    Uint8 * pMapped = bOk ? (Uint8 *)SDL_MapGPUTransferBuffer(g.pDevice, g.pUpload, true) : nullptr;
    if (!pMapped) {
        Fail("no buffers for the pictures");
        g.aQuads.clear();
        return false;
    }
    memcpy(pMapped, g.aQuads.data(), nQuadBytes);
    if (!g.aPixels.empty()) {
        memcpy(pMapped + nQuadBytes, g.aPixels.data(), g.aPixels.size());
    }
    SDL_UnmapGPUTransferBuffer(g.pDevice, g.pUpload);
    SDL_GPUTransferBufferLocation tSource = {g.pUpload, 0};
    SDL_GPUBufferRegion tDest = {g.pQuads, 0, nQuadBytes};
    SDL_UploadToGPUBuffer(pCopy, &tSource, &tDest, true);
    for (const Upload & u : g.aUploads) {
        SDL_GPUTextureTransferInfo tPixels;
        SDL_zero(tPixels);
        tPixels.transfer_buffer = g.pUpload;
        tPixels.offset = nQuadBytes + u.nOffset;
        tPixels.pixels_per_row = (Uint32)u.nW;
        tPixels.rows_per_layer = (Uint32)u.nH;
        SDL_GPUTextureRegion tRegion;
        SDL_zero(tRegion);
        tRegion.texture = g.pAtlas;
        tRegion.x = (Uint32)u.nX;
        tRegion.y = (Uint32)u.nY;
        tRegion.w = (Uint32)u.nW;
        tRegion.h = (Uint32)u.nH;
        tRegion.d = 1;
        SDL_UploadToGPUTexture(pCopy, &tPixels, &tRegion, false);
    }
    g.afView[0] = (float)rcView.x;
    g.afView[1] = (float)rcView.y;
    g.afView[2] = (float)rcView.w / (float)nFrameW;
    g.afView[3] = (float)rcView.h / (float)nFrameH;
    g.afFrame[0] = (float)nFrameW;
    g.afFrame[1] = (float)nFrameH;
    g.afTarget[0] = (float)nTargetW;
    g.afTarget[1] = (float)nTargetH;
    return true;
}

void GpuHdRender(SDL_GPUCommandBuffer * pCommands, SDL_GPUTexture * pTarget) {
    SDL_GPUBuffer * pWriter = GpuCompositeWriterBuffer();
    if (g.aQuads.empty() || !pWriter) {
        return;
    }
    SDL_GPUColorTargetInfo tTarget;
    SDL_zero(tTarget);
    tTarget.texture = pTarget;
    tTarget.load_op = SDL_GPU_LOADOP_LOAD;
    tTarget.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass * pPass = SDL_BeginGPURenderPass(pCommands, &tTarget, 1, nullptr);
    SDL_BindGPUGraphicsPipeline(pPass, g.pPipeline);
    SDL_BindGPUVertexStorageBuffers(pPass, 0, &g.pQuads, 1);
    SDL_GPUTextureSamplerBinding tAtlas = {g.pAtlas, g.pSampler};
    SDL_BindGPUFragmentSamplers(pPass, 0, &tAtlas, 1);
    SDL_BindGPUFragmentStorageBuffers(pPass, 0, &pWriter, 1);
    SDL_PushGPUVertexUniformData(pCommands, 0, g.afTarget, sizeof(g.afTarget));
    float afFragment[8] = {g.afView[0], g.afView[1], g.afView[2], g.afView[3], g.afFrame[0], g.afFrame[1], 0, 0};
    SDL_PushGPUFragmentUniformData(pCommands, 0, afFragment, sizeof(afFragment));
    SDL_DrawGPUPrimitives(pPass, (Uint32)g.aQuads.size() * 6u, 1, 0, 0);
    SDL_EndGPURenderPass(pPass);
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
