// D2Gpu's HD text (gpuText.h).
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include "Source/D2Gpu/Src/gpuText.h"

#include <math.h>
#include <string.h>

#include <string>
#include <unordered_map>
#include <vector>

#include "Source/D2Gpu/Src/gpuComposite.h"
#include "Source/D2Gpu/Src/gpuShaders.h"
#include "Source/D2Uni/Src/uniInternal.h"

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wshorten-64-to-32"
#pragma clang diagnostic ignored "-Wunused-function"
#endif
#include "3rdparty/stb/stb_truetype.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace {

constexpr int kFontSlots = 14;
constexpr Uint32 kAtlasSize = 1024;
constexpr int kPad = 1;  // empty pixels around each glyph in the atlas

struct Face {
    std::vector<unsigned char> aData;
    stbtt_fontinfo tInfo;
    float fCapUnits = 0;  // the height of "H" in font units
};

// Where a rasterised glyph is in the atlas, and how it sits on the pen.
struct AtlasGlyph {
    int nX = 0, nY = 0, nW = 0, nH = 0;  // in the atlas
    int nOffsetX = 0, nOffsetY = 0;      // the bitmap's top left from the pen on the baseline
    float fAdvance = 0;                  // the font's own advance, in target pixels
};

// What text.vert reads per glyph (64 bytes, std430).
struct GpuQuad {
    float afRect[4];
    float afUV[4];
    Uint32 anInfo[4];
    Sint32 anClip[4];
};
static_assert(sizeof(GpuQuad) == 64, "text.vert reads 16 words a glyph");

struct Upload {
    int nX, nY, nW, nH;
    Uint32 nOffset;  // in the transfer buffer
};

struct State {
    // Fonts: by path, and which one each slot uses (-1: D2's own; -2: not read yet).
    std::vector<Face *> apFaces;
    std::unordered_map<std::string, int> tFaceByPath;
    int anSlotFace[kFontSlots];
    bool bSlotsRead = false;
    float fScale = 1;

    std::vector<GpuTextGlyph> aFrame;  // the last composited frame's glyphs

    SDL_GPUDevice * pDevice = nullptr;
    SDL_GPUGraphicsPipeline * pPipeline = nullptr;
    SDL_GPUSampler * pSampler = nullptr;
    SDL_GPUTexture * pAtlas = nullptr;
    SDL_GPUBuffer * pQuads = nullptr;
    Uint32 nQuadBytes = 0;
    SDL_GPUTransferBuffer * pUpload = nullptr;
    Uint32 nUploadSize = 0;

    // The atlas: a shelf packer, and what is in it.
    std::unordered_map<uint64_t, AtlasGlyph> tAtlas;
    int nShelfX = 0, nShelfY = 0, nShelfH = 0;

    // This frame's work, between Prepare and Render.
    std::vector<GpuQuad> aQuads;
    std::vector<unsigned char> aBitmaps;
    std::vector<Upload> aUploads;
    float afView[4] = {};
    float afFrame[4] = {};
    float afTarget[4] = {};
    bool bLoggedFailure = false;
};

State g;

void Fail(const char * szWhat) {
    if (!g.bLoggedFailure) {
        LogPrintf("D2Gpu text: %s: %s", szWhat, SDL_GetError());
        g.bLoggedFailure = true;
    }
}

void ReadSlots() {
    if (g.bSlotsRead) {
        return;
    }
    g.bSlotsRead = true;
    g.fScale = Win32Posix_TextScale();
    for (int nSlot = 0; nSlot < kFontSlots; nSlot++) {
        g.anSlotFace[nSlot] = -1;
        char szPath[1024];
        if (!Win32Posix_TextFont(nSlot, szPath, sizeof(szPath))) {
            continue;
        }
        auto it = g.tFaceByPath.find(szPath);
        if (it != g.tFaceByPath.end()) {
            g.anSlotFace[nSlot] = it->second;
            continue;
        }
        int nFace = -1;
        size_t nSize = 0;
        void * pData = SDL_LoadFile(szPath, &nSize);
        if (!pData) {
            LogPrintf("D2Gpu text: cannot read the font %s: %s", szPath, SDL_GetError());
        } else {
            Face * pFace = new Face();
            pFace->aData.assign((unsigned char *)pData, (unsigned char *)pData + nSize);
            SDL_free(pData);
            int nOffset = stbtt_GetFontOffsetForIndex(pFace->aData.data(), 0);
            if (nOffset < 0 || !stbtt_InitFont(&pFace->tInfo, pFace->aData.data(), nOffset)) {
                LogPrintf("D2Gpu text: %s is no TrueType or OpenType font stb_truetype reads.", szPath);
                delete pFace;
            } else {
                int x0, y0, x1, y1;
                if (stbtt_GetCodepointBox(&pFace->tInfo, 'H', &x0, &y0, &x1, &y1) && y1 > y0) {
                    pFace->fCapUnits = (float)(y1 - y0);
                } else {
                    int nAscent, nDescent, nGap;
                    stbtt_GetFontVMetrics(&pFace->tInfo, &nAscent, &nDescent, &nGap);
                    pFace->fCapUnits = (float)nAscent * 0.7f;
                }
                nFace = (int)g.apFaces.size();
                g.apFaces.push_back(pFace);
                LogPrintf("D2Gpu text: %s draws D2's font slot %d.", szPath, nSlot);
            }
        }
        g.tFaceByPath[szPath] = nFace;
        g.anSlotFace[nSlot] = nFace;
    }
}

Face * SlotFace(int nSlot) {
    ReadSlots();
    if (nSlot < 0 || nSlot >= kFontSlots || g.anSlotFace[nSlot] < 0) {
        return nullptr;
    }
    return g.apFaces[(size_t)g.anSlotFace[nSlot]];
}

void ResetAtlas() {
    g.tAtlas.clear();
    g.nShelfX = g.nShelfY = g.nShelfH = 0;
}

// The glyph at this scale, rasterised into the atlas (and queued for upload) when new. False when
// the atlas is full.
bool AtlasFind(int nFace, uint16_t wChar, float fPixelsPerUnit, const AtlasGlyph ** ppGlyph) {
    const uint64_t nKey = ((uint64_t)(Uint32)nFace << 56) ^ ((uint64_t)wChar << 32) ^
                          (uint64_t)(Uint32)lroundf(fPixelsPerUnit * 1048576.0f);
    auto it = g.tAtlas.find(nKey);
    if (it != g.tAtlas.end()) {
        *ppGlyph = &it->second;
        return true;
    }
    const stbtt_fontinfo * pInfo = &g.apFaces[(size_t)nFace]->tInfo;
    AtlasGlyph a;
    int x0, y0, x1, y1;
    stbtt_GetCodepointBitmapBox(pInfo, wChar, fPixelsPerUnit, fPixelsPerUnit, &x0, &y0, &x1, &y1);
    a.nW = x1 > x0 ? x1 - x0 : 0;
    a.nH = y1 > y0 ? y1 - y0 : 0;
    a.nOffsetX = x0;
    a.nOffsetY = y0;
    int nAdvance, nBearing;
    stbtt_GetCodepointHMetrics(pInfo, wChar, &nAdvance, &nBearing);
    a.fAdvance = (float)nAdvance * fPixelsPerUnit;
    if (a.nW > 0 && a.nH > 0) {
        if (a.nW + 2 * kPad > (int)kAtlasSize || a.nH + 2 * kPad > (int)kAtlasSize) {
            a.nW = a.nH = 0;  // larger than the atlas: not drawn
        } else {
            if (g.nShelfX + a.nW + 2 * kPad > (int)kAtlasSize) {
                g.nShelfY += g.nShelfH;
                g.nShelfX = g.nShelfH = 0;
            }
            if (g.nShelfY + a.nH + 2 * kPad > (int)kAtlasSize) {
                return false;
            }
            a.nX = g.nShelfX + kPad;
            a.nY = g.nShelfY + kPad;
            g.nShelfX += a.nW + 2 * kPad;
            g.nShelfH = g.nShelfH > a.nH + 2 * kPad ? g.nShelfH : a.nH + 2 * kPad;
            Upload u = {a.nX, a.nY, a.nW, a.nH, (Uint32)g.aBitmaps.size()};
            g.aBitmaps.resize(g.aBitmaps.size() + (size_t)a.nW * (size_t)a.nH);
            stbtt_MakeCodepointBitmap(pInfo, g.aBitmaps.data() + u.nOffset, a.nW, a.nH, a.nW, fPixelsPerUnit,
                                      fPixelsPerUnit, wChar);
            g.aUploads.push_back(u);
        }
    }
    *ppGlyph = &(g.tAtlas[nKey] = a);
    return true;
}

// The frame's quads, in the target's pixels.
bool BuildQuads(const SDL_Rect & rcView, int nFrameW, int nFrameH) {
    const float fSx = (float)rcView.w / (float)nFrameW, fSy = (float)rcView.h / (float)nFrameH;
    g.aQuads.clear();
    g.aQuads.reserve(g.aFrame.size());
    for (const GpuTextGlyph & t : g.aFrame) {
        Face * pFace = SlotFace(t.nFontSlot);
        if (!pFace || t.fCapHeight <= 0) {
            continue;
        }
        const float fPixelsPerUnit = t.fCapHeight * fSy * g.fScale / pFace->fCapUnits;
        const AtlasGlyph * pGlyph = nullptr;
        if (!AtlasFind(g.anSlotFace[t.nFontSlot], t.wChar, fPixelsPerUnit, &pGlyph)) {
            return false;  // full: the caller starts the atlas over
        }
        if (!pGlyph->nW || !pGlyph->nH) {
            continue;
        }
        const float fPen = (float)rcView.x + t.fCellX * fSx + (t.fAdvance * fSx - pGlyph->fAdvance) * 0.5f;
        const float fBase = (float)rcView.y + t.fBaseline * fSy;
        GpuQuad q;
        q.afRect[0] = floorf(fPen + 0.5f) + (float)pGlyph->nOffsetX;
        q.afRect[1] = floorf(fBase + 0.5f) + (float)pGlyph->nOffsetY;
        q.afRect[2] = q.afRect[0] + (float)pGlyph->nW;
        q.afRect[3] = q.afRect[1] + (float)pGlyph->nH;
        q.afUV[0] = (float)pGlyph->nX / (float)kAtlasSize;
        q.afUV[1] = (float)pGlyph->nY / (float)kAtlasSize;
        q.afUV[2] = (float)(pGlyph->nX + pGlyph->nW) / (float)kAtlasSize;
        q.afUV[3] = (float)(pGlyph->nY + pGlyph->nH) / (float)kAtlasSize;
        float fAlpha = t.fAlpha;
        memcpy(&q.anInfo[1], &fAlpha, 4);
        q.anInfo[0] = t.nColor;
        q.anInfo[2] = t.nSeq;
        q.anInfo[3] = 0;
        q.anClip[0] = t.nClipX0;
        q.anClip[1] = t.nClipY0;
        q.anClip[2] = t.nClipX1;
        q.anClip[3] = t.nClipY1;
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

}  // namespace

bool GpuTextHasGlyph(int nFontSlot, uint16_t wChar) {
    Face * pFace = SlotFace(nFontSlot);
    return pFace && stbtt_FindGlyphIndex(&pFace->tInfo, wChar) != 0;
}

void GpuTextSetFrame(const GpuTextGlyph * pGlyphs, int nGlyphs) {
    g.aFrame.assign(pGlyphs, pGlyphs + (nGlyphs > 0 ? nGlyphs : 0));
}

void GpuTextReset() {
    for (Face * p : g.apFaces) {
        delete p;
    }
    g.apFaces.clear();
    g.tFaceByPath.clear();
    g.bSlotsRead = false;
    g.aFrame.clear();
    ResetAtlas();
}

bool GpuTextCreate(SDL_GPUDevice * pDevice, SDL_GPUTextureFormat nTargetFormat) {
    GpuTextDestroy();
    g.pDevice = pDevice;
    SDL_GPUShader * pVertex = MakeShader(SDL_GPU_SHADERSTAGE_VERTEX, kSpirv_text_vert, sizeof(kSpirv_text_vert),
                                         kMsl_text_vert, sizeof(kMsl_text_vert), 0, 1);
    SDL_GPUShader * pFragment = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT, kSpirv_text_frag, sizeof(kSpirv_text_frag),
                                           kMsl_text_frag, sizeof(kMsl_text_frag), 2, 1);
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
    tSampler.min_filter = SDL_GPU_FILTER_NEAREST;
    tSampler.mag_filter = SDL_GPU_FILTER_NEAREST;
    tSampler.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    tSampler.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    tSampler.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    tSampler.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    g.pSampler = SDL_CreateGPUSampler(pDevice, &tSampler);
    SDL_GPUTextureCreateInfo tAtlas;
    SDL_zero(tAtlas);
    tAtlas.type = SDL_GPU_TEXTURETYPE_2D;
    tAtlas.format = SDL_GPU_TEXTUREFORMAT_R8_UNORM;
    tAtlas.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    tAtlas.width = kAtlasSize;
    tAtlas.height = kAtlasSize;
    tAtlas.layer_count_or_depth = 1;
    tAtlas.num_levels = 1;
    g.pAtlas = SDL_CreateGPUTexture(pDevice, &tAtlas);
    ResetAtlas();
    if (!g.pPipeline || !g.pSampler || !g.pAtlas) {
        LogPrintf("D2Gpu text: no pipeline, sampler or atlas (%s); D2's own fonts draw.", SDL_GetError());
        GpuTextDestroy();
        return false;
    }
    return true;
}

void GpuTextDestroy() {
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

bool GpuTextPrepare(SDL_GPUCopyPass * pCopy, const SDL_Rect & rcView, int nFrameW, int nFrameH, Uint32 nTargetW,
                    Uint32 nTargetH) {
    g.aQuads.clear();
    if (!g.pPipeline || g.aFrame.empty() || nFrameW <= 0 || nFrameH <= 0 || rcView.w <= 0 || rcView.h <= 0) {
        return false;
    }
    g.aBitmaps.clear();
    g.aUploads.clear();
    if (!BuildQuads(rcView, nFrameW, nFrameH)) {
        // The atlas is full: start it over with this frame's glyphs alone.
        ResetAtlas();
        g.aBitmaps.clear();
        g.aUploads.clear();
        if (!BuildQuads(rcView, nFrameW, nFrameH)) {
            Fail("one frame's glyphs do not fit the atlas");
            g.aQuads.clear();
            ResetAtlas();
            return false;
        }
    }
    if (g.aQuads.empty()) {
        return false;
    }

    const Uint32 nQuadBytes = (Uint32)(g.aQuads.size() * sizeof(GpuQuad));
    if (g.nQuadBytes < nQuadBytes) {
        if (g.pQuads) {
            SDL_ReleaseGPUBuffer(g.pDevice, g.pQuads);
        }
        Uint32 nNew = g.nQuadBytes ? g.nQuadBytes : 64u * 1024u;
        while (nNew < nQuadBytes) {
            nNew *= 2;
        }
        SDL_GPUBufferCreateInfo tInfo;
        SDL_zero(tInfo);
        tInfo.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        tInfo.size = nNew;
        g.pQuads = SDL_CreateGPUBuffer(g.pDevice, &tInfo);
        g.nQuadBytes = g.pQuads ? nNew : 0;
        if (!g.pQuads) {
            Fail("no glyph buffer");
            return false;
        }
    }
    const Uint32 nTotal = nQuadBytes + (Uint32)g.aBitmaps.size();
    if (g.nUploadSize < nTotal) {
        if (g.pUpload) {
            SDL_ReleaseGPUTransferBuffer(g.pDevice, g.pUpload);
        }
        Uint32 nNew = g.nUploadSize ? g.nUploadSize : 256u * 1024u;
        while (nNew < nTotal) {
            nNew *= 2;
        }
        SDL_GPUTransferBufferCreateInfo tInfo;
        SDL_zero(tInfo);
        tInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tInfo.size = nNew;
        g.pUpload = SDL_CreateGPUTransferBuffer(g.pDevice, &tInfo);
        g.nUploadSize = g.pUpload ? nNew : 0;
        if (!g.pUpload) {
            Fail("no transfer buffer");
            return false;
        }
    }
    Uint8 * pMapped = (Uint8 *)SDL_MapGPUTransferBuffer(g.pDevice, g.pUpload, true);
    if (!pMapped) {
        Fail("cannot map the transfer buffer");
        return false;
    }
    memcpy(pMapped, g.aQuads.data(), nQuadBytes);
    if (!g.aBitmaps.empty()) {
        memcpy(pMapped + nQuadBytes, g.aBitmaps.data(), g.aBitmaps.size());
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

void GpuTextRender(SDL_GPUCommandBuffer * pCommands, SDL_GPUTexture * pTarget, SDL_GPUTexture * pPalette) {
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
    SDL_GPUTextureSamplerBinding atSamplers[2] = {{g.pAtlas, g.pSampler}, {pPalette, g.pSampler}};
    SDL_BindGPUFragmentSamplers(pPass, 0, atSamplers, 2);
    SDL_BindGPUFragmentStorageBuffers(pPass, 0, &pWriter, 1);
    SDL_PushGPUVertexUniformData(pCommands, 0, g.afTarget, sizeof(g.afTarget));
    float afFragment[8] = {g.afView[0], g.afView[1], g.afView[2], g.afView[3], g.afFrame[0], g.afFrame[1], 0, 0};
    SDL_PushGPUFragmentUniformData(pCommands, 0, afFragment, sizeof(afFragment));
    SDL_DrawGPUPrimitives(pPass, (Uint32)g.aQuads.size() * 6u, 1, 0, 0);
    SDL_EndGPURenderPass(pPass);
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
