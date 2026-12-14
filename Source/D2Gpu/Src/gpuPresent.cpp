// D2Gpu: the game's picture on SDL3's GPU API (gpuPresent.h).
//
// Each frame:
//   1. the frame's pixels (and, at 8 bits, the 256 palette colours) go up through one transfer
//      buffer: into an R8 texture of indices and a 256 x 1 colour texture, or (a cutscene's ARGB
//      words) straight into a colour texture;
//   2. at 8 bits, index.frag draws the indices through the palette into the picture texture, at a
//      whole multiple of the frame's size when sharp scaling asks for one;
//   3. the composite (the drawable's size) is cleared black, the picture is blitted into the
//      viewport, nearest or linear as the scaling asks, and the touch buttons are drawn over it;
//   4. the composite is blitted to the swapchain.
// The composite is kept so the presented picture can be read back (GpuReadPresented: the
// screenshot step of a script, the tests) and, later, so post-processing passes have a target.
//
// The touch buttons are drawn by D2Uni's own code (UniDrawTouchOverlay) with SDL's software
// renderer into a picture of the drawable's size, made again only when a button changes, and
// drawn over the composite premultiplied.
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include "Source/D2Gpu/Src/gpuPresent.h"

#include <string.h>

#include <initializer_list>

#include "Source/D2Gpu/Src/gpuComposite.h"
#include "Source/D2Gpu/Src/gpuShaders.h"
#include "Source/D2Gpu/Src/gpuHd.h"
#include "Source/D2Gpu/Src/gpuText.h"
#include "Source/D2Uni/Src/uniInternal.h"

namespace {

constexpr SDL_GPUTextureFormat kColorFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;  // ARGB8888 words
constexpr int kMaxButtons = 32;

struct Texture {
    SDL_GPUTexture * pTexture = nullptr;
    Uint32 nWidth = 0, nHeight = 0;
};

struct Overlay {
    Texture tTexture;
    int nButtons = 0;
    Win32PosixTouchButton aButtons[kMaxButtons];
    float fOpacity = 0;
};

struct State {
    SDL_GPUDevice * pDevice = nullptr;
    SDL_Window * pWindow = nullptr;
    SDL_GPUGraphicsPipeline * pIndexPipeline = nullptr;
    SDL_GPUGraphicsPipeline * pFramePipeline = nullptr;  // the indices from the compositor's frame
    SDL_GPUGraphicsPipeline * pOverlayPipeline = nullptr;
    SDL_GPUGraphicsPipeline * pPostPipeline = nullptr;  // post.frag: effects over the picture
    SDL_GPUSampler * pNearest = nullptr;
    SDL_GPUSampler * pLinear = nullptr;
    Texture tIndex;      // R8, the frame's size
    Texture tDirect;     // colour, the frame's size (a cutscene)
    Texture tPalette;    // colour, 256 x 1
    Texture tPicture;    // colour, the frame's size times the multiple
    Texture tComposite;  // colour, the drawable's size
    Texture tPost;       // colour, the drawable's size: the composite with the effects
    Texture * pShown = nullptr;  // the one put on screen last
    Win32PosixPost tPost_;
    bool bPostOn = false;
    SDL_GPUTransferBuffer * pUpload = nullptr;
    Uint32 nUploadSize = 0;
    Overlay tOverlay;
    bool bPresented = false;
    bool bLoggedFailure = false;
};

State g;

void DropTexture(Texture & t) {
    if (t.pTexture) {
        SDL_ReleaseGPUTexture(g.pDevice, t.pTexture);
    }
    t = Texture();
}

// The texture at this size and format, made again when the size changes.
bool EnsureTexture(Texture & t, Uint32 nWidth, Uint32 nHeight, SDL_GPUTextureFormat nFormat,
                   SDL_GPUTextureUsageFlags nUsage) {
    if (t.pTexture && t.nWidth == nWidth && t.nHeight == nHeight) {
        return true;
    }
    DropTexture(t);
    SDL_GPUTextureCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.type = SDL_GPU_TEXTURETYPE_2D;
    tInfo.format = nFormat;
    tInfo.usage = nUsage;
    tInfo.width = nWidth;
    tInfo.height = nHeight;
    tInfo.layer_count_or_depth = 1;
    tInfo.num_levels = 1;
    t.pTexture = SDL_CreateGPUTexture(g.pDevice, &tInfo);
    if (!t.pTexture) {
        LogPrintf("D2Gpu: no %ux%u texture: %s", nWidth, nHeight, SDL_GetError());
        return false;
    }
    t.nWidth = nWidth;
    t.nHeight = nHeight;
    return true;
}

SDL_GPUShader * MakeShader(SDL_GPUShaderStage nStage, const unsigned char * pSpirv, size_t nSpirv,
                           const unsigned char * pMsl, size_t nMsl, Uint32 nSamplers, Uint32 nUniformBuffers,
                           Uint32 nStorageBuffers = 0) {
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
        tInfo.code_size = nMsl - 1;  // the source without its NUL
        tInfo.entrypoint = "main0";  // spirv-cross's name for main
        tInfo.format = SDL_GPU_SHADERFORMAT_MSL;
    } else {
        SDL_SetError("no shader format D2Gpu carries (SPIR-V, MSL)");
        return nullptr;
    }
    tInfo.stage = nStage;
    tInfo.num_samplers = nSamplers;
    tInfo.num_uniform_buffers = nUniformBuffers;
    tInfo.num_storage_buffers = nStorageBuffers;
    return SDL_CreateGPUShader(g.pDevice, &tInfo);
}

SDL_GPUGraphicsPipeline * MakePipeline(SDL_GPUShader * pVertex, SDL_GPUShader * pFragment, bool bPremultiplied) {
    SDL_GPUColorTargetDescription tTarget;
    SDL_zero(tTarget);
    tTarget.format = kColorFormat;
    if (bPremultiplied) {
        tTarget.blend_state.enable_blend = true;
        tTarget.blend_state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        tTarget.blend_state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        tTarget.blend_state.color_blend_op = SDL_GPU_BLENDOP_ADD;
        tTarget.blend_state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        tTarget.blend_state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        tTarget.blend_state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    }
    SDL_GPUGraphicsPipelineCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.vertex_shader = pVertex;
    tInfo.fragment_shader = pFragment;
    tInfo.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    tInfo.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    tInfo.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    tInfo.target_info.color_target_descriptions = &tTarget;
    tInfo.target_info.num_color_targets = 1;
    return SDL_CreateGPUGraphicsPipeline(g.pDevice, &tInfo);
}

SDL_GPUSampler * MakeSampler(SDL_GPUFilter nFilter) {
    SDL_GPUSamplerCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.min_filter = nFilter;
    tInfo.mag_filter = nFilter;
    tInfo.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    tInfo.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    tInfo.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    tInfo.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    return SDL_CreateGPUSampler(g.pDevice, &tInfo);
}

bool MakePipelines() {
    SDL_GPUShader * pVertex = MakeShader(SDL_GPU_SHADERSTAGE_VERTEX, kSpirv_fullscreen_vert, sizeof(kSpirv_fullscreen_vert),
                                         kMsl_fullscreen_vert, sizeof(kMsl_fullscreen_vert), 0, 0);
    SDL_GPUShader * pIndex = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT, kSpirv_index_frag, sizeof(kSpirv_index_frag),
                                        kMsl_index_frag, sizeof(kMsl_index_frag), 2, 1);
    SDL_GPUShader * pOverlay = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT, kSpirv_overlay_frag, sizeof(kSpirv_overlay_frag),
                                          kMsl_overlay_frag, sizeof(kMsl_overlay_frag), 1, 0);
    SDL_GPUShader * pPost = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT, kSpirv_post_frag, sizeof(kSpirv_post_frag),
                                       kMsl_post_frag, sizeof(kMsl_post_frag), 1, 1);
    SDL_GPUShader * pFrame = MakeShader(SDL_GPU_SHADERSTAGE_FRAGMENT, kSpirv_index_frame_frag, sizeof(kSpirv_index_frame_frag),
                                        kMsl_index_frame_frag, sizeof(kMsl_index_frame_frag), 1, 1, 1);
    if (pVertex && pIndex && pOverlay) {
        g.pIndexPipeline = MakePipeline(pVertex, pIndex, false);
        g.pOverlayPipeline = MakePipeline(pVertex, pOverlay, true);
    }
    if (pVertex && pFrame) {
        g.pFramePipeline = MakePipeline(pVertex, pFrame, false);  // optional: the compositor needs it
    }
    if (pVertex && pPost) {
        g.pPostPipeline = MakePipeline(pVertex, pPost, false);  // optional: no effects without it
    }
    for (SDL_GPUShader * p : {pVertex, pIndex, pOverlay, pFrame, pPost}) {
        if (p) {
            SDL_ReleaseGPUShader(g.pDevice, p);
        }
    }
    g.pNearest = MakeSampler(SDL_GPU_FILTER_NEAREST);
    g.pLinear = MakeSampler(SDL_GPU_FILTER_LINEAR);
    return g.pIndexPipeline && g.pOverlayPipeline && g.pNearest && g.pLinear;
}

// The transfer buffer, at least nSize bytes.
bool EnsureUpload(Uint32 nSize) {
    if (g.pUpload && g.nUploadSize >= nSize) {
        return true;
    }
    if (g.pUpload) {
        SDL_ReleaseGPUTransferBuffer(g.pDevice, g.pUpload);
    }
    SDL_GPUTransferBufferCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tInfo.size = nSize;
    g.pUpload = SDL_CreateGPUTransferBuffer(g.pDevice, &tInfo);
    g.nUploadSize = g.pUpload ? nSize : 0;
    return g.pUpload != nullptr;
}

void Upload(SDL_GPUCopyPass * pCopy, Uint32 nOffset, const Texture & t, Uint32 nWidth, Uint32 nHeight) {
    SDL_GPUTextureTransferInfo tSource;
    SDL_zero(tSource);
    tSource.transfer_buffer = g.pUpload;
    tSource.offset = nOffset;
    tSource.pixels_per_row = nWidth;
    tSource.rows_per_layer = nHeight;
    SDL_GPUTextureRegion tDest;
    SDL_zero(tDest);
    tDest.texture = t.pTexture;
    tDest.w = nWidth;
    tDest.h = nHeight;
    tDest.d = 1;
    SDL_UploadToGPUTexture(pCopy, &tSource, &tDest, true);
}

// The buttons to draw over the picture, drawn again into their picture when one changed.
// Returns whether there are any.
bool UpdateOverlay(SDL_GPUCopyPass * pCopy, Uint32 nWidth, Uint32 nHeight, Uint32 * pnUploadOffset) {
    Overlay & o = g.tOverlay;
    Win32PosixTouchButton aButtons[kMaxButtons];
    int nButtons = Win32Posix_TouchOverlayButtons(aButtons, kMaxButtons);
    if (nButtons <= 0) {
        o.nButtons = 0;
        return false;
    }
    float fOpacity = Win32Posix_TouchOverlayOpacity();
    if (o.tTexture.pTexture && o.tTexture.nWidth == nWidth && o.tTexture.nHeight == nHeight && o.nButtons == nButtons &&
        o.fOpacity == fOpacity && memcmp(o.aButtons, aButtons, sizeof(aButtons[0]) * (size_t)nButtons) == 0) {
        return true;
    }
    int nPointsWide = 0, nPointsHigh = 0;
    SDL_GetWindowSize(g.pWindow, &nPointsWide, &nPointsHigh);
    if (nPointsWide <= 0 || !EnsureTexture(o.tTexture, nWidth, nHeight, kColorFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        return false;
    }
    SDL_Surface * pSurface = SDL_CreateSurface((int)nWidth, (int)nHeight, SDL_PIXELFORMAT_ARGB8888);
    SDL_Renderer * pRenderer = pSurface ? SDL_CreateSoftwareRenderer(pSurface) : nullptr;
    bool bDrawn = false;
    Uint32 nBytes = nWidth * nHeight * 4;
    if (pRenderer && EnsureUpload(*pnUploadOffset + nBytes)) {
        SDL_SetRenderDrawColor(pRenderer, 0, 0, 0, 0);
        SDL_RenderClear(pRenderer);
        UniDrawTouchOverlay(pRenderer, aButtons, nButtons, (float)nWidth / (float)nPointsWide);
        SDL_FlushRenderer(pRenderer);
        Uint8 * pMapped = (Uint8 *)SDL_MapGPUTransferBuffer(g.pDevice, g.pUpload, false);
        if (pMapped) {
            for (Uint32 y = 0; y < nHeight; y++) {
                memcpy(pMapped + *pnUploadOffset + y * nWidth * 4, (const Uint8 *)pSurface->pixels + y * pSurface->pitch,
                       nWidth * 4);
            }
            SDL_UnmapGPUTransferBuffer(g.pDevice, g.pUpload);
            Upload(pCopy, *pnUploadOffset, o.tTexture, nWidth, nHeight);
            *pnUploadOffset += nBytes;
            bDrawn = true;
        }
    }
    if (pRenderer) {
        SDL_DestroyRenderer(pRenderer);
    }
    SDL_DestroySurface(pSurface);
    if (bDrawn) {
        o.nButtons = nButtons;
        o.fOpacity = fOpacity;
        memcpy(o.aButtons, aButtons, sizeof(aButtons[0]) * (size_t)nButtons);
    }
    return bDrawn;
}

void Blit(SDL_GPUCommandBuffer * pCommands, const Texture & tFrom, SDL_GPUTexture * pTo, const SDL_Rect & rcTo,
          SDL_GPUFilter nFilter) {
    SDL_GPUBlitInfo tBlit;
    SDL_zero(tBlit);
    tBlit.source.texture = tFrom.pTexture;
    tBlit.source.w = tFrom.nWidth;
    tBlit.source.h = tFrom.nHeight;
    tBlit.destination.texture = pTo;
    tBlit.destination.x = (Uint32)rcTo.x;
    tBlit.destination.y = (Uint32)rcTo.y;
    tBlit.destination.w = (Uint32)rcTo.w;
    tBlit.destination.h = (Uint32)rcTo.h;
    tBlit.load_op = SDL_GPU_LOADOP_LOAD;
    tBlit.filter = nFilter;
    SDL_BlitGPUTexture(pCommands, &tBlit);
}

void Fail(const char * szWhat) {
    if (!g.bLoggedFailure) {
        LogPrintf("D2Gpu: %s: %s", szWhat, SDL_GetError());
        g.bLoggedFailure = true;
    }
}

}  // namespace

SDL_WindowFlags GpuPresentWindowFlags() {
#if defined(__APPLE__)
    return SDL_WINDOW_METAL;
#else
    return SDL_WINDOW_VULKAN;
#endif
}

bool GpuPresentCreate(SDL_Window * pWindow, bool bVSync) {
    GpuPresentDestroy();
    g.pDevice = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV | SDL_GPU_SHADERFORMAT_MSL, false, nullptr);
    if (!g.pDevice) {
        LogPrintf("D2Gpu: no GPU device: %s", SDL_GetError());
        return false;
    }
    if (!SDL_ClaimWindowForGPUDevice(g.pDevice, pWindow)) {
        LogPrintf("D2Gpu: the window has no swapchain: %s", SDL_GetError());
        SDL_DestroyGPUDevice(g.pDevice);
        g.pDevice = nullptr;
        return false;
    }
    g.pWindow = pWindow;
    if (!MakePipelines()) {
        LogPrintf("D2Gpu: no pipelines: %s", SDL_GetError());
        GpuPresentDestroy();
        return false;
    }
    GpuPresentSetVSync(bVSync);
    LogPrintf("D2Gpu: presenting on %s.", SDL_GetGPUDeviceDriver(g.pDevice));
    Win32PosixPost tPost;
    if (Win32Posix_Post(&tPost)) {
        GpuPresentSetPost(&tPost);
        LogPrintf("D2Gpu: post-processing: sharpen %.2f, scanlines %.2f, mask %.2f, vignette %.2f, brightness %.2f, "
                  "contrast %.2f, saturation %.2f, gamma %.2f.",
                  tPost.fSharpen, tPost.fScanlines, tPost.fMask, tPost.fVignette, tPost.fBrightness, tPost.fContrast,
                  tPost.fSaturation, tPost.fGamma);
    }
    if (g.pFramePipeline && !GpuCompositeCreate(g.pDevice)) {
        LogPrintf("D2Gpu: no compositor; the software renderer draws.");
    } else if (g.pFramePipeline) {
        GpuTextCreate(g.pDevice, kColorFormat);  // HD text; without it D2's own fonts draw
        GpuHdCreate(g.pDevice, kColorFormat);    // HD pictures; without it D2's own frames draw
    }
    return true;
}

void GpuPresentDestroy() {
    if (!g.pDevice) {
        return;
    }
    SDL_WaitForGPUIdle(g.pDevice);
    GpuTextDestroy();
    GpuHdDestroy();
    GpuCompositeDestroy();
    for (Texture * p : {&g.tIndex, &g.tDirect, &g.tPalette, &g.tPicture, &g.tComposite, &g.tPost, &g.tOverlay.tTexture}) {
        DropTexture(*p);
    }
    if (g.pUpload) {
        SDL_ReleaseGPUTransferBuffer(g.pDevice, g.pUpload);
    }
    if (g.pIndexPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(g.pDevice, g.pIndexPipeline);
    }
    if (g.pOverlayPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(g.pDevice, g.pOverlayPipeline);
    }
    if (g.pPostPipeline) {
        SDL_ReleaseGPUGraphicsPipeline(g.pDevice, g.pPostPipeline);
    }
    if (g.pFramePipeline) {
        SDL_ReleaseGPUGraphicsPipeline(g.pDevice, g.pFramePipeline);
    }
    if (g.pNearest) {
        SDL_ReleaseGPUSampler(g.pDevice, g.pNearest);
    }
    if (g.pLinear) {
        SDL_ReleaseGPUSampler(g.pDevice, g.pLinear);
    }
    if (g.pWindow) {
        SDL_ReleaseWindowFromGPUDevice(g.pDevice, g.pWindow);
    }
    SDL_DestroyGPUDevice(g.pDevice);
    g = State();
}

bool GpuPresentActive() {
    return g.pDevice != nullptr;
}

const char * GpuPresentDriver() {
    return g.pDevice ? SDL_GetGPUDeviceDriver(g.pDevice) : nullptr;
}

void GpuPresentSetVSync(bool bVSync) {
    if (!g.pDevice) {
        return;
    }
    SDL_GPUPresentMode nMode = SDL_GPU_PRESENTMODE_VSYNC;
    if (!bVSync) {
        nMode = SDL_WindowSupportsGPUPresentMode(g.pDevice, g.pWindow, SDL_GPU_PRESENTMODE_MAILBOX)     ? SDL_GPU_PRESENTMODE_MAILBOX
                : SDL_WindowSupportsGPUPresentMode(g.pDevice, g.pWindow, SDL_GPU_PRESENTMODE_IMMEDIATE) ? SDL_GPU_PRESENTMODE_IMMEDIATE
                                                                                                         : SDL_GPU_PRESENTMODE_VSYNC;
    }
    SDL_SetGPUSwapchainParameters(g.pDevice, g.pWindow, SDL_GPU_SWAPCHAINCOMPOSITION_SDR, nMode);
}

bool GpuPresentFrame(const GpuFrame & f) {
    SDL_GPUBuffer * pComposited = nullptr;
    if (f.bComposited) {
        int nFrameW = 0, nFrameH = 0;
        pComposited = GpuCompositeFrameBuffer(&nFrameW, &nFrameH);
        if (!pComposited || nFrameW != f.nWidth || nFrameH != f.nHeight || f.nDepth != 8 || !g.pFramePipeline) {
            return false;
        }
    }
    if (!g.pDevice || (!f.pPixels && !pComposited) || f.nWidth <= 0 || f.nHeight <= 0 || (f.nDepth != 8 && f.nDepth != 32)) {
        return false;
    }
    const Uint32 nWidth = (Uint32)f.nWidth, nHeight = (Uint32)f.nHeight;
    const bool bIndexed = f.nDepth == 8;

    // The scaling, as sdlCore.cpp's SDL_Renderer path does it.
    int nMultiple = 1;
    SDL_GPUFilter nFilter = SDL_GPU_FILTER_NEAREST;
    if (f.bViewport) {
        bool bWhole = f.rcViewport.w == f.nWidth * f.nMultiple && f.rcViewport.h == f.nHeight * f.nMultiple;
        if (f.nScaleMode == kWin32PosixScaleSharp && !bWhole && f.nMultiple > 1 && bIndexed) {
            nMultiple = f.nMultiple;  // whole blocks first, then one linear pass
            nFilter = SDL_GPU_FILTER_LINEAR;
        } else {
            bool bNearest = f.nScaleMode == kWin32PosixScaleInteger || (f.nScaleMode == kWin32PosixScaleSharp && bWhole);
            nFilter = bNearest ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
        }
    }

    SDL_GPUCommandBuffer * pCommands = SDL_AcquireGPUCommandBuffer(g.pDevice);
    if (!pCommands) {
        Fail("no command buffer");
        return false;
    }
    SDL_GPUTexture * pSwapchain = nullptr;
    Uint32 nDrawableW = 0, nDrawableH = 0;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(pCommands, g.pWindow, &pSwapchain, &nDrawableW, &nDrawableH)) {
        Fail("no swapchain texture");
        SDL_CancelGPUCommandBuffer(pCommands);
        return false;
    }
    if (!pSwapchain || nDrawableW == 0 || nDrawableH == 0) {
        SDL_SubmitGPUCommandBuffer(pCommands);  // hidden or minimised: nothing to show
        return true;
    }

    const SDL_GPUTextureUsageFlags nTarget = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    bool bOk = EnsureTexture(g.tComposite, nDrawableW, nDrawableH, kColorFormat, nTarget);
    const bool bPost = g.bPostOn && g.pPostPipeline && EnsureTexture(g.tPost, nDrawableW, nDrawableH, kColorFormat, nTarget);
    Texture & tShown = bPost ? g.tPost : g.tComposite;
    if (bIndexed) {
        bOk = bOk && EnsureTexture(g.tIndex, nWidth, nHeight, SDL_GPU_TEXTUREFORMAT_R8_UNORM, SDL_GPU_TEXTUREUSAGE_SAMPLER) &&
              EnsureTexture(g.tPalette, 256, 1, kColorFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER) &&
              EnsureTexture(g.tPicture, nWidth * (Uint32)nMultiple, nHeight * (Uint32)nMultiple, kColorFormat, nTarget);
    } else {
        bOk = bOk && EnsureTexture(g.tDirect, nWidth, nHeight, kColorFormat, SDL_GPU_TEXTUREUSAGE_SAMPLER);
    }
    Uint32 nPixelBytes = pComposited ? 0u : nWidth * nHeight * (bIndexed ? 1u : 4u);
    Uint32 nUploadSize = nPixelBytes + (bIndexed ? 256u * 4u : 0u);
    bOk = bOk && EnsureUpload(nUploadSize);
    Uint8 * pMapped = bOk ? (Uint8 *)SDL_MapGPUTransferBuffer(g.pDevice, g.pUpload, true) : nullptr;
    if (!pMapped) {
        Fail("no textures or transfer buffer");
        SDL_SubmitGPUCommandBuffer(pCommands);
        return false;
    }

    // 1. Up: the pixels, and the palette after them.
    Uint32 nRowBytes = nWidth * (bIndexed ? 1u : 4u);
    for (Uint32 y = 0; y < nHeight && !pComposited; y++) {
        memcpy(pMapped + y * nRowBytes, (const Uint8 *)f.pPixels + (size_t)y * (size_t)f.nPitch, nRowBytes);
    }
    if (bIndexed) {
        memcpy(pMapped + nPixelBytes, f.pPalette, 256 * 4);
    }
    SDL_UnmapGPUTransferBuffer(g.pDevice, g.pUpload);
    SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCommands);
    if (bIndexed) {
        if (!pComposited) {
            Upload(pCopy, 0, g.tIndex, nWidth, nHeight);
        }
        Upload(pCopy, nPixelBytes, g.tPalette, 256, 1);
    } else {
        Upload(pCopy, 0, g.tDirect, nWidth, nHeight);
    }
    // HD text over a composited frame (gpuText.h): new glyphs into its atlas, the frame's quads.
    SDL_Rect rcView = f.bViewport ? f.rcViewport : SDL_Rect{0, 0, (int)nDrawableW, (int)nDrawableH};
    const bool bText = pComposited && GpuTextPrepare(pCopy, rcView, f.nWidth, f.nHeight, nDrawableW, nDrawableH);
    const bool bHd = pComposited && GpuHdPrepare(pCopy, rcView, f.nWidth, f.nHeight, nDrawableW, nDrawableH);
    // The buttons' picture, when it is drawn again, after the frame in the same buffer (cycled:
    // the frame's bytes above were already handed to the copy pass).
    Uint32 nOverlayOffset = 0;
    bool bOverlay = false;
    if (g.pUpload) {
        nOverlayOffset = nUploadSize;
        bOverlay = UpdateOverlay(pCopy, nDrawableW, nDrawableH, &nOverlayOffset);
    }
    SDL_EndGPUCopyPass(pCopy);

    // 2. The indices through the palette.
    if (bIndexed) {
        SDL_GPUColorTargetInfo tTarget;
        SDL_zero(tTarget);
        tTarget.texture = g.tPicture.pTexture;
        tTarget.load_op = SDL_GPU_LOADOP_DONT_CARE;
        tTarget.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass * pPass = SDL_BeginGPURenderPass(pCommands, &tTarget, 1, nullptr);
        if (pComposited) {
            SDL_BindGPUGraphicsPipeline(pPass, g.pFramePipeline);
            SDL_GPUTextureSamplerBinding tPalette = {g.tPalette.pTexture, g.pNearest};
            SDL_BindGPUFragmentSamplers(pPass, 0, &tPalette, 1);
            SDL_BindGPUFragmentStorageBuffers(pPass, 0, &pComposited, 1);
        } else {
            SDL_BindGPUGraphicsPipeline(pPass, g.pIndexPipeline);
            SDL_GPUTextureSamplerBinding aBindings[2] = {{g.tIndex.pTexture, g.pNearest}, {g.tPalette.pTexture, g.pNearest}};
            SDL_BindGPUFragmentSamplers(pPass, 0, aBindings, 2);
        }
        float afParams[4] = {(float)nMultiple, (float)nWidth, 0, 0};
        SDL_PushGPUFragmentUniformData(pCommands, 0, afParams, sizeof(afParams));
        SDL_DrawGPUPrimitives(pPass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pPass);
    }

    // 3. The composite: black, the picture in the viewport, the buttons over it.
    {
        SDL_GPUColorTargetInfo tTarget;
        SDL_zero(tTarget);
        tTarget.texture = g.tComposite.pTexture;
        tTarget.clear_color = {0.0f, 0.0f, 0.0f, 1.0f};
        tTarget.load_op = SDL_GPU_LOADOP_CLEAR;
        tTarget.store_op = SDL_GPU_STOREOP_STORE;
        SDL_EndGPURenderPass(SDL_BeginGPURenderPass(pCommands, &tTarget, 1, nullptr));
    }
    Blit(pCommands, bIndexed ? g.tPicture : g.tDirect, g.tComposite.pTexture, rcView, nFilter);
    if (bHd) {
        GpuHdRender(pCommands, g.tComposite.pTexture);  // under the text: text is drawn over pictures
    }
    if (bText) {
        GpuTextRender(pCommands, g.tComposite.pTexture, g.tPalette.pTexture);
    }
    // The effects, into their own texture (a pass cannot read its target); the buttons go over them.
    if (bPost) {
        SDL_GPUColorTargetInfo tTarget;
        SDL_zero(tTarget);
        tTarget.texture = g.tPost.pTexture;
        tTarget.load_op = SDL_GPU_LOADOP_DONT_CARE;
        tTarget.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass * pPass = SDL_BeginGPURenderPass(pCommands, &tTarget, 1, nullptr);
        SDL_BindGPUGraphicsPipeline(pPass, g.pPostPipeline);
        SDL_GPUTextureSamplerBinding tBinding = {g.tComposite.pTexture, g.pNearest};
        SDL_BindGPUFragmentSamplers(pPass, 0, &tBinding, 1);
        const Win32PosixPost & p = g.tPost_;
        float afParams[16] = {(float)rcView.x, (float)rcView.y, (float)rcView.w, (float)rcView.h,
                              (float)nWidth, (float)nHeight, (float)nDrawableW, (float)nDrawableH,
                              p.fSharpen, p.fScanlines, p.fMask, p.fVignette,
                              p.fBrightness, p.fContrast, p.fSaturation, p.fGamma};
        SDL_PushGPUFragmentUniformData(pCommands, 0, afParams, sizeof(afParams));
        SDL_DrawGPUPrimitives(pPass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pPass);
    }
    if (bOverlay) {
        SDL_GPUColorTargetInfo tTarget;
        SDL_zero(tTarget);
        tTarget.texture = tShown.pTexture;
        tTarget.load_op = SDL_GPU_LOADOP_LOAD;
        tTarget.store_op = SDL_GPU_STOREOP_STORE;
        SDL_GPURenderPass * pPass = SDL_BeginGPURenderPass(pCommands, &tTarget, 1, nullptr);
        SDL_BindGPUGraphicsPipeline(pPass, g.pOverlayPipeline);
        SDL_GPUTextureSamplerBinding tBinding = {g.tOverlay.tTexture.pTexture, g.pNearest};
        SDL_BindGPUFragmentSamplers(pPass, 0, &tBinding, 1);
        SDL_DrawGPUPrimitives(pPass, 3, 1, 0, 0);
        SDL_EndGPURenderPass(pPass);
    }

    // 4. On screen.
    Blit(pCommands, tShown, pSwapchain, SDL_Rect{0, 0, (int)nDrawableW, (int)nDrawableH}, SDL_GPU_FILTER_NEAREST);
    g.pShown = &tShown;
    if (!SDL_SubmitGPUCommandBuffer(pCommands)) {
        Fail("submit");
        return false;
    }
    g.bPresented = true;
    return true;
}

void GpuPresentSetPost(const Win32PosixPost * pPost) {
    if (pPost) {
        g.tPost_ = *pPost;
    }
    g.bPostOn = pPost != nullptr;
}

SDL_Surface * GpuReadPresented() {
    if (!g.pDevice || !g.bPresented || !g.pShown || !g.pShown->pTexture) {
        return nullptr;
    }
    const Texture & tShown = *g.pShown;
    const Uint32 nWidth = tShown.nWidth, nHeight = tShown.nHeight;
    SDL_GPUTransferBufferCreateInfo tInfo;
    SDL_zero(tInfo);
    tInfo.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    tInfo.size = nWidth * nHeight * 4;
    SDL_GPUTransferBuffer * pDownload = SDL_CreateGPUTransferBuffer(g.pDevice, &tInfo);
    if (!pDownload) {
        return nullptr;
    }
    SDL_GPUCommandBuffer * pCommands = SDL_AcquireGPUCommandBuffer(g.pDevice);
    SDL_GPUCopyPass * pCopy = SDL_BeginGPUCopyPass(pCommands);
    SDL_GPUTextureRegion tSource;
    SDL_zero(tSource);
    tSource.texture = tShown.pTexture;
    tSource.w = nWidth;
    tSource.h = nHeight;
    tSource.d = 1;
    SDL_GPUTextureTransferInfo tDest;
    SDL_zero(tDest);
    tDest.transfer_buffer = pDownload;
    tDest.pixels_per_row = nWidth;
    tDest.rows_per_layer = nHeight;
    SDL_DownloadFromGPUTexture(pCopy, &tSource, &tDest);
    SDL_EndGPUCopyPass(pCopy);
    SDL_GPUFence * pFence = SDL_SubmitGPUCommandBufferAndAcquireFence(pCommands);
    SDL_Surface * pSurface = nullptr;
    if (pFence && SDL_WaitForGPUFences(g.pDevice, true, &pFence, 1)) {
        const Uint8 * pMapped = (const Uint8 *)SDL_MapGPUTransferBuffer(g.pDevice, pDownload, false);
        pSurface = pMapped ? SDL_CreateSurface((int)nWidth, (int)nHeight, SDL_PIXELFORMAT_ARGB8888) : nullptr;
        if (pSurface) {
            for (Uint32 y = 0; y < nHeight; y++) {
                memcpy((Uint8 *)pSurface->pixels + y * pSurface->pitch, pMapped + y * nWidth * 4, nWidth * 4);
            }
        }
        if (pMapped) {
            SDL_UnmapGPUTransferBuffer(g.pDevice, pDownload);
        }
    }
    if (pFence) {
        SDL_ReleaseGPUFence(g.pDevice, pFence);
    }
    SDL_ReleaseGPUTransferBuffer(g.pDevice, pDownload);
    return pSurface;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
