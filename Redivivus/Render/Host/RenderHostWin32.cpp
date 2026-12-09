// RenderHostWin32.cpp - the window side of the SDL3 renderers on Windows (RenderHost.h).
//
// D2gfx makes the game's window with CreateWindowExA, as the 1.14d game did, and runs its own
// message loop. SDL is not asked to make a window or to pump messages: it wraps the HWND
// (SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER), so that SDL_Renderer (D2Uni) and SDL_GPU (the GPU
// renderer) can draw into it. SDL subclasses the window and passes every message on to the
// game's window procedure.
//
// The game draws at 640x480 or 800x600; the window's client area may be larger (full screen
// covers the monitor, a windowed game can be maximised). The renderers scale the picture into
// the viewport, aspect kept, and this file's own subclass maps the mouse messages back into the
// picture's coordinates, so the game sees the client area at the size it asked for.
#if defined(_WIN32) && D2_BACKEND_SDL

#include "Source/D2Headers/d2_platform.h"

#include <SDL3/SDL.h>
#include <stdlib.h>
#include <string.h>

#include "Redivivus/Render/Host/RenderHost.h"
#include "Source/D2gfx/D2gfx.public.h"

namespace {

struct HostState {
    HWND hWnd = nullptr;
    SDL_Window * pWindow = nullptr;
    WNDPROC pfnNext = nullptr; // the procedure under ours (SDL's, then the game's)
    bool bSdlVideo = false;
    int nScaleMode = -1;
};

HostState & H() {
    static HostState s;
    return s;
}

// The game's picture size: D2gfx's resolution mode, as the renderers' surfaces are made.
void GameSize(int * pnWidth, int * pnHeight) {
    int nWidth = 0;
    int nHeight = 0;
    D2gfx::D2GFX::D2GFX_GetWindowSizeByResolutionMode((int32_t)D2gfx::D2GFX::D2GFX_GetResolutionMode(), &nWidth,
                                                      &nHeight);
    if (nWidth <= 0 || nHeight <= 0) {
        nWidth = 640;
        nHeight = 480;
    }
    *pnWidth = nWidth;
    *pnHeight = nHeight;
}

int ScaleModeFromName(const char * szName) {
    if (!szName) {
        return -1;
    }
    if (!_stricmp(szName, "sharp")) {
        return kWin32PosixScaleSharp;
    }
    if (!_stricmp(szName, "integer")) {
        return kWin32PosixScaleInteger;
    }
    if (!_stricmp(szName, "smooth")) {
        return kWin32PosixScaleSmooth;
    }
    return -1;
}

// "-scale <name>" on the command line.
int ScaleModeFromCommandLine() {
    const char * szLine = GetCommandLineA();
    const char * p = szLine ? strstr(szLine, "-scale") : nullptr;
    while (p) {
        bool bStart = p == szLine || p[-1] == ' ' || p[-1] == '\t';
        const char * q = p + 6;
        if (bStart && (*q == ' ' || *q == '\t')) {
            while (*q == ' ' || *q == '\t') {
                q++;
            }
            char szName[16] = {};
            size_t n = 0;
            while (q[n] && q[n] != ' ' && q[n] != '\t' && n < sizeof(szName) - 1) {
                szName[n] = q[n];
                n++;
            }
            return ScaleModeFromName(szName);
        }
        p = strstr(p + 1, "-scale");
    }
    return -1;
}

// A client-area pixel of the window, mapped into the game's picture and clamped to it.
void ClientToGame(HWND hWnd, int nX, int nY, int * pnX, int * pnY) {
    int nGameWidth, nGameHeight;
    GameSize(&nGameWidth, &nGameHeight);
    int nVX, nVY, nVW, nVH;
    if (!Win32Posix_GetViewport(hWnd, &nVX, &nVY, &nVW, &nVH) || nVW <= 0 || nVH <= 0) {
        *pnX = nX;
        *pnY = nY;
        return;
    }
    int nGX = (int)(((int64_t)(nX - nVX) * nGameWidth) / nVW);
    int nGY = (int)(((int64_t)(nY - nVY) * nGameHeight) / nVH);
    *pnX = nGX < 0 ? 0 : (nGX >= nGameWidth ? nGameWidth - 1 : nGX);
    *pnY = nGY < 0 ? 0 : (nGY >= nGameHeight ? nGameHeight - 1 : nGY);
}

bool IsClientMouseMessage(UINT nMsg) {
    switch (nMsg) {
        case WM_MOUSEMOVE:
        case WM_LBUTTONDOWN:
        case WM_LBUTTONUP:
        case WM_LBUTTONDBLCLK:
        case WM_RBUTTONDOWN:
        case WM_RBUTTONUP:
        case WM_RBUTTONDBLCLK:
        case WM_MBUTTONDOWN:
        case WM_MBUTTONUP:
        case WM_MBUTTONDBLCLK:
        case WM_XBUTTONDOWN:
        case WM_XBUTTONUP:
        case WM_XBUTTONDBLCLK:
            return true;
        default:
            return false;
    }
}

void ReleaseWindow();

// Ours, over SDL's: the mouse messages carry the game's coordinates from here on.
LRESULT CALLBACK HostWindowProc(HWND hWnd, UINT nMsg, WPARAM wParam, LPARAM lParam) {
    HostState & s = H();
    WNDPROC pfnNext = s.pfnNext;
    if (IsClientMouseMessage(nMsg)) {
        int nX, nY;
        ClientToGame(hWnd, (int)(short)LOWORD(lParam), (int)(short)HIWORD(lParam), &nX, &nY);
        lParam = MAKELPARAM(nX, nY);
    } else if (nMsg == WM_NCDESTROY) {
        // The window goes: SDL lets go of it first, and gives the procedure back.
        ReleaseWindow();
    }
    return CallWindowProcA(pfnNext, hWnd, nMsg, wParam, lParam);
}

void ReleaseWindow() {
    HostState & s = H();
    if (!s.hWnd) {
        return;
    }
    if (s.pfnNext && (WNDPROC)GetWindowLongPtrA(s.hWnd, GWLP_WNDPROC) == HostWindowProc) {
        SetWindowLongPtrA(s.hWnd, GWLP_WNDPROC, (LONG_PTR)s.pfnNext);
    }
    if (s.pWindow) {
        SDL_DestroyWindow(s.pWindow);
    }
    s.pWindow = nullptr;
    s.hWnd = nullptr;
    // pfnNext stays: a message already in HostWindowProc still passes it on.
}

bool EnsureSdlVideo() {
    HostState & s = H();
    if (s.bSdlVideo) {
        return true;
    }
    // SDL never runs the message loop: the game's own loop dispatches every message.
    SDL_SetHint(SDL_HINT_WINDOWS_ENABLE_MESSAGELOOP, "0");
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) {
        return false;
    }
    s.bSdlVideo = true;
    return true;
}

} // namespace

SDL_Window * Win32Posix_GetSdlWindow(HWND hWnd) {
    HostState & s = H();
    if (!hWnd) {
        return nullptr;
    }
    if (s.hWnd == hWnd && s.pWindow) {
        return s.pWindow;
    }
    if (s.hWnd) {
        ReleaseWindow();
    }
    if (!EnsureSdlVideo()) {
        return nullptr;
    }
    SDL_PropertiesID nProps = SDL_CreateProperties();
    SDL_SetPointerProperty(nProps, SDL_PROP_WINDOW_CREATE_WIN32_HWND_POINTER, hWnd);
    SDL_Window * pWindow = SDL_CreateWindowWithProperties(nProps);
    SDL_DestroyProperties(nProps);
    if (!pWindow) {
        return nullptr;
    }
    s.hWnd = hWnd;
    s.pWindow = pWindow;
    s.pfnNext = (WNDPROC)SetWindowLongPtrA(hWnd, GWLP_WNDPROC, (LONG_PTR)HostWindowProc);
    return pWindow;
}

BOOL Win32Posix_GetViewport(HWND hWnd, int * pnX, int * pnY, int * pnWidth, int * pnHeight) {
    RECT rcClient;
    if (!hWnd || !GetClientRect(hWnd, &rcClient)) {
        return FALSE;
    }
    int nClientWidth = rcClient.right - rcClient.left;
    int nClientHeight = rcClient.bottom - rcClient.top;
    int nGameWidth, nGameHeight;
    GameSize(&nGameWidth, &nGameHeight);
    if (nClientWidth <= 0 || nClientHeight <= 0) {
        return FALSE;
    }
    int nWidth, nHeight;
    if (Win32Posix_GetScaleMode() == kWin32PosixScaleInteger && nClientWidth >= nGameWidth &&
        nClientHeight >= nGameHeight) {
        int nMultiple = Win32Posix_ScaleMultiple(nGameWidth, nGameHeight, nClientWidth, nClientHeight);
        nWidth = nGameWidth * nMultiple;
        nHeight = nGameHeight * nMultiple;
    } else if ((int64_t)nClientWidth * nGameHeight > (int64_t)nClientHeight * nGameWidth) {
        // Wider than the picture: bars left and right.
        nHeight = nClientHeight;
        nWidth = (int)(((int64_t)nClientHeight * nGameWidth) / nGameHeight);
    } else {
        nWidth = nClientWidth;
        nHeight = (int)(((int64_t)nClientWidth * nGameHeight) / nGameWidth);
    }
    *pnX = (nClientWidth - nWidth) / 2;
    *pnY = (nClientHeight - nHeight) / 2;
    *pnWidth = nWidth;
    *pnHeight = nHeight;
    return TRUE;
}

int Win32Posix_GetScaleMode(void) {
    HostState & s = H();
    if (s.nScaleMode < 0) {
        int nMode = ScaleModeFromCommandLine();
        if (nMode < 0) {
            nMode = ScaleModeFromName(getenv("D2_SCALE"));
        }
        s.nScaleMode = nMode < 0 ? kWin32PosixScaleSharp : nMode;
    }
    return s.nScaleMode;
}

int Win32Posix_ScaleMultiple(int nWidth, int nHeight, int nViewWidth, int nViewHeight) {
    if (nWidth <= 0 || nHeight <= 0) {
        return 1;
    }
    int nX = nViewWidth / nWidth;
    int nY = nViewHeight / nHeight;
    int nMultiple = nX < nY ? nX : nY;
    return nMultiple > 1 ? nMultiple : 1;
}

void Win32Posix_SetWindowCreateFlags(uint64_t nFlags) {
    (void)nFlags;
}

BOOL Win32Posix_QuitPending(void) {
    MSG tMsg;
    return PeekMessageA(&tMsg, nullptr, WM_QUIT, WM_QUIT, PM_NOREMOVE) ? TRUE : FALSE;
}

bool Win32Posix_TakeShotRequest(char * szPath, size_t nSize) {
    (void)szPath;
    (void)nSize;
    return false;
}

bool Win32Posix_TakeWindowShotRequest(char * szPath, size_t nSize) {
    (void)szPath;
    (void)nSize;
    return false;
}

void RenderHost_GameToScreen(HWND hWnd, int nX, int nY, int * pnScreenX, int * pnScreenY) {
    int nGameWidth, nGameHeight;
    GameSize(&nGameWidth, &nGameHeight);
    POINT pt = {nX, nY};
    int nVX, nVY, nVW, nVH;
    if (Win32Posix_GetViewport(hWnd, &nVX, &nVY, &nVW, &nVH) && nVW > 0 && nVH > 0) {
        // The centre of the client pixels the game pixel covers.
        pt.x = nVX + (int)(((int64_t)nX * nVW + nVW / 2) / nGameWidth);
        pt.y = nVY + (int)(((int64_t)nY * nVH + nVH / 2) / nGameHeight);
    }
    if (hWnd) {
        ClientToScreen(hWnd, &pt);
    }
    *pnScreenX = pt.x;
    *pnScreenY = pt.y;
}

#endif // defined(_WIN32) && D2_BACKEND_SDL
