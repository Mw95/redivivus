// sdlCore.cpp - D2Uni's SDL3 back end, the Win32Posix build's (D2_BACKEND_POSIX) only one: the
// game draws into the shared 8-bit back buffer as it does under DrawSprocket and QuickDraw, and
// SdlBlit converts it through the palette into an ARGB8888 streaming texture, which the SDL
// renderer scales into the window's client area (Win32Posix_GetViewport: aspect kept, centred,
// in the drawable's pixels) with vsync as the settings ask. Windowed and full screen are the
// same path: Win32Posix sizes the window, the viewport follows it. The scaling is Win32Posix's
// setting (Win32Posix_GetScaleMode): sharp draws the frame nearest-neighbour into a target
// texture of the largest whole multiple that fits and that one linear into the viewport;
// integer draws it nearest-neighbour into the viewport, which is then that multiple; smooth
// draws it linear into the viewport.
//
// Ours, not reconstructed: no Mac build has an SDL back end. It keeps the QuickDraw back end's
// (qdCore.cpp) shape - the surface teardown, the 640x480 and 800x600 buffers, the cutscene
// surface at 32 bits, the palette compare - so the shared slots see the same state.
//
// Byte order. The 8-bit buffer is one byte per pixel and the palette entries are bytes, so
// neither has an order. The converted frame is written as 32-bit ARGB words (alpha in the top
// byte), which is what SDL_PIXELFORMAT_ARGB8888 means on either byte order: no pixel is ever
// written byte by byte. The one byte-addressed surface is the Bink cutscene's (BINKSURFACE32:
// B, G, R, A bytes), which reads as those same words only on a little-endian host; that is
// asserted below.
//
// Win32Posix build only.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Source/D2Gpu/Src/gpuPresent.h"
#include "Source/D2Uni/Src/uniInternal.h"

static_assert(SDL_BYTEORDER == SDL_LIL_ENDIAN,
              "the Bink cutscene surface (B, G, R, A bytes) is read as ARGB8888 words");

// The Win32 messages the cutscene's quit test takes off the queue (winuser.h).
enum : UINT {
    kSdlWmQuit = 0x0012,
    kSdlWmKeyFirst = 0x0100,  // WM_KEYDOWN
    kSdlWmKeyLast = 0x0109,   // WM_UNICHAR
    kSdlWmKeyDown = 0x0100,
    kSdlWmSysKeyDown = 0x0104,
    kSdlWmMouseFirst = 0x0200, // WM_MOUSEMOVE
    kSdlWmMouseLast = 0x020E,  // WM_MOUSEHWHEEL
    kSdlWmLButtonDown = 0x0201,
    kSdlWmRButtonDown = 0x0204,
    kSdlWmMButtonDown = 0x0207,
};

// The back buffer's size by resolution: 0 = 640x480 and 1 = 800x600, as QuickDraw's, and 3 =
// widescreen (Win32Posix_WideWidth x 600; D2gfx's own size for it, as uniCore.cpp passes it
// through; 1.14d's unused 1344x700 while widescreen is off). False for any other.
static bool sSdlScreenSize(int nResolution, int * pnWidth, int * pnHeight) {
    switch (nResolution) {
    case 0:
        *pnWidth = 640, *pnHeight = 480;
        return true;
    case 1:
        *pnWidth = 800, *pnHeight = 600;
        return true;
    case 3:
        *pnWidth = Win32Posix_WideWidth(Win32Posix_WideHeight());
        *pnHeight = Win32Posix_WideHeight();
        if (!*pnWidth) {
            *pnWidth = 0x540, *pnHeight = 700;
        }
        return true;
    default:
        return false;
    }
}

static HWND ghSdlWindow;               // the game window the surface was made for
static SDL_Renderer * gpSdlRenderer;
static SDL_Texture * gpSdlTexture;
static SDL_Texture * gpSdlPrescaled;   // sharp: the frame at a whole multiple, a render target
static uint32_t * gpSdlFrame;          // the converted frame, gnUniScreenWidth ARGB words a row
static uint32_t gaSdlPalette[256];     // the colour table as ARGB words
static BOOL gbSdlInCutscene;
static bool gbSdlGpu;                  // D2Gpu presents (gpuPresent.h); else the SDL renderer

const uint32_t * UniSdlPalette() {
    return gaSdlPalette;
}

// ---- the log and the halt (the Mac platform's LogPrintf and MacFatal) ----

void LogPrintf(const char * szFormat, ...) {
    char szLine[1024];
    va_list va;
    va_start(va, szFormat);
    vsnprintf(szLine, sizeof(szLine), szFormat, va);
    va_end(va);
    fprintf(stderr, "D2Uni: %s\n", szLine);
}

void MacFatal(const char * szMessage) {
    fprintf(stderr, "D2Uni: fatal: %s\n", szMessage);
    abort();
}

// ---- the palette ----

// Rebuilds the ARGB words from the shared colour table (16-bit components, the top byte the
// colour). Gamma is not applied: the Windows windowed renderer (D2Gdi) applies none either, and
// SdlCheckGamma says so.
static void sSdlRebuildPalette() {
    if (!ghUniColorTable) {
        return;
    }
    const ColorSpec * pTable = (*ghUniColorTable)->ctTable;
    for (int i = 0; i < 256; i++) {
        gaSdlPalette[i] = 0xFF000000u | (uint32_t)(pTable[i].rgb.red >> 8) << 16 |
                          (uint32_t)(pTable[i].rgb.green >> 8) << 8 | (uint32_t)(pTable[i].rgb.blue >> 8);
    }
}

// ---- the surface ----

// Drops the back buffer, the frame and the texture and every size, and tells D2gfx there is no
// buffer (QuickDraw's QDDeactivateSurface). The renderer stays with the window.
static void sSdlDeactivateSurface() {
    if (gpSdlPrescaled) {
        SDL_DestroyTexture(gpSdlPrescaled);
        gpSdlPrescaled = nullptr;
    }
    if (gpSdlTexture) {
        SDL_DestroyTexture(gpSdlTexture);
        gpSdlTexture = nullptr;
    }
    free(gpUniBackBuffer);
    gpUniBackBuffer = nullptr;
    free(gpSdlFrame);
    gpSdlFrame = nullptr;
    gnUniBackBufferDepth = 0;
    gnUniScreenHeight = 0;
    gnUniScreenWidth = 0;
    gnUniBackBufferHeight = 0;
    gnUniBackBufferWidth = 0;
    UniEngineReset();
    gpUniHelpers->nfpFillYBufferTable(nullptr, 0, 0, 0);
}

static void sSdlDestroyRenderer() {
    if (gbSdlGpu) {
        GpuPresentDestroy();
        gbSdlGpu = false;
    }
    if (gpSdlRenderer) {
        SDL_DestroyRenderer(gpSdlRenderer);
        gpSdlRenderer = nullptr;
    }
}

// D2Gpu presents unless D2_RENDERER=sdl asks for the SDL renderer (or there is no GPU device).
static bool sSdlWantGpu() {
    const char * szRenderer = getenv("D2_RENDERER");
    return !(szRenderer && strcmp(szRenderer, "sdl") == 0);
}

// Builds the back buffer (8 bits, or 32 for a cutscene) at the resolution, the texture it is
// converted into, and the renderer on the game window when there is none yet.
static BOOL sSdlCreateSurface(int nResolution, int nDepth) {
    int nWidth, nHeight;
    if (!sSdlScreenSize(nResolution, &nWidth, &nHeight)) {
        LogPrintf("SDLCreateSurface: *** No %d resolution.", nResolution);
        return 0;
    }

    UniEngineSetResolution();
    UniSpriteSetResolution(nResolution != 0);
    UniSpriteSetClipRight(nWidth);  // the sprites' right edge is the frame's, at any width
    gnUniScreenWidth = nWidth;
    gnUniScreenHeight = nHeight;

    SDL_Window * pWindow = Win32Posix_GetSdlWindow(ghSdlWindow);
    if (!pWindow) {
        LogPrintf("SDLCreateSurface: *** The window has no SDL window.");
        sSdlDeactivateSurface();
        return 0;
    }
    bool bVSync = gpUniSettings && gpUniSettings->bVSync;
    if (!gbSdlGpu && !gpSdlRenderer && sSdlWantGpu()) {
        gbSdlGpu = GpuPresentCreate(pWindow, bVSync);
        if (!gbSdlGpu) {
            LogPrintf("SDLCreateSurface: no GPU presenter, the SDL renderer draws.");
        }
    }
    if (gbSdlGpu) {
        GpuPresentSetVSync(bVSync);
    } else {
        if (!gpSdlRenderer) {
            gpSdlRenderer = SDL_CreateRenderer(pWindow, nullptr);
            if (!gpSdlRenderer) {
                LogPrintf("SDLCreateSurface: *** SDL_CreateRenderer failed: %s", SDL_GetError());
                sSdlDeactivateSurface();
                return 0;
            }
            LogPrintf("SDLCreateSurface: Renderer \"%s\".", SDL_GetRendererName(gpSdlRenderer));
        }
        SDL_SetRenderVSync(gpSdlRenderer, bVSync ? 1 : 0);

        gpSdlTexture = SDL_CreateTexture(gpSdlRenderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING,
                                         gnUniScreenWidth, gnUniScreenHeight);
        if (!gpSdlTexture) {
            LogPrintf("SDLCreateSurface: *** SDL_CreateTexture failed: %s", SDL_GetError());
            sSdlDeactivateSurface();
            return 0;
        }
        SDL_SetTextureScaleMode(gpSdlTexture, SDL_SCALEMODE_NEAREST);
    }

    size_t nPixels = (size_t)gnUniScreenWidth * (size_t)gnUniScreenHeight;
    gpUniBackBuffer = (BYTE *)calloc(nPixels, (size_t)nDepth / 8);
    gpSdlFrame = (uint32_t *)calloc(nPixels, sizeof(uint32_t));
    if (!gpUniBackBuffer || !gpSdlFrame) {
        LogPrintf("SDLCreateSurface: *** Out of memory for a %dx%dx%d surface.", gnUniScreenWidth, gnUniScreenHeight,
                  nDepth);
        sSdlDeactivateSurface();
        return 0;
    }

    // gnUniBackBufferWidth is the row in pixels, as QuickDraw's (rowBytes * 8 / depth).
    gnUniBackBufferWidth = gnUniScreenWidth;
    gnUniBackBufferHeight = gnUniScreenHeight;
    gnUniBackBufferDepth = nDepth;
    if (nDepth == 8) {
        UniClearScreen(0);
    }
    sSdlRebuildPalette();
    return 1;
}

// Converts the back buffer into gpSdlFrame: through the palette at 8 bits, copied at 32 (the
// Bink surface, ARGB words already).
static void sSdlConvertFrame() {
    int nWidth = gnUniScreenWidth;
    int nHeight = gnUniScreenHeight;
    if (gnUniBackBufferDepth == 8) {
        for (int nRow = 0; nRow < nHeight; nRow++) {
            const BYTE * pSrc = gpUniBackBuffer + (size_t)nRow * (size_t)gnUniBackBufferWidth;
            uint32_t * pDst = gpSdlFrame + (size_t)nRow * (size_t)nWidth;
            for (int nCol = 0; nCol < nWidth; nCol++) {
                pDst[nCol] = gaSdlPalette[pSrc[nCol]];
            }
        }
    } else if (gnUniBackBufferDepth == 32) {
        memcpy(gpSdlFrame, gpUniBackBuffer, (size_t)nWidth * (size_t)nHeight * sizeof(uint32_t));
    }
}

// The sharp mode's target: the frame at nMultiple times its size, made again when that
// changes. NULL when the renderer has no target textures.
static SDL_Texture * sSdlPrescaled(int nMultiple) {
    int nWidth = gnUniScreenWidth * nMultiple;
    int nHeight = gnUniScreenHeight * nMultiple;
    if (gpSdlPrescaled && (gpSdlPrescaled->w != nWidth || gpSdlPrescaled->h != nHeight)) {
        SDL_DestroyTexture(gpSdlPrescaled);
        gpSdlPrescaled = nullptr;
    }
    if (!gpSdlPrescaled) {
        gpSdlPrescaled = SDL_CreateTexture(gpSdlRenderer, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, nWidth,
                                           nHeight);
        if (!gpSdlPrescaled) {
            LogPrintf("SDLPresent: no %dx%d prescale target, drawing linear: %s", nWidth, nHeight, SDL_GetError());
            return nullptr;
        }
        SDL_SetTextureScaleMode(gpSdlPrescaled, SDL_SCALEMODE_LINEAR);
    }
    return gpSdlPrescaled;
}

// Draws the frame's texture into tDest (drawable pixels) as the scaling setting asks.
static void sSdlRenderScaled(const SDL_FRect & tDest) {
    int nMode = Win32Posix_GetScaleMode();
    int nMultiple = Win32Posix_ScaleMultiple(gnUniScreenWidth, gnUniScreenHeight, (int)tDest.w, (int)tDest.h);
    bool bWhole = tDest.w == (float)(gnUniScreenWidth * nMultiple) && tDest.h == (float)(gnUniScreenHeight * nMultiple);
    SDL_Texture * pPrescaled = nullptr;
    if (nMode == kWin32PosixScaleSharp && !bWhole && nMultiple > 1) {
        pPrescaled = sSdlPrescaled(nMultiple);
    }
    if (pPrescaled && SDL_SetRenderTarget(gpSdlRenderer, pPrescaled)) {
        // Sharp: whole blocks first, then the one linear pass to the viewport.
        SDL_SetTextureScaleMode(gpSdlTexture, SDL_SCALEMODE_NEAREST);
        SDL_RenderTexture(gpSdlRenderer, gpSdlTexture, nullptr, nullptr);
        SDL_SetRenderTarget(gpSdlRenderer, nullptr);
        SDL_RenderTexture(gpSdlRenderer, pPrescaled, nullptr, &tDest);
        return;
    }
    // Integer, or a viewport that is a whole multiple: nearest. Smooth, or sharp with no
    // multiple above 1 (or no target): linear.
    bool bNearest = nMode == kWin32PosixScaleInteger || (nMode == kWin32PosixScaleSharp && bWhole);
    SDL_SetTextureScaleMode(gpSdlTexture, bNearest ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
    SDL_RenderTexture(gpSdlRenderer, gpSdlTexture, nullptr, &tDest);
}

// A "wshot" step of the run's script: the whole drawable as drawn, before the present.
static void sSdlTakeWindowShot() {
    char szShot[1024];
    if (!Win32Posix_TakeWindowShotRequest(szShot, sizeof(szShot))) {
        return;
    }
    SDL_Surface * pShot = SDL_RenderReadPixels(gpSdlRenderer, nullptr);
    if (!pShot || !SDL_SaveBMP(pShot, szShot)) {
        LogPrintf("SDLPresent: screenshot %s failed: %s", szShot, SDL_GetError());
    }
    SDL_DestroySurface(pShot);
}

// Touch mode's on-screen buttons (Win32PosixUser.h, UserOverlay.cpp): a translucent box and its
// label each, drawn with pRenderer at fScale pixels a point (the layer lays them out in the
// window's points). The SDL renderer path draws them over the picture; D2Gpu draws them with a
// software renderer into a picture of their own (uniInternal.h).
void UniDrawTouchOverlay(SDL_Renderer * pRenderer, const Win32PosixTouchButton * pButtons, int nButtons, float fScale) {
    float fOpacity = Win32Posix_TouchOverlayOpacity();
    Uint8 nFill = (Uint8)(fOpacity * 160.0f), nFillOn = (Uint8)(fOpacity * 255.0f);
    Uint8 nLine = (Uint8)(fOpacity * 255.0f);
    SDL_BlendMode nOldBlend = SDL_BLENDMODE_NONE;
    SDL_GetRenderDrawBlendMode(pRenderer, &nOldBlend);
    SDL_SetRenderDrawBlendMode(pRenderer, SDL_BLENDMODE_BLEND);
    // The label in SDL's 8-pixel debug font, a whole multiple of it, about a third of the button.
    float fTextScale = SDL_floorf(14.0f * fScale / 8.0f);
    fTextScale = fTextScale < 1.0f ? 1.0f : fTextScale;
    for (int i = 0; i < nButtons; i++) {
        const Win32PosixTouchButton & b = pButtons[i];
        bool bOn = (b.nKind & kWin32PosixTouchOn) != 0;
        SDL_FRect tBox = {b.fX * fScale, b.fY * fScale, b.fW * fScale, b.fH * fScale};
        if (bOn) {
            SDL_SetRenderDrawColor(pRenderer, 150, 110, 40, nFillOn);  // gold: held, on or armed
        } else {
            SDL_SetRenderDrawColor(pRenderer, 20, 20, 24, nFill);
        }
        SDL_RenderFillRect(pRenderer, &tBox);
        SDL_SetRenderDrawColor(pRenderer, 200, 180, 130, nLine);
        SDL_RenderRect(pRenderer, &tBox);
        if (b.szLabel) {
            float fTextW = (float)SDL_strlen(b.szLabel) * 8.0f * fTextScale, fTextH = 8.0f * fTextScale;
            SDL_SetRenderScale(pRenderer, fTextScale, fTextScale);
            SDL_SetRenderDrawColor(pRenderer, 235, 225, 200, nLine);
            SDL_RenderDebugText(pRenderer, (tBox.x + (tBox.w - fTextW) * 0.5f) / fTextScale,
                                (tBox.y + (tBox.h - fTextH) * 0.5f) / fTextScale, b.szLabel);
            SDL_SetRenderScale(pRenderer, 1.0f, 1.0f);
        }
    }
    SDL_SetRenderDrawBlendMode(pRenderer, nOldBlend);
}

// The buttons over the SDL renderer's picture, at the window's own resolution.
static void sSdlDrawTouchOverlay() {
    Win32PosixTouchButton aButtons[32];
    int nButtons = Win32Posix_TouchOverlayButtons(aButtons, (int)SDL_arraysize(aButtons));
    SDL_Window * pWindow = SDL_GetRenderWindow(gpSdlRenderer);
    if (nButtons <= 0 || !pWindow) {
        return;
    }
    int nPointsWide = 0, nPointsHigh = 0, nPixelsWide = 0, nPixelsHigh = 0;
    SDL_GetWindowSize(pWindow, &nPointsWide, &nPointsHigh);
    SDL_GetCurrentRenderOutputSize(gpSdlRenderer, &nPixelsWide, &nPixelsHigh);
    if (nPointsWide > 0) {
        UniDrawTouchOverlay(gpSdlRenderer, aButtons, nButtons, (float)nPixelsWide / (float)nPointsWide);
    }
}

// Uploads the frame and scales it into the client area, black around it.
static BOOL sSdlPresent() {
    if (!gpUniBackBuffer || !(gbSdlGpu || (gpSdlRenderer && gpSdlTexture))) {
        return 0;
    }
    if (Win32Posix_InBackground()) {
        // An iOS app in the background may not draw: the frame is dropped, not failed.
        return 1;
    }
    char szShot[1024];
    bool bShot = Win32Posix_TakeShotRequest(szShot, sizeof(szShot));
    // Runs the frame's recorded draws on the GPU (D2_GPU_DRAW), or drops them.
    const bool bComposited = gbSdlGpu && UniGpuEndFrame();
    if (!gbSdlGpu) {
        UniGpuEndFrame();
    }
    if (bComposited && bShot) {
        UniGpuSyncBackBuffer();
    }
    if (!gbSdlGpu || bShot) {
        sSdlConvertFrame();  // D2Gpu looks the palette up itself: converted only for a shot
    }
    if (!gbSdlGpu) {
        SDL_UpdateTexture(gpSdlTexture, nullptr, gpSdlFrame, gnUniScreenWidth * (int)sizeof(uint32_t));
    }
    if (bShot) {
        // The frame the game drew, at its own size, before the window's scaling.
        SDL_Surface * pShot = SDL_CreateSurfaceFrom(gnUniScreenWidth, gnUniScreenHeight, SDL_PIXELFORMAT_ARGB8888,
                                                    gpSdlFrame, gnUniScreenWidth * (int)sizeof(uint32_t));
        if (!pShot || !SDL_SaveBMP(pShot, szShot)) {
            LogPrintf("SDLPresent: screenshot %s failed: %s", szShot, SDL_GetError());
        }
        SDL_DestroySurface(pShot);
    }

    if (gbSdlGpu) {
        GpuFrame tFrame = {};
        tFrame.pPixels = gpUniBackBuffer;
        tFrame.nWidth = gnUniScreenWidth;
        tFrame.nHeight = gnUniScreenHeight;
        tFrame.nDepth = gnUniBackBufferDepth;
        tFrame.nPitch = gnUniBackBufferWidth * (gnUniBackBufferDepth / 8);
        tFrame.pPalette = gaSdlPalette;
        tFrame.bComposited = bComposited;
        int nX, nY, nWidth, nHeight;
        if (Win32Posix_GetViewport(ghSdlWindow, &nX, &nY, &nWidth, &nHeight) && nWidth > 0 && nHeight > 0) {
            tFrame.bViewport = true;
            tFrame.rcViewport = {nX, nY, nWidth, nHeight};
            tFrame.nScaleMode = Win32Posix_GetScaleMode();
            tFrame.nMultiple = Win32Posix_ScaleMultiple(gnUniScreenWidth, gnUniScreenHeight, nWidth, nHeight);
        }
        GpuPresentFrame(tFrame);
        if (Win32Posix_TakeWindowShotRequest(szShot, sizeof(szShot))) {
            SDL_Surface * pShot = GpuReadPresented();
            if (!pShot || !SDL_SaveBMP(pShot, szShot)) {
                LogPrintf("SDLPresent: screenshot %s failed: %s", szShot, SDL_GetError());
            }
            SDL_DestroySurface(pShot);
        }
        return 1;
    }

    SDL_SetRenderDrawColor(gpSdlRenderer, 0, 0, 0, 255);
    SDL_RenderClear(gpSdlRenderer);
    int nX, nY, nWidth, nHeight;
    if (Win32Posix_GetViewport(ghSdlWindow, &nX, &nY, &nWidth, &nHeight) && nWidth > 0 && nHeight > 0) {
        SDL_FRect tDest = {(float)nX, (float)nY, (float)nWidth, (float)nHeight};
        sSdlRenderScaled(tDest);
    } else {
        SDL_SetTextureScaleMode(gpSdlTexture, SDL_SCALEMODE_NEAREST);
        SDL_RenderTexture(gpSdlRenderer, gpSdlTexture, nullptr, nullptr);
    }
    sSdlDrawTouchOverlay();
    sSdlTakeWindowShot();
    SDL_RenderPresent(gpSdlRenderer);
    return 1;
}

SDL_Surface * SdlReadPresented() {
    if (gbSdlGpu) {
        return GpuReadPresented();
    }
    SDL_Surface * pRead = gpSdlRenderer ? SDL_RenderReadPixels(gpSdlRenderer, nullptr) : nullptr;
    SDL_Surface * pOut = pRead ? SDL_ConvertSurface(pRead, SDL_PIXELFORMAT_ARGB8888) : nullptr;
    SDL_DestroySurface(pRead);
    return pOut;
}

// ---- the back-end entry points (uniCore.cpp dispatches to these) ----

BOOL SdlDetect() {
    return SDL_GetNumRenderDrivers() > 0;
}

BOOL SdlInit(D2GfxSettingsStrc * pSettings, D2GfxHelperStrc * pHelpers) {
    gpUniSettings = pSettings;
    gpUniHelpers = pHelpers;
    // The game window is made after this, by D2gfx: no GL context on it. D2Gpu needs the window
    // made for Metal or Vulkan; the SDL renderer, should D2Gpu find no device, picks its own driver
    // on any window.
    Win32Posix_SetWindowCreateFlags(sSdlWantGpu() ? GpuPresentWindowFlags() : 0);
    return 1;
}

BOOL SdlRelease() {
    if (gpUniBackBuffer || gpSdlTexture || gbSdlGpu) {
        sSdlDeactivateSurface();
    }
    sSdlDestroyRenderer();
    ghSdlWindow = nullptr;
    return 1;
}

BOOL SdlCreateSurface(HWND hWnd, int nResolution) {
    ghSdlWindow = hWnd;
    return sSdlCreateSurface(nResolution, 8);
}

// The window is about to go (D2gfx destroys it next): the renderer goes with the surface.
BOOL SdlCloseSurface() {
    LogPrintf("SDLCloseSurface: Closing SDL context.");
    sSdlDeactivateSurface();
    sSdlDestroyRenderer();
    return 1;
}

BOOL SdlChangeRes(HWND hWnd, int nResolution) {
    sSdlDeactivateSurface();
    ghSdlWindow = hWnd;
    sSdlCreateSurface(nResolution, 8);
    return 1;
}

// Rebuilds the 8-bit surface after a cutscene, or (bRelease) drops it. QuickDraw first waits for
// the frame in flight on its thread; the game draws on this one.
void SdlEndCutScene(HWND hWnd, int nResolution, BOOL bRelease) {
    if (!bRelease) {
        ghSdlWindow = hWnd;
        sSdlDeactivateSurface();
        sSdlCreateSurface(nResolution, 8);
        gbUniSurfaceReleased = 0;
        return;
    }

    gbUniCutsceneQuit = 1;
    sSdlDeactivateSurface();
    gbUniSurfaceReleased = 1;
}

// BeginCutScene: the surface rebuilt at the Bink depth.
BOOL SdlCutsceneCreateWindow() {
    if (gbUniSurfaceReleased) {
        return 0;
    }
    sSdlDeactivateSurface();
    if (!sSdlCreateSurface(0, gnUniCutsceneDepth)) {
        LogPrintf("SDLPlayCutscene: *** Couldn't build a Bink surface.");
        return 0;
    }
    return 1;
}

void SdlPlayCutscene(char * szFile, int nResolution, fnBinkFrameCallback pfnFrame) {
    gbSdlInCutscene = 1;
    if (gnUniBackBufferDepth != 32 && !gbUniSurfaceReleased) {
        sSdlDeactivateSurface();
        if (!sSdlCreateSurface(0, gnUniCutsceneDepth)) {
            LogPrintf("SDLPlayCutscene: *** Couldn't build a Bink surface.");
        }
    }
    if (gpUniBackBuffer) {
        int nPitch = gnUniBackBufferWidth * (gnUniBackBufferDepth / 8);
        ZeroMemory(gpUniBackBuffer, gnUniBackBufferHeight * nPitch);
        UniPlayBinkFile(szFile, nResolution, gpUniBackBuffer, nPitch, BINKSURFACE32, pfnFrame);
    }
    gbSdlInCutscene = 0;
}

BOOL SdlCheckCutscene() {
    return gbSdlInCutscene;
}

BOOL SdlStartDraw(BOOL bClear) {
    gbUniInScene = 1;
    gpUniHelpers->nfpFillYBufferTable(gpUniBackBuffer, gnUniBackBufferWidth, gnUniBackBufferHeight, 0);
    UniGpuBeginFrame();
    if (bClear) {
        UniClearScreen(1);
    }
    return 1;
}

BOOL SdlEndDraw() {
    gbUniInScene = 0;
    gpUniHelpers->nfpFillYBufferTable(nullptr, 0, 0, 0);
    return 1;
}

BOOL SdlBlit() {
    return sSdlPresent();
}

// A Bink frame changed: the whole frame is presented (the 64-bit Bink keeps no dirty rectangles).
BOOL SdlBinkBlit(Rect * pRect) {
    (void)pRect;
    return sSdlPresent();
}

void SdlGetScreenSize(int * pWidth, int * pHeight) {
    *pWidth = gnUniScreenWidth;
    *pHeight = gnUniScreenHeight;
}

// As QDSetPalette: from the first entry that differs, into the shared colour table (each 8-bit
// component widened to 16 by repeating it), then the ARGB words.
void SdlSetPalette(PALETTEENTRY * pPalette) {
    if (!ghUniColorTable) {
        LogPrintf("SDLSetPalette: *** No colour table.");
        return;
    }

    ColorSpec * pTable = (*ghUniColorTable)->ctTable;
    int nFirst = 0;
    while (nFirst < 256 && (pTable[nFirst].rgb.red >> 8) == pPalette[nFirst].peRed &&
           (pTable[nFirst].rgb.green >> 8) == pPalette[nFirst].peGreen &&
           (pTable[nFirst].rgb.blue >> 8) == pPalette[nFirst].peBlue) {
        nFirst++;
    }
    if (nFirst == 256) {
        return;
    }

    for (int i = nFirst; i < 256; i++) {
        pTable[i].rgb.red = (uint16_t)(pPalette[i].peRed << 8 | pPalette[i].peRed);
        pTable[i].rgb.green = (uint16_t)(pPalette[i].peGreen << 8 | pPalette[i].peGreen);
        pTable[i].rgb.blue = (uint16_t)(pPalette[i].peBlue << 8 | pPalette[i].peBlue);
    }
    sSdlRebuildPalette();
}

// D2gfx's table of palette-table pointers, copied whole: its size is the array's, so the copy is
// pointer-width on a 64-bit target.
void SdlSetPaletteTable(BYTE ** ppTables) {
    CopyMemory(gapUniPaletteTables, ppTables, sizeof(gapUniPaletteTables));
}

// Kept in QuickDraw's range; no colour changes with it (SdlCheckGamma says 0, as D2Gdi's does).
void SdlSetGamma(int nGamma) {
    if (nGamma < 0x37) {
        nGamma = 0x37;
    }
    if (nGamma > 0xFF) {
        nGamma = 0xFF;
    }
    gnUniGamma = nGamma;
}

int SdlCheckGamma() {
    return 0;
}

int * SdlGetRenderStatistics() {
    return nullptr;
}

// The Bink loop's quit test: a key or mouse button press waiting (QuickDraw asks OSEventAvail),
// taken off the queue with every other key and mouse message behind it (FlushEvents). A
// filtered peek also hands out a posted WM_QUIT (as on Windows): it is posted again and ends
// the video.
BOOL SdlInputPending() {
    MSG tMsg;
    BOOL bPressed = 0;
    while (PeekMessageA(&tMsg, nullptr, kSdlWmKeyFirst, kSdlWmKeyLast, PM_REMOVE)) {
        if (tMsg.message == kSdlWmQuit) {
            PostQuitMessage((int)tMsg.wParam);
            return 1;
        }
        if (tMsg.message == kSdlWmKeyDown || tMsg.message == kSdlWmSysKeyDown) {
            bPressed = 1;
        }
    }
    while (PeekMessageA(&tMsg, nullptr, kSdlWmMouseFirst, kSdlWmMouseLast, PM_REMOVE)) {
        if (tMsg.message == kSdlWmQuit) {
            PostQuitMessage((int)tMsg.wParam);
            return 1;
        }
        if (tMsg.message == kSdlWmLButtonDown || tMsg.message == kSdlWmRButtonDown ||
            tMsg.message == kSdlWmMButtonDown) {
            bPressed = 1;
        }
    }
    return bPressed;
}

#endif // !defined(_WIN32) && D2_BACKEND_POSIX
