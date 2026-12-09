// RenderHost.h - what the SDL3 renderers (D2Uni's sdlCore.cpp, Redivivus/Render/Gpu) ask of the
// window they draw into.
//
// On the Win32Posix builds (the modern Mac, Linux) the game's window is an SDL window already and
// the Win32Posix layer answers (Source/StormMac/Win32Posix/Win32PosixUser.h). On Windows the
// window is a real HWND that D2gfx makes; RenderHostWin32.cpp wraps it in an SDL window and
// answers the same calls, under the same names, so the renderers need no Windows branch.
#pragma once

#if D2_BACKEND_SDL

#if !defined(_WIN32)
#include "Source/StormMac/Win32Posix/Win32PosixUser.h"
#else
#include <stddef.h>
#include <stdint.h>

struct SDL_Window;
// The SDL window that wraps the game's HWND, made on the first call for it.
SDL_Window * Win32Posix_GetSdlWindow(HWND hWnd);
// Where the game's picture lands in the client area, in pixels: aspect kept, centred, black
// around it. The game's size is D2gfx's resolution mode (640x480 or 800x600).
BOOL Win32Posix_GetViewport(HWND hWnd, int * pnX, int * pnY, int * pnWidth, int * pnHeight);
// How the picture is scaled into the viewport (as Win32PosixUser.h): sharp by default; D2_SCALE in
// the environment or "-scale <sharp|integer|smooth>" on the command line pick another.
enum Win32PosixScale {
    kWin32PosixScaleSharp = 0,
    kWin32PosixScaleInteger = 1,
    kWin32PosixScaleSmooth = 2,
};
int Win32Posix_GetScaleMode(void);
int Win32Posix_ScaleMultiple(int nWidth, int nHeight, int nViewWidth, int nViewHeight);
// Nothing on Windows: the HWND is made by D2gfx, not SDL.
void Win32Posix_SetWindowCreateFlags(uint64_t nFlags);
// A WM_QUIT is waiting in the thread's queue.
BOOL Win32Posix_QuitPending(void);
// No run script on Windows: never a request.
bool Win32Posix_TakeShotRequest(char * szPath, size_t nSize);
bool Win32Posix_TakeWindowShotRequest(char * szPath, size_t nSize);

// The screen position of a point of the game's picture (client coordinates at the game's size),
// through the viewport: where SetCursorPos must put the cursor for the game to read (x, y) back.
void RenderHost_GameToScreen(HWND hWnd, int nX, int nY, int * pnScreenX, int * pnScreenY);
#endif

#endif // D2_BACKEND_SDL
