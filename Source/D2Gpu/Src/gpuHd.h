// D2Gpu's HD asset packs (docs/ios-port-plan.md, step 4.5): D2's sprite frames (DC6 cels) replaced
// by the player's own pictures, drawn at the window's resolution.
//
// A pack is a folder of PNG files, each named after the frame it replaces: the 16 hex digits of
// the hash of the frame's header and pixel data (the key D2Uni's source cache finds it by), as in
// 0123456789abcdef.png. Any size: the picture is stretched over the frame's rectangle, so a 4x
// picture of a 100x50 frame is 400x200. Its alpha is used as it is.
//
// Making one: D2_HD_DUMP=<folder> (or [HD] Dump=) writes every frame the game draws, the first time
// it draws it, as such a PNG in the palette of the moment; replace the ones you want with larger
// pictures and put them in the pack. The pack is [HD] Pack= (a folder, relative to the install
// folder: Documents on iOS), or D2_HD=<folder>; it defaults to HD.
//
// With D2_GPU_DRAW=on, D2Uni's recorder (uniGpu.cpp) turns the draw of a frame the pack has into a
// GpuHdSprite instead of a sprite command, when the draw is solid or one of D2's 25, 50 and 75%
// modes and has no palette shift (unit colours keep D2's frames). A light table becomes a colour
// the picture is multiplied by. As with HD text, the presenter draws the frame's pictures after the
// frame, hidden where a later command drew (composite.comp's writer buffer).
//
// Win32Posix build only.
#pragma once
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdint.h>

// One replaced frame, in the frame's pixels.
struct GpuHdSprite {
    uint64_t nKey;         // the frame's hash (the PNG's name)
    uint32_t nSeq;         // the frame's commands recorded before it
    uint32_t nTint;        // 0x00BBGGRR the picture is multiplied by (light)
    float fAlpha;          // 1, or 0.25, 0.5, 0.75
    int32_t nX, nY;        // the frame's top left
    int32_t nW, nH;        // its size
    int32_t nClipX0, nClipY0, nClipX1, nClipY1;  // inside the frame, the ends exclusive
};

// Whether the pack has a picture for this key (the folder is listed the first time).
bool GpuHdHas(uint64_t nKey);
// D2_HD_DUMP: writes the frame (rows top down, index | 0x100 where drawn) as <key>.png the first
// time it is seen. Does nothing when dumping is off.
void GpuHdDump(uint64_t nKey, const uint16_t * pPixels, int nWidth, int nHeight, const uint32_t * pPalette);
bool GpuHdDumping();
bool GpuHdShouldDump(uint64_t nKey);  // dumping, and this key is not written yet
// The frame's pictures (copied), with the frame the compositor made.
void GpuHdSetFrame(const GpuHdSprite * pSprites, int nSprites);
// Forgets the pack and the pictures, so the settings are read again (tests).
void GpuHdReset();

// The presenter's side, as gpuText.h's.
bool GpuHdCreate(SDL_GPUDevice * pDevice, SDL_GPUTextureFormat nTargetFormat);
void GpuHdDestroy();
bool GpuHdPrepare(SDL_GPUCopyPass * pCopy, const SDL_Rect & rcView, int nFrameW, int nFrameH, Uint32 nTargetW,
                  Uint32 nTargetH);
void GpuHdRender(SDL_GPUCommandBuffer * pCommands, SDL_GPUTexture * pTarget);

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
