// D2Gpu: the game's picture on SDL3's GPU API (Metal, Vulkan; Direct3D 12 with phase 5), the first
// stage of the renderer in docs/ios-port-plan.md, phase 4. The game still draws its 8-bit frame
// in D2Uni's back buffer; this presents it: the frame and its palette are uploaded as they are
// and the palette is looked up in a shader, the picture is scaled into the window by GPU blits
// (sharp, integer or smooth, as the SDL_Renderer path does), and the touch buttons are drawn over
// it. D2Uni's SDL back end (sdlCore.cpp) uses this when a GPU device can be made, and its
// SDL_Renderer path when not.
//
// Win32Posix build only.
#pragma once

#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdint.h>

// One frame to present.
struct GpuFrame {
    const void * pPixels;       // rows of nWidth pixels, nPitch bytes apart
    int nWidth, nHeight, nPitch;
    int nDepth;                 // 8: palette indices; 32: ARGB words (a cutscene)
    const uint32_t * pPalette;  // 256 ARGB words, for depth 8
    bool bViewport;             // the rectangle below is set; else the whole drawable, nearest
    SDL_Rect rcViewport;        // in the drawable's pixels
    int nScaleMode;             // kWin32PosixScaleSharp, Integer or Smooth (Win32PosixUser.h)
    int nMultiple;              // the largest whole multiple of the frame that fits the viewport
    bool bComposited;           // depth 8: the indices are the compositor's frame (gpuComposite.h),
                                // not pPixels (which may be null)
};

// The window flag a GPU device needs on this platform (SDL_WINDOW_METAL or SDL_WINDOW_VULKAN).
SDL_WindowFlags GpuPresentWindowFlags();
// The device and its pipelines on the window: false (and nothing kept) when there is no GPU.
bool GpuPresentCreate(SDL_Window * pWindow, bool bVSync);
void GpuPresentDestroy();
bool GpuPresentActive();
const char * GpuPresentDriver();  // "metal", "vulkan" ...
void GpuPresentSetVSync(bool bVSync);
// Draws the frame, the buttons over it, and shows it. False when it could not.
bool GpuPresentFrame(const GpuFrame & tFrame);
// The post-processing effects from now on (Win32PosixUser.h, post.frag); null turns them off.
// GpuPresentCreate sets them from the settings.
void GpuPresentSetPost(const struct Win32PosixPost * pPost);
// The last picture presented, as the window shows it (ARGB8888), or null. The caller frees it.
SDL_Surface * GpuReadPresented();

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
