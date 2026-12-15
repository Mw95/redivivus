// Win32Posix: the user entry points (windows, messages, rectangles, the keyboard, the cursor,
// the clipboard) the shared game code calls, as the SDK declares them. Read through
// Win32Posix.h.
#pragma once

#if !defined(_WIN32) && D2_BACKEND_POSIX

// MessageBox styles and results.
#define MB_OKCANCEL 0x00000001
#define MB_YESNOCANCEL 0x00000003
#define MB_ICONHAND 0x00000010
#define MB_TASKMODAL 0x00002000
#define MB_SETFOREGROUND 0x00010000
#define MB_TOPMOST 0x00040000
#define IDCANCEL 2
#define IDNO 7

#ifndef LOWORD
#define LOWORD(l) ((WORD)(((DWORD_PTR)(l)) & 0xffff))
#endif
#ifndef HIWORD
#define HIWORD(l) ((WORD)((((DWORD_PTR)(l)) >> 16) & 0xffff))
#endif
#ifndef MAKELONG
#define MAKELONG(a, b) ((LONG)(((WORD)(((DWORD_PTR)(a)) & 0xffff)) | ((DWORD)((WORD)(((DWORD_PTR)(b)) & 0xffff))) << 16))
#endif
#ifndef MAKELPARAM
#define MAKELPARAM(l, h) ((LPARAM)(DWORD)MAKELONG(l, h))
#endif
#ifndef GET_WHEEL_DELTA_WPARAM
#define WHEEL_DELTA 120
#define GET_WHEEL_DELTA_WPARAM(wParam) ((short)HIWORD(wParam))
#endif
#ifndef CONTAINING_RECORD
#define CONTAINING_RECORD(address, type, field) ((type*)((char*)(address) - offsetof(type, field)))
#endif
#define WM_CLOSE 0x0010
#define WM_MOUSEMOVE 0x0200
#define HWND_NOTOPMOST ((HWND)(intptr_t)-2)
#define CS_OWNDC 0x0020
#define IMAGE_ICON 1
#define IDC_ARROW MAKEINTRESOURCEA(32512)
#define NULL_BRUSH 5
#define SPI_GETWORKAREA 0x0030

struct tagWNDCLASSA {
    UINT style;
    WNDPROC lpfnWndProc;
    int cbClsExtra;
    int cbWndExtra;
    HINSTANCE hInstance;
    HICON hIcon;
    HCURSOR hCursor;
    HBRUSH hbrBackground;
    LPCSTR lpszMenuName;
    LPCSTR lpszClassName;
};
typedef tagWNDCLASSA WNDCLASSA;
typedef tagWNDCLASSA WNDCLASS;

// ---- windows, messages and the device context ----
extern "C" int MessageBoxA(HWND hWnd, LPCSTR lpText, LPCSTR lpCaption, UINT uType);
void PostQuitMessage(int nExitCode);
BOOL PostMessageA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LRESULT SendMessageA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
int GetSystemMetrics(int nIndex);
BOOL SetWindowPos(HWND hWnd, HWND hWndInsertAfter, int X, int Y, int cx, int cy, UINT uFlags);
BOOL ShowWindow(HWND hWnd, int nCmdShow);
BOOL DestroyWindow(HWND hWnd);
HWND CreateWindowExA(DWORD dwExStyle, LPCSTR lpClassName, LPCSTR lpWindowName, DWORD dwStyle, int X, int Y,
                     int nWidth, int nHeight, HWND hWndParent, HMENU hMenu, HINSTANCE hInstance, LPVOID lpParam);
BOOL GetClientRect(HWND hWnd, LPRECT lpRect);
HDC GetDC(HWND hWnd);
int ReleaseDC(HWND hWnd, HDC hDC);

// ---- rectangles ----
BOOL CopyRect(LPRECT lprcDst, const RECT* lprcSrc);
BOOL IntersectRect(LPRECT lprcDst, const RECT* lprcSrc1, const RECT* lprcSrc2);
BOOL PtInRect(const RECT* lprc, POINT pt);
BOOL AdjustWindowRectEx(LPRECT lpRect, DWORD dwStyle, BOOL bMenu, DWORD dwExStyle);

// ---- the keyboard and the cursor ----
SHORT GetAsyncKeyState(int vKey);
BOOL GetCursorPos(LPPOINT lpPoint);
BOOL SetCursorPos(int X, int Y);
int ShowCursor(BOOL bShow);
HCURSOR LoadCursorA(HINSTANCE hInstance, LPCSTR lpCursorName);
#define LoadCursor LoadCursorA

// ---- windows ----
ATOM RegisterClassA(const WNDCLASSA* lpWndClass);
BOOL UnregisterClassA(LPCSTR lpClassName, HINSTANCE hInstance);
#define RegisterClass RegisterClassA
#define UnregisterClass UnregisterClassA
#define CreateWindowEx CreateWindowExA
LRESULT DefWindowProcA(HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
BOOL GetWindowRect(HWND hWnd, LPRECT lpRect);
HWND GetDesktopWindow(void);
BOOL UpdateWindow(HWND hWnd);
HWND SetFocus(HWND hWnd);
BOOL IsWindow(HWND hWnd);
BOOL IsWindowVisible(HWND hWnd);

BOOL IsIconic(HWND hWnd);
BOOL SetForegroundWindow(HWND hWnd);
HWND FindWindowA(LPCSTR lpClassName, LPCSTR lpWindowName);
BOOL GetWindowPlacement(HWND hWnd, struct tagWINDOWPLACEMENT* lpwndpl);
BOOL TrackMouseEvent(struct tagTRACKMOUSEEVENT* lpEventTrack);
BOOL SystemParametersInfoA(UINT uiAction, UINT uiParam, PVOID pvParam, UINT fWinIni);

// ---- monitors and the display mode ----
HMONITOR MonitorFromWindow(HWND hwnd, DWORD dwFlags);
BOOL GetMonitorInfoA(HMONITOR hMonitor, struct tagMONITORINFO* lpmi);
LONG ChangeDisplaySettingsA(DEVMODEA* lpDevMode, DWORD dwFlags);

// ---- GDI ----
HGDIOBJ GetStockObject(int i);
DWORD GdiSetBatchLimit(DWORD dw);

// ---- resources ----
#define MAKEINTRESOURCEA(i) ((LPSTR)(ULONG_PTR)((WORD)(i)))
HANDLE LoadImageA(HINSTANCE hInst, LPCSTR name, UINT type, int cx, int cy, UINT fuLoad);
HICON LoadIconA(HINSTANCE hInstance, LPCSTR lpIconName);

// ---- the clipboard ----
#define CF_TEXT 1
BOOL IsClipboardFormatAvailable(UINT format);
BOOL OpenClipboard(HWND hWndNewOwner);
BOOL CloseClipboard(void);
BOOL EmptyClipboard(void);
HANDLE GetClipboardData(UINT uFormat);
HANDLE SetClipboardData(UINT uFormat, HANDLE hMem);

// ---- the input method (imm.h): no POSIX IME, so no context and no candidates ----
#define GCS_COMPSTR 0x0008
#define GCS_RESULTSTR 0x0800
HKL GetKeyboardLayout(DWORD idThread);
HIMC ImmGetContext(HWND hWnd);
BOOL ImmReleaseContext(HWND hWnd, HIMC hIMC);
LONG ImmGetCompositionStringA(HIMC hIMC, DWORD dwIndex, LPVOID lpBuf, DWORD dwBufLen);
DWORD ImmGetCandidateListA(HIMC hIMC, DWORD deIndex, LPCANDIDATELIST lpCandList, DWORD dwBufLen);
DWORD ImmGetCandidateListCountA(HIMC hIMC, LPDWORD lpdwListCount);
BOOL ImmGetOpenStatus(HIMC hIMC);
BOOL ImmSetOpenStatus(HIMC hIMC, BOOL fOpen);
BOOL ImmGetConversionStatus(HIMC hIMC, LPDWORD lpfdwConversion, LPDWORD lpfdwSentence);
BOOL ImmSetConversionStatus(HIMC hIMC, DWORD fdwConversion, DWORD fdwSentence);
BOOL ImmSimulateHotKey(HWND hWnd, DWORD dwHotKeyID);
BOOL ImmIsIME(HKL hKL);

// ---- messages ----
#define PM_NOREMOVE 0x0000
#define PM_REMOVE 0x0001
BOOL PeekMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax, UINT wRemoveMsg);
BOOL GetMessageA(LPMSG lpMsg, HWND hWnd, UINT wMsgFilterMin, UINT wMsgFilterMax);
BOOL TranslateMessage(const MSG* lpMsg);
LRESULT DispatchMessageA(const MSG* lpMsg);
#define PostMessage PostMessageA

// ---- the rest of the layer's surface: not called by the game today, there for the shells,
// tools and renderers on top of it ----
typedef void (*TIMERPROC)(HWND, UINT, UINT_PTR, DWORD);
struct tagCREATESTRUCTA {
    LPVOID lpCreateParams;
    HINSTANCE hInstance;
    HMENU hMenu;
    HWND hwndParent;
    int cy;
    int cx;
    int y;
    int x;
    LONG style;
    LPCSTR lpszName;
    LPCSTR lpszClass;
    DWORD dwExStyle;
};
typedef tagCREATESTRUCTA CREATESTRUCTA;
WIN32POSIX_SIZE(CREATESTRUCTA, 0x30, 0x50);
struct tagPAINTSTRUCT {
    HDC hdc;
    BOOL fErase;
    RECT rcPaint;
    BOOL fRestore;
    BOOL fIncUpdate;
    BYTE rgbReserved[32];
};
typedef tagPAINTSTRUCT PAINTSTRUCT;
WIN32POSIX_SIZE(PAINTSTRUCT, 0x40, 0x48);

LRESULT CallWindowProcA(WNDPROC lpPrevWndFunc, HWND hWnd, UINT Msg, WPARAM wParam, LPARAM lParam);
LONG GetWindowLongA(HWND hWnd, int nIndex);
LONG SetWindowLongA(HWND hWnd, int nIndex, LONG dwNewLong);
LONG_PTR GetWindowLongPtrA(HWND hWnd, int nIndex);
LONG_PTR SetWindowLongPtrA(HWND hWnd, int nIndex, LONG_PTR dwNewLong);
BOOL SetWindowTextA(HWND hWnd, LPCSTR lpString);
int GetWindowTextA(HWND hWnd, LPSTR lpString, int nMaxCount);
HWND GetParent(HWND hWnd);
HWND GetFocus(void);
HWND GetActiveWindow(void);
HWND SetActiveWindow(HWND hWnd);
HWND GetForegroundWindow(void);
BOOL ScreenToClient(HWND hWnd, LPPOINT lpPoint);
BOOL ClientToScreen(HWND hWnd, LPPOINT lpPoint);
BOOL InvalidateRect(HWND hWnd, const RECT* lpRect, BOOL bErase);
BOOL ValidateRect(HWND hWnd, const RECT* lpRect);
HDC BeginPaint(HWND hWnd, PAINTSTRUCT* lpPaint);
BOOL EndPaint(HWND hWnd, const PAINTSTRUCT* lpPaint);
UINT_PTR SetTimer(HWND hWnd, UINT_PTR nIDEvent, UINT uElapse, TIMERPROC lpTimerFunc);
BOOL KillTimer(HWND hWnd, UINT_PTR uIDEvent);
HWND SetCapture(HWND hWnd);
BOOL ReleaseCapture(void);
HWND GetCapture(void);
BOOL ClipCursor(const RECT* lpRect);
BOOL GetClipCursor(LPRECT lpRect);
HCURSOR SetCursor(HCURSOR hCursor);
BOOL EnumDisplaySettingsA(LPCSTR lpszDeviceName, DWORD iModeNum, DEVMODEA* lpDevMode);
BOOL OffsetRect(LPRECT lprc, int dx, int dy);
BOOL InflateRect(LPRECT lprc, int dx, int dy);
BOOL SetRectEmpty(LPRECT lprc);
BOOL IsRectEmpty(const RECT* lprc);
BOOL EqualRect(const RECT* lprc1, const RECT* lprc2);
BOOL UnionRect(LPRECT lprcDst, const RECT* lprcSrc1, const RECT* lprcSrc2);

// ---- the SDL3 side, for the renderer and the shell ----
struct SDL_Window;
// The SDL window behind a top-level HWND, or NULL.
SDL_Window* Win32Posix_GetSdlWindow(HWND hWnd);
// Where the window's client area lands in its drawable, in pixels: the client keeps the
// size the game gave it and is scaled, aspect kept, into the window SDL has. Under
// kWin32PosixScaleInteger the scale is a whole number of pixels per client pixel (when the
// drawable holds the client at least once), black around it. The mouse maps through the
// same rectangle.
BOOL Win32Posix_GetViewport(HWND hWnd, int* pnX, int* pnY, int* pnWidth, int* pnHeight);
// How a renderer scales the game's picture into that rectangle.
//   sharp    nearest-neighbour to the largest whole multiple of the picture that fits, then
//            one linear pass to the rectangle: square pixels, all of the same width
//   integer  the whole multiple only (the rectangle is one), nearest-neighbour
//   smooth   one linear pass from the picture to the rectangle
// The setting is Scale in [Video] of Win32Posix.ini in the install directory; D2_SCALE in the
// environment and "-scale <name>" on the command line override it for a run. Sharp when
// none names a mode.
enum Win32PosixScale {
    kWin32PosixScaleSharp = 0,
    kWin32PosixScaleInteger = 1,
    kWin32PosixScaleSmooth = 2,
};
int Win32Posix_GetScaleMode(void);
// Makes nMode the scaling, now and on the next launch (Scale in Win32Posix.ini); FALSE for a
// mode that is none of the three, or when the .ini could not be written.
BOOL Win32Posix_SetScaleMode(int nMode);
// The largest whole multiple of a nWidth x nHeight picture that fits nViewWidth x
// nViewHeight, at least 1: the prescale of the sharp mode.
int Win32Posix_ScaleMultiple(int nWidth, int nHeight, int nViewWidth, int nViewHeight);

// Widescreen (docs/ios-port-plan.md, phase 4): the game's width at nHeight rows for the display's
// shape (its longer side over its shorter, the game being landscape; the safe area's when a window
// covers the display, as on iOS, since the picture is fitted there), even, 800 (640 at 480 rows) to 1600; 0 while
// widescreen is off. On with [Video] Wide=1 in Win32Posix.ini or D2_WIDE=1 (D2_WIDE=0 turns it
// off whatever the file says; D2_WIDE=16:9 uses that shape in place of the display's). The size
// is read once: a window that is resized keeps it and is letterboxed as before.
int Win32Posix_WideWidth(int nHeight);
// The rows of the widescreen mode: 600, laid out as 800x600; or 480 with the large layout, laid
// out as 640x480 (D2's own small layout), which makes the panels, the control panel, text and the
// world a quarter larger on the same screen. [Video] LargeUi=1 or D2_LARGE_UI=1 (0 turns it off).
// Read once, like the width.
int Win32Posix_WideHeight();
// High frame rate: the game draws at the display's rate and moves units smoothly between its
// 25 updates a second (D2Client Game/Smooth.cpp). [Video] HighFrameRate=1 in the settings file,
// or D2_HIGH_FPS=1 (D2_HIGH_FPS=0 turns it off).
bool Win32Posix_HighFrameRate();
// HD text (D2Gpu gpuText.cpp, with D2_GPU_DRAW=on): the TrueType or OpenType font D2Win's font
// slot nFontSlot (0 Font8 ... 13 FontInGameChat) is drawn with, as a POSIX path; false when that
// slot keeps D2's own font. D2_FONT=<file> names one font for every slot; else [Text] Font<slot>=
// and then [Text] Font= in the settings file. A relative path is relative to the install directory
// (the app's Documents folder on iOS); "0" turns a slot off.
bool Win32Posix_TextFont(int nFontSlot, char* szPath, int nSize);
// The size of HD text against D2's own letters (1: the same cap height): [Text] Scale= or
// D2_FONT_SCALE=, 0.25 to 4.
float Win32Posix_TextScale();
// HD asset packs (D2Gpu gpuHd.h): the folder of replacement pictures, D2_HD= or [HD] Pack= (HD
// by default; "0" none), and the folder D2_HD_DUMP= or [HD] Dump= writes the frames drawn to (none
// by default). Relative paths are relative to the install folder. An empty string: none.
void Win32Posix_HdFolders(char* szPack, int nPackSize, char* szDump, int nDumpSize);
// Post-processing on the GPU presenter (D2Gpu, post.frag): effects over the window's picture.
// Neutral values leave the picture as it is and skip the pass.
struct Win32PosixPost {
    float fSharpen;     // 0 to 2
    float fScanlines;   // 0 to 1
    float fMask;        // 0 to 1, the aperture grille
    float fVignette;    // 0 to 1
    float fBrightness;  // -0.5 to 0.5, added
    float fContrast;    // 0 to 3, 1 neutral
    float fSaturation;  // 0 to 3, 1 neutral
    float fGamma;       // 0.2 to 5, 1 neutral; above 1 brightens the darks
};
// The effects from D2_POST= or else the [Post] section of the settings file: Preset= (none, sharp,
// crt, vivid), then Sharpen=, Scanlines=, Mask=, Vignette=, Brightness=, Contrast=, Saturation=,
// Gamma= over it. D2_POST is the same as a comma list: "crt,vignette=0" or "sharpen=0.4"; "0" is
// none. Returns whether any effect is on.
bool Win32Posix_Post(Win32PosixPost* pPost);
// Parses one such list over *pPost (the D2_POST form); false on an unknown name.
bool Win32Posix_ParsePost(const char* szList, Win32PosixPost* pPost);
// The SDL_WindowFlags every later CreateWindowExA adds (SDL_WINDOW_OPENGL by default).
void Win32Posix_SetWindowCreateFlags(uint64_t nFlags);
// Relative mouse mode: the OS cursor is hidden and held, and WM_MOUSEMOVE carries a cursor
// the layer moves by the relative motion, kept inside the client area.
BOOL Win32Posix_SetRelativeMouse(HWND hWnd, BOOL bRelative);
// A close of the main window (Cmd-Q, its close button) or a WM_QUIT is waiting. A modal loop
// that takes no messages, as the video players' do, ends on it and leaves the message for
// the game's own loop, as Windows' does on WM_QUIT.
BOOL Win32Posix_QuitPending(void);
// The game's answer to "does a text field have focus?", asked on each pump. Where text input is
// on demand (iOS and iPadOS, where it raises the on-screen keyboard; D2_POSIX_TEXT_INPUT=demand
// elsewhere) it is on only while the answer is true; elsewhere the query is not asked. Null
// (the default) answers false.
void Win32Posix_SetTextInputQuery(BOOL (*pfnQuery)(void));
// The application's lifecycle, as iOS and iPadOS report it (a desktop sends at most the low-memory
// warning). The callback runs at once, on the thread the system reports on (the pumping one),
// before the system goes on: in the background the app may be ended without warning, so what
// must be kept is saved there.
enum {
    kWin32PosixLifecycleBackground = 1,   // going to the background (or covered: Control Centre)
    kWin32PosixLifecycleForeground = 2,   // back in front
    kWin32PosixLifecycleLowMemory = 3,    // free what can be loaded again
    kWin32PosixLifecycleTerminating = 4,  // the system is ending the app
};
void Win32Posix_SetLifecycleCallback(void (*pfnCallback)(int nEvent));
// In the background: a renderer presents nothing (an app in the background may not use the GPU).
BOOL Win32Posix_InBackground(void);

// Touch (UserTouch.cpp): on iOS and iPadOS, or with D2_POSIX_TOUCH=1, fingers become mouse
// messages. Where a finger lands decides what it does: on the world the left button goes down
// after a moment (or once the finger moves) and stays down while the finger does; on the game's UI a tap clicks on release and a
// held finger only moves the cursor (the tooltip). The query says whether the client point
// (nX, nY) of a client nWidth x nHeight is over the UI; null (the default) answers false.
void Win32Posix_SetTouchUiQuery(BOOL (*pfnQuery)(int nX, int nY, int nWidth, int nHeight));
BOOL Win32Posix_TouchEnabled(void);
// The last input was a finger (not a mouse, trackpad or hardware key): the cursor may be hidden
// and the on-screen buttons shown.
BOOL Win32Posix_TouchMode(void);

// The on-screen buttons of touch mode (UserOverlay.cpp): they show while touch mode is on and the
// query says a game is running (null, the default: never). Laid out in the window's points.
void Win32Posix_SetTouchInGameQuery(BOOL (*pfnQuery)(void));
void Win32Posix_SetTouchLeftHanded(BOOL bLeftHanded);  // the layout mirrored
// How strongly the buttons are drawn, 0.1 to 1 (the default 0.6).
void Win32Posix_SetTouchOverlayOpacity(float fOpacity);
float Win32Posix_TouchOverlayOpacity(void);
enum {
    kWin32PosixTouchKey = 1,         // a key, held while the finger is
    kWin32PosixTouchToggle = 2,      // a key held down and let go on alternate taps (Shift, Alt)
    kWin32PosixTouchRightSkill = 3,  // the next finger is the right button; swipe up for S
    kWin32PosixTouchKindMask = 0xFF,
    kWin32PosixTouchOn = 0x100,      // pressed, toggled on or armed (Win32Posix_TouchOverlayButtons)
};
typedef struct Win32PosixTouchButton {
    float fX, fY, fW, fH;  // points, from the window's top left
    const char* szLabel;
    int nKind;
} Win32PosixTouchButton;
// The buttons to draw now (none while hidden), with kWin32PosixTouchOn where it applies.
int Win32Posix_TouchOverlayButtons(Win32PosixTouchButton* pOut, int nMax);
// The layout for a window and safe area (insets, in points), for the tests.
int Win32Posix_TouchOverlayLayout(float fWidth, float fHeight, float fSafeLeft, float fSafeTop, float fSafeRight,
                                  float fSafeBottom, BOOL bLarge, BOOL bLeftHanded, Win32PosixTouchButton* pOut,
                                  int nMax);
// Gamepads (UserGamepad.cpp): SDL3's gamepads become the mouse and keys. The query gives the
// client point the player stands at while the left stick should walk (a game, no menu over it),
// and false otherwise, when that stick moves the cursor; null (the default) always answers false.
void Win32Posix_SetGamepadPlayerQuery(BOOL (*pfnQuery)(int* pnX, int* pnY));
// A [Gamepad] value of Win32Posix.ini: None, LeftClick, RightClick or a key's SDL name (or Esc,
// Shift, Alt, Ctrl, Enter); *pnKey is then its SDL_Scancode. False for anything else.
enum {
    kWin32PosixGamepadNone = 0,
    kWin32PosixGamepadKey = 1,
    kWin32PosixGamepadLeftClick = 2,
    kWin32PosixGamepadRightClick = 3,
};
bool Win32Posix_ParseGamepadAction(const char* szName, int* pnKind, int* pnKey);
// A screenshot the run's script (D2_POSIX_SCRIPT, UserScript.cpp) asks of the renderer: true,
// with the path, once for each "shot" step; the renderer saves the next frame it presents.
bool Win32Posix_TakeShotRequest(char* szPath, size_t nSize);
// The same for a "wshot" step: the whole window's drawable as presented, bars included.
bool Win32Posix_TakeWindowShotRequest(char* szPath, size_t nSize);

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
