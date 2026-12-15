// Win32Posix: the user layer's test. It opens a window, feeds SDL events into the pump and
// checks the WM_* messages that come out against Windows' packing, then the window procedures,
// timers, quit, the cross-thread SendMessageA, the display, the clipboard and the rectangles.
// Every message the window procedure sees is logged.
//
// Headless: SDL_VIDEODRIVER=dummy ./d2_user_test (offscreen needs EGL for any window)
//           SDL_VIDEODRIVER=dummy ./d2_user_test --text-on-demand   (iOS's text input)
//           SDL_VIDEODRIVER=dummy ./d2_user_test --touch            (fingers as the mouse)
//           SDL_VIDEODRIVER=dummy ./d2_user_test --gamepad          (a virtual gamepad)
// Live:     ./d2_user_test --live   (a real window; type, click, resize, close it)
//
// Built as d2_user_test (cmake/mac-modern.cmake), on the kernel and the rest of the layer.
#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <SDL3/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Source/StormMac/Win32Posix/Win32PosixMac.h"
#include "Source/StormMac/Win32Posix/Win32PosixShell.h"

// ---- the log ----

struct Logged {
    HWND hWnd;
    UINT uMsg;
    WPARAM wParam;
    LPARAM lParam;
};
static Logged s_aLog[1024];
static int s_nLog;
static bool s_bQuiet;
static int s_nFailures;
static int s_nChecks;

static const char* MessageName(UINT uMsg) {
    switch (uMsg) {
    case 0x0001: return "WM_CREATE";
    case 0x0002: return "WM_DESTROY";
    case 0x0003: return "WM_MOVE";
    case 0x0005: return "WM_SIZE";
    case 0x0006: return "WM_ACTIVATE";
    case 0x0007: return "WM_SETFOCUS";
    case 0x0008: return "WM_KILLFOCUS";
    case 0x000F: return "WM_PAINT";
    case 0x0010: return "WM_CLOSE";
    case 0x0012: return "WM_QUIT";
    case 0x0018: return "WM_SHOWWINDOW";
    case 0x001C: return "WM_ACTIVATEAPP";
    case 0x0081: return "WM_NCCREATE";
    case 0x0082: return "WM_NCDESTROY";
    case 0x0086: return "WM_NCACTIVATE";
    case 0x0100: return "WM_KEYDOWN";
    case 0x0101: return "WM_KEYUP";
    case 0x0102: return "WM_CHAR";
    case 0x0104: return "WM_SYSKEYDOWN";
    case 0x0105: return "WM_SYSKEYUP";
    case 0x0106: return "WM_SYSCHAR";
    case 0x0112: return "WM_SYSCOMMAND";
    case 0x0113: return "WM_TIMER";
    case 0x0200: return "WM_MOUSEMOVE";
    case 0x0201: return "WM_LBUTTONDOWN";
    case 0x0202: return "WM_LBUTTONUP";
    case 0x0203: return "WM_LBUTTONDBLCLK";
    case 0x0204: return "WM_RBUTTONDOWN";
    case 0x0205: return "WM_RBUTTONUP";
    case 0x0207: return "WM_MBUTTONDOWN";
    case 0x0208: return "WM_MBUTTONUP";
    case 0x020A: return "WM_MOUSEWHEEL";
    case 0x020B: return "WM_XBUTTONDOWN";
    case 0x020C: return "WM_XBUTTONUP";
    case 0x020E: return "WM_MOUSEHWHEEL";
    case 0x0215: return "WM_CAPTURECHANGED";
    case 0x02A3: return "WM_MOUSELEAVE";
    case 0x0401: return "WM_USER+1";
    default: return "WM_?";
    }
}

static void Check(bool bOk, const char* szWhat) {
    s_nChecks++;
    if (!bOk) {
        s_nFailures++;
        printf("FAIL %s\n", szWhat);
    }
}

static bool s_bCloseDestroys;

static LRESULT TestWndProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (s_nLog < (int)SDL_arraysize(s_aLog)) {
        s_aLog[s_nLog++] = {hWnd, uMsg, wParam, lParam};
    }
    if (!s_bQuiet) {
        printf("  %-18s hwnd=%p wParam=0x%08llx lParam=0x%08llx\n", MessageName(uMsg), hWnd,
               (unsigned long long)wParam, (unsigned long long)(uint32_t)lParam);
    }
    switch (uMsg) {
    case 0x0010:  // WM_CLOSE: kept unless asked, so the test can go on
        if (s_bCloseDestroys) {
            DestroyWindow(hWnd);
        }
        return 0;
    case 0x0002:  // WM_DESTROY
        PostQuitMessage(0);
        return 0;
    case 0x0401:  // WM_USER+1
        return (LRESULT)(wParam * 2);
    }
    return DefWindowProcA(hWnd, uMsg, wParam, lParam);
}

// Pumps until the queue is empty, dispatching as the game's loops do.
static void Drain() {
    MSG tMsg;
    while (PeekMessageA(&tMsg, nullptr, 0, 0, PM_REMOVE)) {
        if (tMsg.message == 0x000F) {  // WM_PAINT: validate it so it is not returned again
            ValidateRect(tMsg.hwnd, nullptr);
            continue;
        }
        TranslateMessage(&tMsg);
        DispatchMessageA(&tMsg);
    }
}

static const Logged* Find(UINT uMsg, int nFrom = 0) {
    for (int i = nFrom; i < s_nLog; i++) {
        if (s_aLog[i].uMsg == uMsg) {
            return &s_aLog[i];
        }
    }
    return nullptr;
}

static void ExpectMsg(UINT uMsg, WPARAM wParam, uint32_t lParam, const char* szWhat) {
    const Logged* p = Find(uMsg);
    for (const Logged* q = p; q; q = Find(uMsg, (int)(q - s_aLog) + 1)) {
        if (q->wParam == wParam) {
            p = q;
            break;
        }
    }
    char sz[256];
    snprintf(sz, sizeof(sz), "%s: %s wParam=0x%llx lParam=0x%08x (got %s wParam=0x%llx lParam=0x%08x)", szWhat,
             MessageName(uMsg), (unsigned long long)wParam, lParam, p ? "it" : "none",
             p ? (unsigned long long)p->wParam : 0ull, p ? (uint32_t)p->lParam : 0u);
    Check(p && p->wParam == wParam && (uint32_t)p->lParam == lParam, sz);
}

static void Begin(const char* szName) {
    s_nLog = 0;
    printf("-- %s\n", szName);
}

static SDL_WindowID s_nWindowId;

static void PushKey(SDL_Scancode nScan, SDL_Keycode nKey, bool bDown, bool bRepeat = false) {
    SDL_Event e;
    SDL_zero(e);
    e.type = bDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    e.key.windowID = s_nWindowId;
    e.key.scancode = nScan;
    e.key.key = nKey;
    e.key.down = bDown;
    e.key.repeat = bRepeat;
    SDL_PushEvent(&e);
}

static void PushText(const char* szUtf8) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_TEXT_INPUT;
    e.text.windowID = s_nWindowId;
    e.text.text = szUtf8;
    SDL_PushEvent(&e);
}

static void PushMotion(float fX, float fY) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.windowID = s_nWindowId;
    e.motion.x = fX;
    e.motion.y = fY;
    SDL_PushEvent(&e);
}

static void PushButton(Uint8 nButton, bool bDown, float fX, float fY, Uint8 nClicks = 1) {
    SDL_Event e;
    SDL_zero(e);
    e.type = bDown ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    e.button.windowID = s_nWindowId;
    e.button.button = nButton;
    e.button.down = bDown;
    e.button.clicks = nClicks;
    e.button.x = fX;
    e.button.y = fY;
    SDL_PushEvent(&e);
}

static void PushWheel(float fY, float fX, float fMouseX, float fMouseY) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_WHEEL;
    e.wheel.windowID = s_nWindowId;
    e.wheel.y = fY;
    e.wheel.x = fX;
    e.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    e.wheel.mouse_x = fMouseX;
    e.wheel.mouse_y = fMouseY;
    SDL_PushEvent(&e);
}

static void PushWindowEvent(SDL_EventType nType, Sint32 nData1 = 0, Sint32 nData2 = 0) {
    SDL_Event e;
    SDL_zero(e);
    e.type = nType;
    e.window.windowID = s_nWindowId;
    e.window.data1 = nData1;
    e.window.data2 = nData2;
    SDL_PushEvent(&e);
}

static int s_aLifecycle[8];
static int s_nLifecycleCount;
static void OnLifecycle(int nEvent) {
    if (s_nLifecycleCount < 8) {
        s_aLifecycle[s_nLifecycleCount++] = nEvent;
    }
}

// An application event (iOS's lifecycle) as SDL's UIKit back end pushes it.
static void PushAppEvent(SDL_EventType nType) {
    SDL_Event tEvent;
    SDL_zero(tEvent);
    tEvent.type = nType;
    SDL_PushEvent(&tEvent);
}

static HWND s_hSendTarget;
static LRESULT s_lSendResult;
static int SendFromThread(void* pArg) {
    (void)pArg;
    s_lSendResult = SendMessageA(s_hSendTarget, 0x0401, 21, 0);
    PostMessageA(s_hSendTarget, 0x0401, 1, 0);
    return 0;
}

static const unsigned kClientWidth = 640, kClientHeight = 480;

// Cmd-C, a text event a system may still send for the chord, then Cmd-V.
static void PushCmdChord() {
    PushKey(SDL_SCANCODE_LGUI, SDLK_LGUI, true);
    PushKey(SDL_SCANCODE_C, SDLK_C, true);
    PushText("c");  // dropped: a Cmd chord types no text
    PushKey(SDL_SCANCODE_C, SDLK_C, false);
    PushKey(SDL_SCANCODE_V, SDLK_V, true);
    PushKey(SDL_SCANCODE_V, SDLK_V, false);
    PushKey(SDL_SCANCODE_LGUI, SDLK_LGUI, false);
    Drain();
}

static void CheckCmdChars() {
    int nChars = 0;
    for (int i = 0; i < s_nLog; i++) {
        if (s_aLog[i].uMsg == 0x0102) {
            Check(nChars != 0 || s_aLog[i].wParam == 0x03, "Cmd-C is 0x03");
            Check(nChars != 1 || s_aLog[i].wParam == 0x16, "Cmd-V is 0x16");
            nChars++;
        }
    }
    Check(nChars == 2, "two characters, no text for the chord");
}

static int RunTests() {
    WNDCLASSA tClass;
    memset(&tClass, 0, sizeof(tClass));
    tClass.style = 0x0008;  // CS_DBLCLKS
    tClass.lpfnWndProc = TestWndProc;
    tClass.lpszClassName = "Diablo II";
    tClass.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x7f00));
    Check(RegisterClassA(&tClass) != 0, "RegisterClassA");
    Check(RegisterClassA(&tClass) == 0, "RegisterClassA twice fails");

    Begin("CreateWindowExA (WS_OVERLAPPEDWINDOW 640x480) and ShowWindow");
    RECT rcAdjust = {0, 0, (LONG)kClientWidth, (LONG)kClientHeight};
    AdjustWindowRectEx(&rcAdjust, 0xCF0000, FALSE, 0x40000);
    HWND hWnd = CreateWindowExA(0x40000, "Diablo II", "Diablo II", 0xCF0000, 0, 0, rcAdjust.right - rcAdjust.left,
                                rcAdjust.bottom - rcAdjust.top, nullptr, nullptr, nullptr, nullptr);
    Check(hWnd != nullptr, "CreateWindowExA");
    Check(((uintptr_t)hWnd >> 32) == 0, "an HWND is a 32-bit table handle");
    if (!hWnd) {
        return 1;
    }
    Check(s_nLog >= 4 && s_aLog[0].uMsg == 0x0081 && s_aLog[1].uMsg == 0x0001, "WM_NCCREATE then WM_CREATE");
    ExpectMsg(0x0005, 0, 0x01E00280, "WM_SIZE after create");
    ShowWindow(hWnd, 1);
    UpdateWindow(hWnd);
    SetFocus(hWnd);
    Check(Find(0x0018) != nullptr, "ShowWindow sends WM_SHOWWINDOW");
    Check(Find(0x0006) != nullptr && Find(0x0007) != nullptr, "ShowWindow activates and focuses");
    Check(IsWindow(hWnd) && IsWindowVisible(hWnd), "IsWindow, IsWindowVisible");
    RECT rc;
    GetClientRect(hWnd, &rc);
    Check(rc.left == 0 && rc.top == 0 && rc.right == 640 && rc.bottom == 480, "GetClientRect 640x480");
    SDL_Window* pWindow = Win32Posix_GetSdlWindow(hWnd);
    Check(pWindow != nullptr, "an SDL window behind the HWND");
    s_nWindowId = pWindow ? SDL_GetWindowID(pWindow) : 0;
    Drain();

    Begin("keys: a, with text input");
    PushKey(SDL_SCANCODE_A, SDLK_A, true);
    PushText("a");
    PushKey(SDL_SCANCODE_A, SDLK_A, false);
    Drain();
    ExpectMsg(0x0100, 'A', 0x001E0001, "A down");
    ExpectMsg(0x0102, 'a', 0x001E0001, "the character from text input");
    ExpectMsg(0x0101, 'A', 0xC01E0001, "A up");
    Check(s_nLog == 3 && s_aLog[1].uMsg == 0x0102, "KEYDOWN, CHAR, KEYUP in order, no duplicate CHAR");

    Begin("keys: repeat");
    PushKey(SDL_SCANCODE_A, SDLK_A, true);
    PushKey(SDL_SCANCODE_A, SDLK_A, true, true);
    PushKey(SDL_SCANCODE_A, SDLK_A, false);
    Drain();
    Check(s_nLog == 3 && (uint32_t)s_aLog[1].lParam == 0x401E0001, "the repeat has the previous-state bit");

    Begin("keys: layout letter (AZERTY: the A key types q)");
    PushKey(SDL_SCANCODE_A, SDLK_Q, true);
    PushKey(SDL_SCANCODE_A, SDLK_Q, false);
    Drain();
    ExpectMsg(0x0100, 'Q', 0x001E0001, "the layout's letter, the key's scan code");

    Begin("keys: Shift, GetKeyState");
    PushKey(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, true);
    Drain();
    ExpectMsg(0x0100, 0x10, 0x002A0001, "VK_SHIFT down");
    Check(GetKeyState(0x10) < 0 && GetKeyState(0xA0) < 0 && GetKeyState(0xA1) >= 0, "VK_SHIFT and VK_LSHIFT down");
    Check(GetAsyncKeyState(0x10) & 0x8000, "GetAsyncKeyState VK_SHIFT");
    PushButton(SDL_BUTTON_RIGHT, true, 5, 6);
    PushButton(SDL_BUTTON_RIGHT, false, 5, 6);
    PushKey(SDL_SCANCODE_LSHIFT, SDLK_LSHIFT, false);
    Drain();
    ExpectMsg(0x0204, 0x0002 | 0x0004, 0x00060005, "WM_RBUTTONDOWN with MK_RBUTTON|MK_SHIFT");
    ExpectMsg(0x0101, 0x10, 0xC02A0001, "VK_SHIFT up");
    Check(GetKeyState(0x10) >= 0, "VK_SHIFT up after the message");

    Begin("keys: control characters (Enter, Backspace, Escape, Tab)");
    PushKey(SDL_SCANCODE_RETURN, SDLK_RETURN, true);
    PushKey(SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, true);
    PushKey(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, true);
    PushKey(SDL_SCANCODE_TAB, SDLK_TAB, true);
    Drain();
    Check(s_nLog == 8 && s_aLog[1].uMsg == 0x0102 && s_aLog[1].wParam == 0x0D && s_aLog[3].wParam == 0x08 &&
              s_aLog[5].wParam == 0x1B && s_aLog[7].wParam == 0x09,
          "each KEYDOWN is followed by its WM_CHAR");
    PushKey(SDL_SCANCODE_RETURN, SDLK_RETURN, false);
    PushKey(SDL_SCANCODE_BACKSPACE, SDLK_BACKSPACE, false);
    PushKey(SDL_SCANCODE_ESCAPE, SDLK_ESCAPE, false);
    PushKey(SDL_SCANCODE_TAB, SDLK_TAB, false);
    Drain();

    Begin("keys: extended (arrows, keypad Enter, right Ctrl)");
    PushKey(SDL_SCANCODE_LEFT, SDLK_LEFT, true);
    PushKey(SDL_SCANCODE_LEFT, SDLK_LEFT, false);
    PushKey(SDL_SCANCODE_KP_ENTER, SDLK_KP_ENTER, true);
    PushKey(SDL_SCANCODE_KP_ENTER, SDLK_KP_ENTER, false);
    PushKey(SDL_SCANCODE_RCTRL, SDLK_RCTRL, true);
    Drain();
    ExpectMsg(0x0100, 0x25, 0x014B0001, "VK_LEFT, extended");
    Check(GetKeyState(0xA3) < 0 && GetKeyState(0xA2) >= 0 && GetKeyState(0x11) < 0, "VK_RCONTROL, not VK_LCONTROL");
    PushKey(SDL_SCANCODE_RCTRL, SDLK_RCTRL, false);
    Drain();

    Begin("keys: Ctrl+V is 0x16");
    PushKey(SDL_SCANCODE_LCTRL, SDLK_LCTRL, true);
    PushKey(SDL_SCANCODE_V, SDLK_V, true);
    PushKey(SDL_SCANCODE_V, SDLK_V, false);
    PushKey(SDL_SCANCODE_LCTRL, SDLK_LCTRL, false);
    Drain();
    ExpectMsg(0x0102, 0x16, 0x002F0001, "Ctrl+V");

#if D2_OS_MAC
    // Command as Ctrl is on by default (UserMac.cpp, a fresh Win32Posix.ini): Cmd is VK_CONTROL.
    Begin("keys: Cmd is Ctrl by default; Cmd-C/V are the Edit menu's characters");
    PushCmdChord();
    ExpectMsg(0x0100, 0x11, 0x001D0001, "Cmd as VK_CONTROL");
    CheckCmdChars();

    // The application menu's "Command Key as Control" turns it off: Cmd is VK_LWIN.
    Win32Posix_MacMenuCommand(kMacCommandCmdAsCtrl);
    Drain();
    Begin("keys: Cmd as itself is VK_LWIN; Cmd-C/V are still the Edit menu's characters");
    PushCmdChord();
    ExpectMsg(0x0100, 0x5B, 0x015B0001, "VK_LWIN, extended");
    Check(GetKeyState(0x11) >= 0, "Cmd is not Ctrl");
    CheckCmdChars();
    Win32Posix_MacMenuCommand(kMacCommandCmdAsCtrl);
    Drain();
#endif

    Begin("keys: Alt (Option) and Alt+F4");
    PushKey(SDL_SCANCODE_LALT, SDLK_LALT, true);
    PushKey(SDL_SCANCODE_F4, SDLK_F4, true);
    PushKey(SDL_SCANCODE_F4, SDLK_F4, false);
    PushKey(SDL_SCANCODE_LALT, SDLK_LALT, false);
    Drain();
    ExpectMsg(0x0104, 0x12, 0x20380001, "VK_MENU is WM_SYSKEYDOWN with the Alt bit");
    ExpectMsg(0x0105, 0x73, 0xE03E0001, "F4 up while Alt is down is WM_SYSKEYUP");
    ExpectMsg(0x0112, 0xF060, 0, "DefWindowProc turns Alt+F4 into SC_CLOSE");
    Check(Find(0x0010) != nullptr, "and SC_CLOSE into WM_CLOSE");
    ExpectMsg(0x0105, 0x12, 0xC0380001, "VK_MENU up");

    Begin("keys: F10 is a system key");
    PushKey(SDL_SCANCODE_F10, SDLK_F10, true);
    PushKey(SDL_SCANCODE_F10, SDLK_F10, false);
    Drain();
    ExpectMsg(0x0104, 0x79, 0x00440001, "F10 down");

    Begin("text: Windows-1252");
    PushText("\xC3\xA9\xE2\x82\xAC\xE4\xB8\xAD");  // e-acute, the euro sign, a CJK character
    Drain();
    Check(s_nLog == 3 && s_aLog[0].wParam == 0xE9 && s_aLog[1].wParam == 0x80 && s_aLog[2].wParam == '?',
          "0xE9, 0x80 and '?' for what 1252 lacks");

    Begin("mouse: move, buttons, double click, wheel, X buttons");
    PushMotion(100.6f, 50.2f);
    PushMotion(101.0f, 51.0f);  // coalesces with the one before
    Drain();
    Check(s_nLog == 1, "two moves coalesce into one WM_MOUSEMOVE");
    ExpectMsg(0x0200, 0, 0x00330065, "WM_MOUSEMOVE (101,51)");
    PushButton(SDL_BUTTON_LEFT, true, 10, 20);
    PushButton(SDL_BUTTON_LEFT, false, 10, 20);
    PushButton(SDL_BUTTON_LEFT, true, 10, 20, 2);
    PushButton(SDL_BUTTON_LEFT, false, 10, 20, 2);
    Drain();
    ExpectMsg(0x0201, 0x0001, 0x0014000A, "WM_LBUTTONDOWN with MK_LBUTTON");
    ExpectMsg(0x0202, 0, 0x0014000A, "WM_LBUTTONUP");
    ExpectMsg(0x0203, 0x0001, 0x0014000A, "WM_LBUTTONDBLCLK (CS_DBLCLKS)");
    POINT pt;
    GetCursorPos(&pt);
    POINT ptClient = pt;
    ScreenToClient(hWnd, &ptClient);
    Check(ptClient.x == 10 && ptClient.y == 20, "GetCursorPos follows the events");
    Begin("mouse: wheel");
    PushWheel(1.0f, 0.0f, 10, 20);
    PushWheel(0.5f, 0.0f, 10, 20);
    PushWheel(0.5f, 0.0f, 10, 20);
    PushWheel(-1.0f, 0.0f, 10, 20);
    Drain();
    Check(s_nLog == 3, "1, 0.5+0.5, -1: three notches");
    Check(s_nLog >= 1 && s_aLog[0].uMsg == 0x020A && (short)HIWORD(s_aLog[0].wParam) == 120 &&
              (uint32_t)s_aLog[0].lParam == (uint32_t)MAKELPARAM(pt.x, pt.y),
          "WM_MOUSEWHEEL +120 at the screen point");
    Check(s_nLog >= 3 && (short)HIWORD(s_aLog[2].wParam) == -120, "WM_MOUSEWHEEL -120");
    Begin("mouse: X buttons");
    PushButton(SDL_BUTTON_X1, true, 10, 20);
    PushButton(SDL_BUTTON_X1, false, 10, 20);
    Drain();
    ExpectMsg(0x020B, 0x00010020, 0x0014000A, "WM_XBUTTONDOWN XBUTTON1, MK_XBUTTON1");

    Begin("mouse: capture and TrackMouseEvent");
    SetCapture(hWnd);
    Check(GetCapture() == hWnd, "GetCapture");
    PushMotion(-5.0f, 700.0f);
    Drain();
    ExpectMsg(0x0200, 0, (uint32_t)MAKELPARAM(-5, 700), "captured moves run outside the client");
    ReleaseCapture();
    struct {
        DWORD cbSize;
        DWORD dwFlags;
        HWND hwndTrack;
        DWORD dwHoverTime;
    } tTrack = {sizeof(tTrack), 2, hWnd, 0};
    TrackMouseEvent((struct tagTRACKMOUSEEVENT*)&tTrack);
    PushWindowEvent(SDL_EVENT_WINDOW_MOUSE_LEAVE);
    PushWindowEvent(SDL_EVENT_WINDOW_MOUSE_LEAVE);
    Drain();
    Check(Find(0x02A3) && !Find(0x02A3, (int)(Find(0x02A3) - s_aLog) + 1), "WM_MOUSELEAVE once");

    Begin("resize: the player resizes a WS_THICKFRAME window");
    SDL_SetWindowSize(pWindow, 800, 600);
    SDL_SyncWindow(pWindow);
    Drain();
    if (!Find(0x0005)) {
        PushWindowEvent(SDL_EVENT_WINDOW_RESIZED, 800, 600);  // a driver that does not report it
        Drain();
    }
    ExpectMsg(0x0005, 0, 0x02580320, "WM_SIZE 800x600");
    GetClientRect(hWnd, &rc);
    Check(rc.right == 800 && rc.bottom == 600, "the client follows");

    Begin("resize: SetWindowPos");
    SetWindowPos(hWnd, (HWND)(intptr_t)-2, 0, 0, 640, 480, 0x16);
    ExpectMsg(0x0005, 0, 0x01E00280, "WM_SIZE 640x480, sent");
    Drain();

    Begin("scaling: a window without WS_THICKFRAME keeps its client");
    SetWindowLongA(hWnd, -16, (LONG)(GetWindowLongA(hWnd, -16) & ~0x40000));
    SDL_SetWindowSize(pWindow, 1280, 960);
    SDL_SyncWindow(pWindow);
    Drain();
    PushWindowEvent(SDL_EVENT_WINDOW_RESIZED, 1280, 960);
    PushMotion(640.0f, 480.0f);
    Drain();
    Check(!Find(0x0005), "no WM_SIZE");
    int nWinW = 0, nWinH = 0;
    SDL_GetWindowSize(pWindow, &nWinW, &nWinH);
    if (nWinW == 1280 && nWinH == 960) {
        ExpectMsg(0x0200, 0, 0x00F00140, "the window's centre is the client's centre (320,240)");
        int nX, nY, nW, nH;
        Win32Posix_GetViewport(hWnd, &nX, &nY, &nW, &nH);
        float fDensity = SDL_GetWindowPixelDensity(pWindow);
        Check(nX == 0 && nY == 0 && nW == (int)(1280 * fDensity) && nH == (int)(960 * fDensity), "the viewport fills it");
    } else {
        printf("   (the driver kept the window at %dx%d; the scale check is skipped)\n", nWinW, nWinH);
    }
#if WIN32POSIX_TEST_KERNEL_STUBS
    Begin("scaling: sharp and integer viewports, and the mouse through them");
    SDL_SetWindowSize(pWindow, 1000, 700);
    SDL_SyncWindow(pWindow);
    Drain();
    SDL_GetWindowSize(pWindow, &nWinW, &nWinH);
    int nPixW = 0, nPixH = 0;
    SDL_GetWindowSizeInPixels(pWindow, &nPixW, &nPixH);
    if (nWinW == 1000 && nWinH == 700 && nPixW > 0 && nPixH > 0) {
        float fDensity = (float)nPixW / (float)nWinW;
        int nX, nY, nW, nH;
        s_nScaleMode = kWin32PosixScaleSharp;
        Win32Posix_GetViewport(hWnd, &nX, &nY, &nW, &nH);
        Check(nH == nPixH && nW == (int)(640.0f * (float)nPixH / 480.0f + 0.5f) && nX == (nPixW - nW) / 2 && nY == 0,
              "sharp: the aspect fit, the full height");
        int nMultiple = Win32Posix_ScaleMultiple(640, 480, nPixW, nPixH);
        Check(nMultiple == nPixH / 480, "the whole multiple that fits");
        s_nScaleMode = kWin32PosixScaleInteger;
        Win32Posix_GetViewport(hWnd, &nX, &nY, &nW, &nH);
        Check(nW == 640 * nMultiple && nH == 480 * nMultiple && nX == (nPixW - nW) / 2 && nY == (nPixH - nH) / 2,
              "integer: that multiple, centred");
        // The viewport's top-left pixel is the client's 0,0, its centre the client's centre.
        PushMotion(((float)nX + 0.5f) / fDensity, ((float)nY + 0.5f) / fDensity);
        Drain();
        ExpectMsg(0x0200, 0, 0x00000000, "integer: the viewport's corner is the client's 0,0");
        s_nLog = 0;
        PushMotion(((float)(nX + nW) - 0.5f) / fDensity, ((float)(nY + nH) - 0.5f) / fDensity);
        Drain();
        ExpectMsg(0x0200, 0, 0x01DF027F, "integer: the viewport's last pixel is the client's 639,479");
        s_nScaleMode = kWin32PosixScaleSmooth;
        Win32Posix_GetViewport(hWnd, &nX, &nY, &nW, &nH);
        Check(nH == nPixH && nX == (nPixW - nW) / 2, "smooth: the aspect fit");
        s_nScaleMode = kWin32PosixScaleSharp;
    } else {
        printf("   (the driver kept the window at %dx%d; the scale-mode check is skipped)\n", nWinW, nWinH);
    }
#endif
    Check(Win32Posix_ScaleMultiple(800, 600, 3840, 2160) == 3 && Win32Posix_ScaleMultiple(800, 600, 1600, 1200) == 2 &&
              Win32Posix_ScaleMultiple(800, 600, 640, 480) == 1 && Win32Posix_ScaleMultiple(0, 0, 10, 10) == 1,
          "the whole multiples of 800x600");
    SetWindowPos(hWnd, nullptr, 0, 0, 640, 480, 0x16);
    SDL_SetWindowSize(pWindow, 640, 480);
    SDL_SyncWindow(pWindow);
    Drain();

    Begin("focus");
    PushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST);
    PushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
    Drain();
    ExpectMsg(0x001C, 0, 0, "WM_ACTIVATEAPP FALSE");
    Check(Find(0x0008) && Find(0x001C, (int)(Find(0x001C) - s_aLog) + 1) &&
              Find(0x001C, (int)(Find(0x001C) - s_aLog) + 1)->wParam == 1,
          "WM_KILLFOCUS, then WM_ACTIVATEAPP TRUE");
    Check(Find(0x0007) != nullptr, "WM_SETFOCUS");
    Check(GetFocus() == hWnd && GetActiveWindow() == hWnd, "focus and activation are back");

    Begin("timers");
    SetTimer(hWnd, 7, 20, nullptr);
    MSG tMsg;
    Uint64 nStart = SDL_GetTicks();
    bool bTimer = false;
    while (!bTimer && SDL_GetTicks() - nStart < 2000) {
        if (GetMessageA(&tMsg, nullptr, 0, 0)) {
            bTimer = tMsg.message == 0x0113 && tMsg.wParam == 7;
            if (tMsg.message == 0x000F) {
                ValidateRect(tMsg.hwnd, nullptr);
            }
            DispatchMessageA(&tMsg);
        }
    }
    Check(bTimer, "WM_TIMER 7 through GetMessageA");
    KillTimer(hWnd, 7);

    Begin("SendMessageA from another thread");
    s_hSendTarget = hWnd;
    SDL_Thread* pThread = SDL_CreateThread(SendFromThread, "sender", nullptr);
    nStart = SDL_GetTicks();
    bool bPosted = false;
    while (!bPosted && SDL_GetTicks() - nStart < 2000) {
        if (GetMessageA(&tMsg, nullptr, 0, 0)) {
            bPosted = tMsg.message == 0x0401;
            DispatchMessageA(&tMsg);
        }
    }
    SDL_WaitThread(pThread, nullptr);
    Check(s_lSendResult == 42, "the owner thread delivered it and the result came back");
    Check(bPosted, "the posted message woke GetMessageA");

    Begin("window close: the close button");
    PushWindowEvent(SDL_EVENT_WINDOW_CLOSE_REQUESTED);
    Drain();
    Check(Find(0x0010) != nullptr, "WM_CLOSE");

    Begin("display");
    int nDesktopWidth = GetSystemMetrics(0), nDesktopHeight = GetSystemMetrics(1);
    printf("   screen %dx%d, caption %d, monitors %d\n", nDesktopWidth, nDesktopHeight, GetSystemMetrics(4),
           GetSystemMetrics(80));
    Check(nDesktopWidth > 0 && nDesktopHeight > 0 && GetSystemMetrics(4) == 0, "GetSystemMetrics");
    DEVMODEA tMode;
    memset(&tMode, 0, sizeof(tMode));
    int nModes = 0;
    bool b800 = false;
    while (EnumDisplaySettingsA(nullptr, (DWORD)nModes, &tMode)) {
        b800 |= tMode.dmPelsWidth == 800 && tMode.dmPelsHeight == 600;
        nModes++;
    }
    Check(nModes >= 3 && b800, "EnumDisplaySettingsA lists 800x600");
    memset(&tMode, 0, sizeof(tMode));
    tMode.dmSize = sizeof(tMode);
    tMode.dmFields = 0x40000 | 0x80000 | 0x100000;
    tMode.dmBitsPerPel = 32;
    tMode.dmPelsWidth = 800;
    tMode.dmPelsHeight = 600;
    Check(ChangeDisplaySettingsA(&tMode, 4) == 0, "ChangeDisplaySettingsA 800x600");
    Check(GetSystemMetrics(0) == 800 && GetSystemMetrics(1) == 600, "the screen is 800x600 now");
    HWND hFull = CreateWindowExA(0x40008, "Diablo II", "fullscreen", 0x80080000, 0, 0, 800, 600, nullptr, nullptr,
                                 nullptr, nullptr);
    ShowWindow(hFull, 1);
    SDL_Window* pFull = Win32Posix_GetSdlWindow(hFull);
    SDL_SyncWindow(pFull);
    Check(pFull && (SDL_GetWindowFlags(pFull) & SDL_WINDOW_FULLSCREEN), "a popup over the screen is fullscreen");
    Check(SDL_GetWindowFullscreenMode(pFull) == nullptr, "desktop fullscreen, no mode switch");
    GetClientRect(hFull, &rc);
    Check(rc.right == 800 && rc.bottom == 600, "its client stays 800x600");
    DestroyWindow(hFull);
    ChangeDisplaySettingsA(nullptr, 0);
    Check(GetSystemMetrics(0) == nDesktopWidth, "ChangeDisplaySettingsA(NULL) restores");
    Check(MessageBoxA(hWnd, "a test message", "Win32Posix", 0x24) == 6, "MessageBoxA's default button, headless");
    Drain();

    Begin("clipboard");
    if (OpenClipboard(hWnd)) {
        EmptyClipboard();
        HGLOBAL hMem = GlobalAlloc(0x2000, 8);
        strcpy((char*)GlobalLock(hMem), "caf\xE9");
        GlobalUnlock(hMem);
        Check(SetClipboardData(CF_TEXT, hMem) != nullptr, "SetClipboardData");
        CloseClipboard();
        GlobalFree(hMem);  // as SetClipboardText does, later
        char* szUtf8 = SDL_GetClipboardText();
        Check(szUtf8 && strcmp(szUtf8, "caf\xC3\xA9") == 0, "SDL holds it as UTF-8");
        SDL_free(szUtf8);
        Check(IsClipboardFormatAvailable(CF_TEXT), "IsClipboardFormatAvailable");
        OpenClipboard(hWnd);
        HANDLE hData = GetClipboardData(CF_TEXT);
        Check(hData && strcmp((char*)GlobalLock(hData), "caf\xE9") == 0, "GetClipboardData gives 1252 back");
        CloseClipboard();
    } else {
        Check(false, "OpenClipboard");
    }

    Begin("rectangles");
    RECT a = {0, 0, 10, 10}, b = {5, 5, 20, 20}, c;
    Check(IntersectRect(&c, &a, &b) && c.left == 5 && c.right == 10, "IntersectRect");
    Check(UnionRect(&c, &a, &b) && c.left == 0 && c.bottom == 20, "UnionRect");
    Check(PtInRect(&a, POINT{0, 0}) && !PtInRect(&a, POINT{10, 5}), "PtInRect: right edge outside");
    SetRect(&c, 1, 2, 3, 4);
    Check(c.left == 1 && c.bottom == 4, "SetRect");

    Begin("lifecycle: background, foreground, low memory");
    Win32Posix_SetLifecycleCallback(OnLifecycle);
    Check(!Win32Posix_InBackground(), "in front at the start");
    PushAppEvent(SDL_EVENT_WILL_ENTER_BACKGROUND);
    Check(s_nLifecycleCount == 1 && s_aLifecycle[0] == kWin32PosixLifecycleBackground,
          "the callback hears of the background when the event is pushed, before any pump");
    Check(Win32Posix_InBackground(), "drawing stops in the background");
    Drain();
    PushAppEvent(SDL_EVENT_DID_ENTER_FOREGROUND);
    Check(s_nLifecycleCount == 2 && s_aLifecycle[1] == kWin32PosixLifecycleForeground, "back in front");
    Check(!Win32Posix_InBackground(), "drawing goes on in front");
    PushAppEvent(SDL_EVENT_LOW_MEMORY);
    PushAppEvent(SDL_EVENT_TERMINATING);
    Check(s_nLifecycleCount == 4 && s_aLifecycle[2] == kWin32PosixLifecycleLowMemory &&
              s_aLifecycle[3] == kWin32PosixLifecycleTerminating,
          "low memory, then the end");
    Drain();
    Check(s_nLog == 0, "the lifecycle events post no window message");
    Win32Posix_SetLifecycleCallback(nullptr);

    Begin("quit: Win32Posix_QuitPending");
    while (PeekMessageA(&tMsg, nullptr, 0, 0, 1)) {
    }
    Check(!Win32Posix_QuitPending(), "nothing waiting: no quit");
    PostQuitMessage(3);
    Check(PeekMessageA(&tMsg, nullptr, 0x0201, 0x0201, 0) && tMsg.message == 0x0012,
          "a filtered peek hands out WM_QUIT");
    Check(Win32Posix_QuitPending(), "a posted WM_QUIT is a quit");
    Check(PeekMessageA(&tMsg, nullptr, 0, 0, 1) && tMsg.message == 0x0012 && tMsg.wParam == 3, "WM_QUIT taken");
    Check(!Win32Posix_QuitPending(), "taken: no quit");

    Begin("quit: DestroyWindow and GetMessageA");
    s_bCloseDestroys = true;
    PostMessageA(hWnd, 0x0010, 0, 0);
    Check(Win32Posix_QuitPending(), "a waiting WM_CLOSE is a quit, and stays queued");
    int nGot = 0;
    while (GetMessageA(&tMsg, nullptr, 0, 0)) {
        TranslateMessage(&tMsg);
        DispatchMessageA(&tMsg);
        if (++nGot > 1000) {
            break;
        }
    }
    Check(tMsg.message == 0x0012, "GetMessageA returns FALSE on WM_QUIT");
    Check(Find(0x0002) && Find(0x0082), "WM_DESTROY, WM_NCDESTROY");
    Check(!IsWindow(hWnd), "the handle is gone");
    Check(UnregisterClassA("Diablo II", nullptr), "UnregisterClassA");

    Begin("[Environment] in Win32Posix.ini: set unless the process has it");
    unsetenv("D2_TEST_FROM_INI");
    setenv("D2_TEST_KEPT", "process", 1);
    WritePrivateProfileStringA("Environment", "D2_TEST_FROM_INI", "on", POSIX_SettingsFile());
    WritePrivateProfileStringA("Environment", "D2_TEST_KEPT", "ini", POSIX_SettingsFile());
    Check(POSIX_ApplySettingsEnvironment() == 1, "one variable set");
    const char* szFromIni = getenv("D2_TEST_FROM_INI");
    Check(szFromIni && strcmp(szFromIni, "on") == 0, "D2_TEST_FROM_INI=on");
    const char* szKept = getenv("D2_TEST_KEPT");
    Check(szKept && strcmp(szKept, "process") == 0, "the process's own value wins");
    Check(POSIX_ApplySettingsEnvironment() == 0, "a second call sets nothing more");

    printf("%d checks, %d failed\n", s_nChecks, s_nFailures);
    return s_nFailures ? 1 : 0;
}

// ---- text input on demand (D2_POSIX_TEXT_INPUT=demand, iOS's behaviour) ----

static BOOL s_bTextField;
static BOOL TextFieldFocused(void) {
    return s_bTextField;
}

// Run as `d2_user_test --text-on-demand`, in a process of its own: the mode is read once.
static int RunTextOnDemandTests() {
    setenv("D2_POSIX_TEXT_INPUT", "demand", 1);
    Win32Posix_SetTextInputQuery(TextFieldFocused);
    WNDCLASSA tClass;
    memset(&tClass, 0, sizeof(tClass));
    tClass.lpfnWndProc = TestWndProc;
    tClass.lpszClassName = "Diablo II";
    Check(RegisterClassA(&tClass) != 0, "RegisterClassA");
    HWND hWnd = CreateWindowExA(0x40000, "Diablo II", "Diablo II", 0xCF0000, 0, 0, (int)kClientWidth,
                                (int)kClientHeight, nullptr, nullptr, nullptr, nullptr);
    Check(hWnd != nullptr, "CreateWindowExA");
    if (!hWnd) {
        return 1;
    }
    ShowWindow(hWnd, 1);
    SetFocus(hWnd);
    SDL_Window* pWindow = Win32Posix_GetSdlWindow(hWnd);
    s_nWindowId = pWindow ? SDL_GetWindowID(pWindow) : 0;
    Drain();

    Begin("text on demand: off while no text field has focus");
    Check(pWindow && !SDL_TextInputActive(pWindow), "a shown window starts without text input");

    Begin("text on demand: on while a text field has focus");
    s_bTextField = TRUE;
    Drain();
    Check(pWindow && SDL_TextInputActive(pWindow), "text input follows the query on the next pump");
    PushKey(SDL_SCANCODE_A, SDLK_A, true);
    PushText("a");
    PushKey(SDL_SCANCODE_A, SDLK_A, false);
    Drain();
    ExpectMsg(0x0102, 'a', 0x001E0001, "the character reaches the window");

    Begin("text on demand: focus lost and gained keeps it on");
    PushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST);
    PushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
    Drain();
    Check(pWindow && SDL_TextInputActive(pWindow), "still on while the text field has focus");

    Begin("text on demand: off when the text field loses focus");
    s_bTextField = FALSE;
    Drain();
    Check(pWindow && !SDL_TextInputActive(pWindow), "text input is off on the next pump");
    PushWindowEvent(SDL_EVENT_WINDOW_FOCUS_LOST);
    PushWindowEvent(SDL_EVENT_WINDOW_FOCUS_GAINED);
    Drain();
    Check(pWindow && !SDL_TextInputActive(pWindow), "focus gained does not turn it back on");
    PushKey(SDL_SCANCODE_I, SDLK_I, true);
    PushKey(SDL_SCANCODE_I, SDLK_I, false);
    Drain();
    ExpectMsg(0x0100, 'I', 0x00170001, "keys still arrive as WM_KEYDOWN (the game's hotkeys)");

    Win32Posix_SetTextInputQuery(nullptr);
    DestroyWindow(hWnd);
    Drain();
    printf("%d checks, %d failed\n", s_nChecks, s_nFailures);
    return s_nFailures ? 1 : 0;
}

// ---- touch (UserTouch.cpp; --touch, as on iOS with D2_POSIX_TOUCH=1) ----

static BOOL s_bOverUi;
static BOOL TouchOverUi(int nX, int nY, int nWidth, int nHeight) {
    (void)nX, (void)nY, (void)nWidth, (void)nHeight;
    return s_bOverUi;
}

static void PushFinger(SDL_EventType nType, SDL_FingerID nFinger, float fX, float fY) {
    SDL_Event e;
    SDL_zero(e);
    e.type = nType;
    e.tfinger.windowID = s_nWindowId;
    e.tfinger.touchID = 1;
    e.tfinger.fingerID = nFinger;
    e.tfinger.x = fX / (float)kClientWidth;
    e.tfinger.y = fY / (float)kClientHeight;
    SDL_PushEvent(&e);
}

static BOOL s_bInGame;
static BOOL InGame(void) {
    return s_bInGame;
}

static const Win32PosixTouchButton* FindButton(const Win32PosixTouchButton* p, int n, const char* szLabel) {
    for (int i = 0; i < n; i++) {
        if (strcmp(p[i].szLabel, szLabel) == 0) {
            return &p[i];
        }
    }
    return nullptr;
}

static int Count(UINT uMsg) {
    int n = 0;
    for (int i = 0; i < s_nLog; i++) {
        n += s_aLog[i].uMsg == uMsg;
    }
    return n;
}

// Each gesture starts after the double-tap window, so none is taken for the second of a pair.
static void BeginTouch(const char* szName) {
    SDL_Delay(450);
    Drain();
    Begin(szName);
}

static int RunTouchTests() {
    setenv("D2_POSIX_TOUCH", "1", 1);
    Win32Posix_SetTouchUiQuery(TouchOverUi);
    WNDCLASSA tClass;
    memset(&tClass, 0, sizeof(tClass));
    tClass.style = 0x0008;  // CS_DBLCLKS
    tClass.lpfnWndProc = TestWndProc;
    tClass.lpszClassName = "Diablo II";
    Check(RegisterClassA(&tClass) != 0, "RegisterClassA");
    HWND hWnd = CreateWindowExA(0x40000, "Diablo II", "Diablo II", 0xCF0000, 0, 0, (int)kClientWidth,
                                (int)kClientHeight, nullptr, nullptr, nullptr, nullptr);
    Check(hWnd != nullptr, "CreateWindowExA");
    if (!hWnd) {
        return 1;
    }
    ShowWindow(hWnd, 1);
    SetFocus(hWnd);
    SDL_Window* pWindow = Win32Posix_GetSdlWindow(hWnd);
    s_nWindowId = pWindow ? SDL_GetWindowID(pWindow) : 0;
    Drain();
    Check(Win32Posix_TouchEnabled(), "D2_POSIX_TOUCH=1 turns touch on");
    Check(!Win32Posix_TouchMode(), "not in touch mode before a finger");

    BeginTouch("touch: a tap on the world is a click there");
    PushFinger(SDL_EVENT_FINGER_DOWN, 1, 100, 50);
    PushFinger(SDL_EVENT_FINGER_UP, 1, 100, 50);
    Drain();
    ExpectMsg(0x0201, 0x0001, 0x00320064, "WM_LBUTTONDOWN (100,50)");
    ExpectMsg(0x0202, 0, 0x00320064, "WM_LBUTTONUP (100,50)");
    Check(Find(0x0200) && Find(0x0200) < Find(0x0201), "the cursor moves to the finger first");
    Check(Win32Posix_TouchMode(), "a finger turns touch mode on");

    BeginTouch("touch: a finger held on the world holds the button and follows");
    PushFinger(SDL_EVENT_FINGER_DOWN, 2, 300, 200);
    Drain();
    Check(Count(0x0201) == 0, "no press at once (it may be a two-finger tap)");
    SDL_Delay(120);
    Drain();
    ExpectMsg(0x0201, 0x0001, 0x00C8012C, "WM_LBUTTONDOWN after a moment");
    PushFinger(SDL_EVENT_FINGER_MOTION, 2, 400, 240);
    Drain();
    ExpectMsg(0x0200, 0x0001, 0x00F00190, "WM_MOUSEMOVE with MK_LBUTTON follows the finger");
    PushFinger(SDL_EVENT_FINGER_UP, 2, 400, 240);
    Drain();
    ExpectMsg(0x0202, 0, 0x00F00190, "WM_LBUTTONUP where the finger lifts");

    BeginTouch("touch: a drag on the world presses at once");
    PushFinger(SDL_EVENT_FINGER_DOWN, 3, 100, 300);
    PushFinger(SDL_EVENT_FINGER_MOTION, 3, 130, 300);
    Drain();
    ExpectMsg(0x0201, 0x0001, 0x012C0082, "WM_LBUTTONDOWN once the finger moves");
    PushFinger(SDL_EVENT_FINGER_CANCELED, 3, 130, 300);
    Drain();
    Check(Count(0x0202) == 1, "a cancelled finger still lets the button go");

    s_bOverUi = TRUE;
    BeginTouch("touch: a tap on the UI clicks on release");
    PushFinger(SDL_EVENT_FINGER_DOWN, 4, 500, 100);
    Drain();
    SDL_Delay(120);
    Drain();
    Check(Count(0x0201) == 0, "no press while the finger is down");
    PushFinger(SDL_EVENT_FINGER_UP, 4, 500, 100);
    Drain();
    ExpectMsg(0x0201, 0x0001, 0x006401F4, "WM_LBUTTONDOWN on release");
    ExpectMsg(0x0202, 0, 0x006401F4, "WM_LBUTTONUP");

    Begin("touch: a second tap close by is a double click");
    PushFinger(SDL_EVENT_FINGER_DOWN, 5, 505, 102);
    PushFinger(SDL_EVENT_FINGER_UP, 5, 505, 102);
    Drain();
    Check(Count(0x0203) == 1, "WM_LBUTTONDBLCLK");

    BeginTouch("touch: a finger held on the UI only hovers");
    PushFinger(SDL_EVENT_FINGER_DOWN, 6, 200, 100);
    Drain();
    SDL_Delay(400);
    Drain();
    PushFinger(SDL_EVENT_FINGER_UP, 6, 200, 100);
    Drain();
    Check(Count(0x0201) == 0 && Count(0x0202) == 0, "no click: the tooltip was the point");
    Check(Find(0x0200) != nullptr, "the cursor is there");

    BeginTouch("touch: a finger dragged on the UI moves the cursor without a click");
    PushFinger(SDL_EVENT_FINGER_DOWN, 7, 200, 200);
    PushFinger(SDL_EVENT_FINGER_MOTION, 7, 260, 200);
    PushFinger(SDL_EVENT_FINGER_UP, 7, 260, 200);
    Drain();
    Check(Count(0x0201) == 0, "no click");
    ExpectMsg(0x0200, 0, 0x00C80104, "WM_MOUSEMOVE (260,200) without a button");
    s_bOverUi = FALSE;

    BeginTouch("touch: a two-finger tap is a right click at the midpoint");
    PushFinger(SDL_EVENT_FINGER_DOWN, 8, 100, 100);
    PushFinger(SDL_EVENT_FINGER_DOWN, 9, 200, 140);
    PushFinger(SDL_EVENT_FINGER_UP, 8, 100, 100);
    PushFinger(SDL_EVENT_FINGER_UP, 9, 200, 140);
    Drain();
    Check(Count(0x0201) == 0, "no left click");
    ExpectMsg(0x0204, 0x0002, 0x00780096, "WM_RBUTTONDOWN (150,120)");
    ExpectMsg(0x0205, 0, 0x00780096, "WM_RBUTTONUP");

    BeginTouch("touch: two fingers that move do nothing (pinch is kept for later)");
    PushFinger(SDL_EVENT_FINGER_DOWN, 10, 100, 100);
    PushFinger(SDL_EVENT_FINGER_DOWN, 11, 200, 100);
    PushFinger(SDL_EVENT_FINGER_MOTION, 11, 300, 100);
    PushFinger(SDL_EVENT_FINGER_UP, 10, 100, 100);
    PushFinger(SDL_EVENT_FINGER_UP, 11, 300, 100);
    Drain();
    Check(Count(0x0201) == 0 && Count(0x0204) == 0, "no click of either button");

    BeginTouch("touch: SDL's mouse events from a finger are dropped");
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    e.button.windowID = s_nWindowId;
    e.button.which = SDL_TOUCH_MOUSEID;
    e.button.button = SDL_BUTTON_LEFT;
    e.button.down = true;
    SDL_PushEvent(&e);
    Drain();
    Check(Count(0x0201) == 0, "no WM_LBUTTONDOWN");
    Check(Win32Posix_TouchMode(), "and touch mode stays");

    Begin("touch: last input wins");
    PushMotion(10, 20);
    Drain();
    Check(!Win32Posix_TouchMode(), "a real mouse leaves touch mode");
    PushFinger(SDL_EVENT_FINGER_DOWN, 12, 10, 20);
    PushFinger(SDL_EVENT_FINGER_CANCELED, 12, 10, 20);
    Drain();
    Check(Win32Posix_TouchMode(), "a finger brings it back");
    PushKey(SDL_SCANCODE_I, SDLK_I, true);
    PushKey(SDL_SCANCODE_I, SDLK_I, false);
    Drain();
    Check(!Win32Posix_TouchMode(), "a hardware key leaves it");

    // ---- the on-screen buttons ----
    Begin("overlay: the layout on a phone keeps to the safe area, 44 points and up, no overlaps");
    Win32PosixTouchButton aLaid[32];
    for (int nHand = 0; nHand < 2; nHand++) {
        for (int nLarge = 0; nLarge < 2; nLarge++) {
            float fW = nLarge ? 1180 : 844, fH = nLarge ? 820 : 390, fInset = nLarge ? 0 : 47;
            int n = Win32Posix_TouchOverlayLayout(fW, fH, fInset, 0, fInset, nLarge ? 20 : 21, nLarge, nHand, aLaid, 32);
            Check(n == 22, "22 buttons: right skill, 8 hotbar, 4 belt, 5 panels, 4 menus");
            bool bInside = true, bBig = true, bApart = true;
            for (int i = 0; i < n; i++) {
                const Win32PosixTouchButton& b = aLaid[i];
                bInside &= b.fX >= fInset && b.fY >= 0 && b.fX + b.fW <= fW - fInset && b.fY + b.fH <= fH - (nLarge ? 20 : 21);
                bBig &= b.fW >= 44 && b.fH >= 44;
                for (int j = 0; j < i; j++) {
                    const Win32PosixTouchButton& c = aLaid[j];
                    bApart &= b.fX >= c.fX + c.fW || c.fX >= b.fX + b.fW || b.fY >= c.fY + c.fH || c.fY >= b.fY + b.fH;
                }
            }
            Check(bInside, "every button inside the safe area");
            Check(bBig, "every button at least 44 points");
            Check(bApart, "no two buttons overlap");
            Check((aLaid[0].nKind == kWin32PosixTouchRightSkill) && (nHand ? aLaid[0].fX < fW / 2 : aLaid[0].fX > fW / 2),
                  "the right-skill button sits on the hand's side");
        }
    }

    s_bInGame = TRUE;
    Win32Posix_SetTouchInGameQuery(InGame);
    BeginTouch("overlay: shown in a game in touch mode");
    PushFinger(SDL_EVENT_FINGER_DOWN, 20, 320, 240);
    PushFinger(SDL_EVENT_FINGER_CANCELED, 20, 320, 240);
    Drain();
    Win32PosixTouchButton aButtons[32];
    int nButtons = Win32Posix_TouchOverlayButtons(aButtons, 32);
    Check(nButtons == 22, "22 buttons to draw");
    const Win32PosixTouchButton* pF1 = FindButton(aButtons, nButtons, "F1");
    const Win32PosixTouchButton* pStand = FindButton(aButtons, nButtons, "Stand");
    const Win32PosixTouchButton* pRight = FindButton(aButtons, nButtons, "Right");
    Check(pF1 && pStand && pRight, "F1, Stand and Right are there");
    if (pF1 && pStand && pRight) {
        BeginTouch("overlay: a key button is the key, held while the finger is");
        PushFinger(SDL_EVENT_FINGER_DOWN, 21, pF1->fX + 5, pF1->fY + 5);
        Drain();
        ExpectMsg(0x0100, 0x70, 0x003B0001, "WM_KEYDOWN VK_F1");
        Check(Count(0x0201) == 0, "and no click on the game");
        PushFinger(SDL_EVENT_FINGER_UP, 21, pF1->fX + 5, pF1->fY + 5);
        Drain();
        ExpectMsg(0x0101, 0x70, 0xC03B0001, "WM_KEYUP VK_F1 when it lifts");

        BeginTouch("overlay: Stand toggles Shift");
        PushFinger(SDL_EVENT_FINGER_DOWN, 22, pStand->fX + 5, pStand->fY + 5);
        PushFinger(SDL_EVENT_FINGER_UP, 22, pStand->fX + 5, pStand->fY + 5);
        Drain();
        Check(GetKeyState(0x10) < 0, "Shift is down after a tap");
        PushFinger(SDL_EVENT_FINGER_DOWN, 23, pStand->fX + 5, pStand->fY + 5);
        PushFinger(SDL_EVENT_FINGER_UP, 23, pStand->fX + 5, pStand->fY + 5);
        Drain();
        Check(GetKeyState(0x10) >= 0, "and up after the next");

        BeginTouch("overlay: Right tapped arms the next touch as the right button");
        PushFinger(SDL_EVENT_FINGER_DOWN, 24, pRight->fX + 5, pRight->fY + 5);
        PushFinger(SDL_EVENT_FINGER_UP, 24, pRight->fX + 5, pRight->fY + 5);
        Drain();
        nButtons = Win32Posix_TouchOverlayButtons(aButtons, 32);
        Check(nButtons && (FindButton(aButtons, nButtons, "Right")->nKind & kWin32PosixTouchOn), "Right shows armed");
        PushFinger(SDL_EVENT_FINGER_DOWN, 25, 320, 240);
        PushFinger(SDL_EVENT_FINGER_UP, 25, 320, 240);
        Drain();
        ExpectMsg(0x0204, 0x0002, 0x00F00140, "WM_RBUTTONDOWN (320,240)");
        Check(Count(0x0201) == 0, "no left click");
        nButtons = Win32Posix_TouchOverlayButtons(aButtons, 32);
        Check(nButtons && !(FindButton(aButtons, nButtons, "Right")->nKind & kWin32PosixTouchOn), "used once, disarmed");

        BeginTouch("overlay: Right held while another finger taps");
        PushFinger(SDL_EVENT_FINGER_DOWN, 26, pRight->fX + 5, pRight->fY + 5);
        PushFinger(SDL_EVENT_FINGER_DOWN, 27, 200, 200);
        PushFinger(SDL_EVENT_FINGER_UP, 27, 200, 200);
        PushFinger(SDL_EVENT_FINGER_DOWN, 28, 260, 200);
        PushFinger(SDL_EVENT_FINGER_UP, 28, 260, 200);
        PushFinger(SDL_EVENT_FINGER_UP, 26, pRight->fX + 5, pRight->fY + 5);
        Drain();
        Check(Count(0x0204) == 1 && Count(0x0201) == 1, "the first tap is right, the next left");
        nButtons = Win32Posix_TouchOverlayButtons(aButtons, 32);
        Check(nButtons && !(FindButton(aButtons, nButtons, "Right")->nKind & kWin32PosixTouchOn), "not armed after");

        BeginTouch("overlay: a swipe up from Right is S");
        PushFinger(SDL_EVENT_FINGER_DOWN, 29, pRight->fX + 5, pRight->fY + 60);
        PushFinger(SDL_EVENT_FINGER_MOTION, 29, pRight->fX + 5, pRight->fY + 5);
        PushFinger(SDL_EVENT_FINGER_UP, 29, pRight->fX + 5, pRight->fY + 5);
        Drain();
        ExpectMsg(0x0100, 'S', 0x001F0001, "WM_KEYDOWN S");
        nButtons = Win32Posix_TouchOverlayButtons(aButtons, 32);
        Check(nButtons && !(FindButton(aButtons, nButtons, "Right")->nKind & kWin32PosixTouchOn), "and not armed");

        BeginTouch("overlay: hidden, it lets its toggles go");
        PushFinger(SDL_EVENT_FINGER_DOWN, 30, pStand->fX + 5, pStand->fY + 5);
        PushFinger(SDL_EVENT_FINGER_UP, 30, pStand->fX + 5, pStand->fY + 5);
        Drain();
        Check(GetKeyState(0x10) < 0, "Shift on");
        PushMotion(10, 10);
        Drain();
        Check(Win32Posix_TouchOverlayButtons(aButtons, 32) == 0, "a real mouse hides the buttons");
        Check(GetKeyState(0x10) >= 0, "and Shift is let go");
    }
    s_bInGame = FALSE;
    Win32Posix_SetTouchInGameQuery(nullptr);

    Begin("overlay: the settings are written to Win32Posix.ini with their defaults");
    char szValue[16] = "";
    GetPrivateProfileStringA("Touch", "Opacity", "", szValue, sizeof(szValue), POSIX_SettingsFile());
    Check(strcmp(szValue, "60") == 0, "[Touch] Opacity=60");
    GetPrivateProfileStringA("Touch", "LeftHanded", "", szValue, sizeof(szValue), POSIX_SettingsFile());
    Check(strcmp(szValue, "0") == 0, "[Touch] LeftHanded=0");

    Win32Posix_SetTouchUiQuery(nullptr);
    DestroyWindow(hWnd);
    Drain();
    printf("%d checks, %d failed\n", s_nChecks, s_nFailures);
    return s_nFailures ? 1 : 0;
}

// ---- gamepads (UserGamepad.cpp; --gamepad): an SDL virtual gamepad ----

static BOOL s_bPadInWorld;
static BOOL PadPlayer(int* pnX, int* pnY) {
    *pnX = 320, *pnY = 240;
    return s_bPadInWorld;
}
// The UI, as the game's query would say: from row 280 down (a tall control panel, in the test).
static BOOL PadOverUi(int nX, int nY, int nWidth, int nHeight) {
    (void)nX, (void)nWidth, (void)nHeight;
    return nY >= 280;
}

static POINT CursorClient(HWND hWnd) {
    POINT pt;
    GetCursorPos(&pt);
    ScreenToClient(hWnd, &pt);
    return pt;
}

// Pumps for about nMs, as the game's frames would.
static void PumpFor(int nMs) {
    for (int i = 0; i < nMs / 10; i++) {
        SDL_Delay(10);
        Drain();
    }
}

static int RunGamepadTests() {
    Win32Posix_SetGamepadPlayerQuery(PadPlayer);
    Win32Posix_SetTouchUiQuery(PadOverUi);
    WNDCLASSA tClass;
    memset(&tClass, 0, sizeof(tClass));
    tClass.lpfnWndProc = TestWndProc;
    tClass.lpszClassName = "Diablo II";
    Check(RegisterClassA(&tClass) != 0, "RegisterClassA");
    HWND hWnd = CreateWindowExA(0x40000, "Diablo II", "Diablo II", 0xCF0000, 0, 0, (int)kClientWidth,
                                (int)kClientHeight, nullptr, nullptr, nullptr, nullptr);
    Check(hWnd != nullptr, "CreateWindowExA");
    if (!hWnd) {
        return 1;
    }
    ShowWindow(hWnd, 1);
    SetFocus(hWnd);
    SDL_Window* pWindow = Win32Posix_GetSdlWindow(hWnd);
    s_nWindowId = pWindow ? SDL_GetWindowID(pWindow) : 0;
    Drain();

    Begin("gamepad: the values of [Gamepad]");
    int nKind = -1, nKey = -1;
    Check(Win32Posix_ParseGamepadAction("LeftClick", &nKind, &nKey) && nKind == kWin32PosixGamepadLeftClick,
          "LeftClick");
    Check(Win32Posix_ParseGamepadAction("rightclick", &nKind, &nKey) && nKind == kWin32PosixGamepadRightClick,
          "rightclick, any case");
    Check(Win32Posix_ParseGamepadAction("None", &nKind, &nKey) && nKind == kWin32PosixGamepadNone, "None");
    Check(Win32Posix_ParseGamepadAction("Esc", &nKind, &nKey) && nKind == kWin32PosixGamepadKey &&
              nKey == SDL_SCANCODE_ESCAPE,
          "Esc is Escape");
    Check(Win32Posix_ParseGamepadAction("Left Shift", &nKind, &nKey) && nKey == SDL_SCANCODE_LSHIFT,
          "SDL's name: Left Shift");
    Check(Win32Posix_ParseGamepadAction("F7", &nKind, &nKey) && nKey == SDL_SCANCODE_F7, "F7");
    Check(!Win32Posix_ParseGamepadAction("Jump", &nKind, &nKey), "an unknown name is refused");

    Begin("gamepad: a virtual pad is opened");
    SDL_VirtualJoystickDesc tDesc;
    SDL_INIT_INTERFACE(&tDesc);
    tDesc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    tDesc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    tDesc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    tDesc.axis_mask = (1u << SDL_GAMEPAD_AXIS_COUNT) - 1;
    tDesc.button_mask = (1u << SDL_GAMEPAD_BUTTON_COUNT) - 1;
    tDesc.name = "Win32Posix test pad";
    SDL_JoystickID nPad = SDL_AttachVirtualJoystick(&tDesc);
    Check(nPad != 0, "SDL_AttachVirtualJoystick");
    PumpFor(50);
    SDL_Gamepad* pPad = SDL_GetGamepadFromID(nPad);
    Check(pPad != nullptr, "the layer opened it on SDL_EVENT_GAMEPAD_ADDED");
    if (!pPad) {
        printf("%d checks, %d failed\n", s_nChecks, s_nFailures);
        return 1;
    }
    SDL_Joystick* pStick = SDL_GetGamepadJoystick(pPad);
    char szValue[32] = "";
    GetPrivateProfileStringA("Gamepad", "A", "", szValue, sizeof(szValue), POSIX_SettingsFile());
    Check(strcmp(szValue, "LeftClick") == 0, "[Gamepad] A=LeftClick written");
    GetPrivateProfileStringA("Gamepad", "RB", "", szValue, sizeof(szValue), POSIX_SettingsFile());
    Check(strcmp(szValue, "Left Alt") == 0, "[Gamepad] RB=Left Alt written");
    GetPrivateProfileStringA("Gamepad", "Deadzone", "", szValue, sizeof(szValue), POSIX_SettingsFile());
    Check(strcmp(szValue, "20") == 0, "[Gamepad] Deadzone=20 written");

    auto SetButton = [&](SDL_GamepadButton nButton, bool bDown) {
        SDL_SetJoystickVirtualButton(pStick, nButton, bDown);
        PumpFor(30);
    };
    auto SetAxis = [&](SDL_GamepadAxis nAxis, Sint16 nValue) { SDL_SetJoystickVirtualAxis(pStick, nAxis, nValue); };

    PushMotion(100, 100);
    Drain();
    Begin("gamepad: A is the left button at the cursor, held while A is");
    SetButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
    ExpectMsg(0x0201, 0x0001, 0x00640064, "WM_LBUTTONDOWN (100,100)");
    Check(Count(0x0202) == 0, "not let go while A is down");
    SetButton(SDL_GAMEPAD_BUTTON_SOUTH, false);
    ExpectMsg(0x0202, 0, 0x00640064, "WM_LBUTTONUP (100,100)");

    Begin("gamepad: Y is the I key");
    SetButton(SDL_GAMEPAD_BUTTON_NORTH, true);
    SetButton(SDL_GAMEPAD_BUTTON_NORTH, false);
    Check(Find(0x0100) && Find(0x0100)->wParam == 'I', "WM_KEYDOWN I");
    Check(Find(0x0101) && Find(0x0101)->wParam == 'I', "WM_KEYUP I");

    Begin("gamepad: LT holds Shift while pulled");
    SetAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 30000);
    PumpFor(30);
    Check(GetKeyState(0x10) < 0, "Shift down");
    SetAxis(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, -32768);  // a virtual pad's trigger is the whole axis
    PumpFor(30);
    Check(GetKeyState(0x10) >= 0, "Shift up");

    Begin("gamepad: RT is the right button");
    SetAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 32767);
    PumpFor(30);
    ExpectMsg(0x0204, 0x0002, 0x00640064, "WM_RBUTTONDOWN (100,100)");
    SetAxis(SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, -32768);
    PumpFor(30);
    ExpectMsg(0x0205, 0, 0x00640064, "WM_RBUTTONUP (100,100)");

    Begin("gamepad: the right stick moves the cursor");
    SetAxis(SDL_GAMEPAD_AXIS_RIGHTX, 32767);
    PumpFor(200);
    SetAxis(SDL_GAMEPAD_AXIS_RIGHTX, 0);
    PumpFor(30);
    POINT pt = CursorClient(hWnd);
    char sz[128];
    snprintf(sz, sizeof(sz), "right, not down: at (%d,%d)", (int)pt.x, (int)pt.y);
    Check(pt.x > 150 && pt.x < 639 && pt.y == 100, sz);
    Check(Count(0x0200) > 3, "a WM_MOUSEMOVE each frame");
    LONG nStopX = pt.x;
    PumpFor(100);
    Check(CursorClient(hWnd).x == nStopX, "it stops with the stick");
    SetAxis(SDL_GAMEPAD_AXIS_RIGHTX, 5000);  // inside the dead zone
    PumpFor(100);
    Check(CursorClient(hWnd).x == nStopX, "the dead zone does nothing");
    SetAxis(SDL_GAMEPAD_AXIS_RIGHTX, 0);

    Begin("gamepad: outside a game the left stick moves the cursor too");
    s_bPadInWorld = FALSE;
    SetAxis(SDL_GAMEPAD_AXIS_LEFTY, 32767);
    PumpFor(150);
    SetAxis(SDL_GAMEPAD_AXIS_LEFTY, 0);
    PumpFor(30);
    pt = CursorClient(hWnd);
    Check(pt.x == nStopX && pt.y > 120, "down");
    Check(Count(0x0201) == 0, "and clicks nothing");

    Begin("gamepad: in a game the left stick walks: the left button beside the player");
    s_bPadInWorld = TRUE;
    PushMotion(50, 60);
    Drain();
    SetAxis(SDL_GAMEPAD_AXIS_LEFTX, 32767);
    PumpFor(50);
    // 320 + 0.2 * 480 = 416, at the player's height.
    ExpectMsg(0x0201, 0x0001, 0x00F001A0, "WM_LBUTTONDOWN (416,240)");
    SetAxis(SDL_GAMEPAD_AXIS_LEFTX, 0);
    SetAxis(SDL_GAMEPAD_AXIS_LEFTY, -32767);
    PumpFor(50);
    ExpectMsg(0x0200, 0x0001, 0x00900140, "it turns: WM_MOUSEMOVE (320,144) with the button held");
    Check(Count(0x0201) == 1 && Count(0x0202) == 0, "one press for the whole walk");
    SetAxis(SDL_GAMEPAD_AXIS_LEFTY, 0);
    PumpFor(50);
    Check(Count(0x0202) == 1, "the stick let go: WM_LBUTTONUP");
    pt = CursorClient(hWnd);
    Check(pt.x == 50 && pt.y == 60, "and the cursor is back where it was");

    Begin("gamepad: a walk point on the UI is drawn in toward the player");
    SetAxis(SDL_GAMEPAD_AXIS_LEFTY, 32767);
    PumpFor(50);
    // 240 + 96 = 336 and 240 + 0.6 * 96 = 297 are on the UI (from row 280): 240 + 0.35 * 96 = 273.
    ExpectMsg(0x0201, 0x0001, 0x01110140, "WM_LBUTTONDOWN (320,273)");
    SetAxis(SDL_GAMEPAD_AXIS_LEFTY, 0);
    PumpFor(50);

    Begin("gamepad: a pad taken away lets go of what it held");
    SetButton(SDL_GAMEPAD_BUTTON_SOUTH, true);
    Check(Count(0x0201) == 1, "A down");
    SDL_DetachVirtualJoystick(nPad);
    PumpFor(50);
    Check(Count(0x0202) == 1, "WM_LBUTTONUP when it goes");

    Win32Posix_SetGamepadPlayerQuery(nullptr);
    Win32Posix_SetTouchUiQuery(nullptr);
    DestroyWindow(hWnd);
    Drain();
    printf("%d checks, %d failed\n", s_nChecks, s_nFailures);
    return s_nFailures ? 1 : 0;
}

// A real window: every message logged until it is closed.
static int RunLive() {
    WNDCLASSA tClass;
    memset(&tClass, 0, sizeof(tClass));
    tClass.style = 0x0008;
    tClass.lpfnWndProc = TestWndProc;
    tClass.lpszClassName = "Diablo II";
    tClass.hCursor = LoadCursorA(nullptr, MAKEINTRESOURCEA(0x7f00));
    RegisterClassA(&tClass);
    s_bCloseDestroys = true;
    HWND hWnd = CreateWindowExA(0x40000, "Diablo II", "Win32Posix: type, click, resize, close", 0xCF0000, 0, 0, 640,
                                480, nullptr, nullptr, nullptr, nullptr);
    ShowWindow(hWnd, 1);
    MSG tMsg;
    while (GetMessageA(&tMsg, nullptr, 0, 0)) {
        if (tMsg.message == 0x000F) {
            ValidateRect(tMsg.hwnd, nullptr);
            continue;
        }
        TranslateMessage(&tMsg);
        DispatchMessageA(&tMsg);
        s_nLog = 0;
    }
    return 0;
}

// <unistd.h> and the Win32 surface do not mix (fd_set): the one call needed, declared.
extern "C" char* mkdtemp(char* szTemplate);

int main(int argc, char** argv) {
    Win32Posix_SetWindowCreateFlags(0);  // no GL context is made here
    if (argc > 1 && strcmp(argv[1], "--live") == 0) {
        return RunLive();
    }
    s_bQuiet = argc > 1 && strcmp(argv[1], "--quiet") == 0;
    bool bTextOnDemand = argc > 1 && strcmp(argv[1], "--text-on-demand") == 0;
    bool bTouch = argc > 1 && strcmp(argv[1], "--touch") == 0;
    bool bGamepad = argc > 1 && strcmp(argv[1], "--gamepad") == 0;
    // The settings (Win32Posix.ini: Command as Ctrl, the window's place) in a directory of the
    // run's own, so the run neither reads nor writes the player's.
    char szInstall[] = "/tmp/d2_user_test.XXXXXX";
    if (!mkdtemp(szInstall)) {
        printf("FAIL mkdtemp\n");
        return 1;
    }
    setenv("D2_INSTALL_DIR", szInstall, 1);
    int nResult = bGamepad ? RunGamepadTests() : bTouch ? RunTouchTests() : bTextOnDemand ? RunTextOnDemandTests() : RunTests();
    char szIni[sizeof(szInstall) + 32];
    snprintf(szIni, sizeof(szIni), "%s/Win32Posix.ini", szInstall);
    remove(szIni);
    remove(szInstall);
    return nResult;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
