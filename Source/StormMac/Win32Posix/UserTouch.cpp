// Win32Posix: touch input (docs/ios-port-plan.md, phase 3). SDL's finger events become the mouse
// messages the game already reads, so the game needs no touch code of its own. SDL's own
// touch-to-mouse events are turned off while this is on (EnsureSdl): the mapping is ours.
//
// One finger is the left button (the right one after the right-skill button arms it, ArmTouchRight).
// What it does depends on where it lands, as the game's query says (Win32Posix_SetTouchUiQuery):
//   on the world  - the button goes down after kWorldHoldMs or once the finger moves, and is
//                   held while the finger stays: a tap is a click (walk, attack, pick up, talk),
//                   a hold or a drag keeps walking or attacking toward the finger;
//   on the UI     - (a panel, a menu, the control panel, any screen outside a game) a tap is a
//                   click on release; a finger held past kUiHoverMs, or moved, only moves the
//                   cursor, so the game shows the tooltip under it, and lifting it clicks nothing.
// A second finger that lands before the first has pressed makes a two-finger tap: lifted soon
// and without moving, it is a right click at the midpoint (use, equip, sell). Moving two fingers
// does nothing yet (pinch is kept for a zoom setting).
//
// Last input wins: a finger turns touch mode on (Win32Posix_TouchMode), a real mouse or trackpad
// event or a hardware key turns it off. The on-screen buttons show only in touch mode.
//
// On by default on iOS and iPadOS; D2_POSIX_TOUCH=1 turns it on elsewhere (a touch screen, or the
// tests), D2_POSIX_TOUCH=0 off.
#include "Source/StormMac/Win32Posix/UserInternal.h"

#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace Win32Posix {

namespace {

constexpr uint64_t kWorldHoldMs = 90;      // a finger on the world presses after this
constexpr uint64_t kUiHoverMs = 350;       // a finger on the UI held this long only hovers
constexpr uint64_t kTwoFingerTapMs = 350;  // a two-finger tap is lifted within this
constexpr uint64_t kDoubleTapMs = 400;     // a second tap within this is a double click
constexpr float kSlop = 10.0f;             // points a finger may move and still tap
constexpr float kDoubleTapSlop = 24.0f;

float Distance(float fX0, float fY0, float fX1, float fY1) {
    return hypotf(fX1 - fX0, fY1 - fY0);
}

// The finger's point in the window's points (SDL gives 0..1 of the window).
void FingerPoint(const SDL_TouchFingerEvent& tFinger, float* pfX, float* pfY) {
    int nWidth = 0, nHeight = 0;
    if (SDL_Window* pWindow = SDL_GetWindowFromID(tFinger.windowID)) {
        SDL_GetWindowSize(pWindow, &nWidth, &nHeight);
    }
    *pfX = tFinger.x * (float)nWidth;
    *pfY = tFinger.y * (float)nHeight;
}

void MoveTo(SDL_WindowID nWindow, float fX, float fY) {
    SDL_MouseMotionEvent tMotion;
    SDL_zero(tMotion);
    tMotion.type = SDL_EVENT_MOUSE_MOTION;
    tMotion.timestamp = SDL_GetTicksNS();
    tMotion.windowID = nWindow;
    tMotion.which = SDL_TOUCH_MOUSEID;
    tMotion.x = fX;
    tMotion.y = fY;
    OnSdlMouseMotion(tMotion);
}

void Button(SDL_WindowID nWindow, bool bRight, bool bDown, float fX, float fY, Uint8 nClicks) {
    SDL_MouseButtonEvent tButton;
    SDL_zero(tButton);
    tButton.type = bDown ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    tButton.timestamp = SDL_GetTicksNS();
    tButton.windowID = nWindow;
    tButton.which = SDL_TOUCH_MOUSEID;
    tButton.button = bRight ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
    tButton.down = bDown;
    tButton.clicks = nClicks;
    tButton.x = fX;
    tButton.y = fY;
    OnSdlMouseButton(tButton);
}

// Asks the game whether the cursor (just moved to the finger) is over its UI.
bool CursorOverUi(SDL_WindowID nWindow) {
    State& g = G();
    if (!g.pfnTouchUiQuery) {
        return false;
    }
    HWND hWnd = WndFromSdlId(nWindow);
    Wnd* pWnd = WndFromHandle(hWnd ? hWnd : MainWindow());
    if (!pWnd) {
        return false;
    }
    POINT ptOrigin;
    ClientOrigin(pWnd, &ptOrigin);
    return g.pfnTouchUiQuery(g.ptCursor.x - ptOrigin.x, g.ptCursor.y - ptOrigin.y, pWnd->nClientWidth,
                             pWnd->nClientHeight) != FALSE;
}

// A press: a double click when it follows the last tap closely.
void Press(TouchState& t) {
    uint64_t nNow = SDL_GetTicks();
    Uint8 nClicks = 1;
    if (t.nLastTapAt && nNow - t.nLastTapAt <= kDoubleTapMs && t.bLastTapRight == t.bRight &&
        Distance(t.fLastTapX, t.fLastTapY, t.fX, t.fY) <= kDoubleTapSlop) {
        nClicks = 2;
    }
    Button(t.nWindow, t.bRight, true, t.fX, t.fY, nClicks);
    t.nPhase = TouchState::kHeld;
}

void Release(TouchState& t, bool bTap) {
    Button(t.nWindow, t.bRight, false, t.fX, t.fY, 1);
    if (bTap) {
        t.nLastTapAt = SDL_GetTicks();
        t.fLastTapX = t.fX;
        t.fLastTapY = t.fY;
        t.bLastTapRight = t.bRight;
    } else {
        t.nLastTapAt = 0;
    }
}

void FingerDown(const SDL_TouchFingerEvent& tFinger) {
    State& g = G();
    TouchState& t = g.tTouch;
    float fX, fY;
    FingerPoint(tFinger, &fX, &fY);
    t.nFingers++;
    if (t.nPhase == TouchState::kIdle) {
        t.nPrimary = tFinger.fingerID;
        t.nWindow = tFinger.windowID;
        t.fX = t.fStartX = fX;
        t.fY = t.fStartY = fY;
        t.nDownAt = SDL_GetTicks();
        t.bRight = g.bTouchRightArmed;
        if (t.bRight) {
            g.bTouchRightArmed = false;
            g.nTouchRightUses++;
        }
        MoveTo(t.nWindow, fX, fY);
        t.bOverUi = CursorOverUi(t.nWindow);
        t.nPhase = TouchState::kPending;
    } else if (t.nPhase == TouchState::kPending && t.nFingers == 2) {
        t.nSecond = tFinger.fingerID;
        t.fSecondX = t.fSecondStartX = fX;
        t.fSecondY = t.fSecondStartY = fY;
        t.nSecondDownAt = SDL_GetTicks();
        t.nPhase = TouchState::kTwoFinger;
    } else if (t.nPhase == TouchState::kTwoFinger) {
        t.nPhase = TouchState::kDone;  // three fingers: nothing
    }
}

void FingerMotion(const SDL_TouchFingerEvent& tFinger) {
    TouchState& t = G().tTouch;
    float fX, fY;
    FingerPoint(tFinger, &fX, &fY);
    if (t.nPhase == TouchState::kTwoFinger) {
        if (tFinger.fingerID == t.nPrimary) {
            t.fX = fX, t.fY = fY;
        } else if (tFinger.fingerID == t.nSecond) {
            t.fSecondX = fX, t.fSecondY = fY;
        }
        if (Distance(t.fStartX, t.fStartY, t.fX, t.fY) > kSlop ||
            Distance(t.fSecondStartX, t.fSecondStartY, t.fSecondX, t.fSecondY) > kSlop) {
            t.nPhase = TouchState::kDone;  // a pinch or a two-finger drag: kept for later
        }
        return;
    }
    if (tFinger.fingerID != t.nPrimary) {
        return;
    }
    t.fX = fX, t.fY = fY;
    switch (t.nPhase) {
    case TouchState::kPending:
        if (Distance(t.fStartX, t.fStartY, fX, fY) <= kSlop) {
            return;  // still a tap: the cursor stays where the finger landed
        }
        MoveTo(t.nWindow, fX, fY);
        if (t.bOverUi) {
            t.nPhase = TouchState::kHover;
        } else {
            Press(t);
        }
        return;
    case TouchState::kHeld:
    case TouchState::kHover:
        MoveTo(t.nWindow, fX, fY);
        return;
    default:
        return;
    }
}

void FingerUp(const SDL_TouchFingerEvent& tFinger, bool bCanceled) {
    TouchState& t = G().tTouch;
    if (t.nFingers > 0) {
        t.nFingers--;
    }
    if (t.nPhase == TouchState::kTwoFinger) {
        if (!bCanceled && SDL_GetTicks() - t.nSecondDownAt <= kTwoFingerTapMs) {
            // The right click at the midpoint, whatever the right-skill button said.
            t.fX = (t.fX + t.fSecondX) * 0.5f;
            t.fY = (t.fY + t.fSecondY) * 0.5f;
            t.bRight = true;
            MoveTo(t.nWindow, t.fX, t.fY);
            Press(t);
            Release(t, true);
        }
        t.nPhase = TouchState::kDone;
    } else if (tFinger.fingerID == t.nPrimary) {
        switch (t.nPhase) {
        case TouchState::kPending:
            if (!bCanceled) {
                Press(t);
                Release(t, true);
            }
            break;
        case TouchState::kHeld:
            Release(t, false);
            break;
        default:
            break;
        }
        t.nPhase = TouchState::kDone;
    }
    if (t.nFingers == 0) {
        t.nPhase = TouchState::kIdle;
    }
}

}  // namespace

bool TouchEnabled() {
    State& g = G();
    if (g.nTouchEnabled < 0) {
        const char* szTouch = getenv("D2_POSIX_TOUCH");
#if D2_OS_MOBILE
        g.nTouchEnabled = !(szTouch && !strcmp(szTouch, "0"));
#else
        g.nTouchEnabled = szTouch && !strcmp(szTouch, "1");
#endif
        if (g.nTouchEnabled) {
            fprintf(stderr, "Win32Posix: touch input on: fingers become the mouse\n");
        }
    }
    return g.nTouchEnabled != 0;
}

void OnSdlFinger(const SDL_TouchFingerEvent& tFinger) {
    State& g = G();
    if (!TouchEnabled()) {
        return;
    }
    // The on-screen buttons first: a finger that lands on one is theirs until it lifts.
    float fX, fY;
    FingerPoint(tFinger, &fX, &fY);
    switch (tFinger.type) {
    case SDL_EVENT_FINGER_DOWN:
        g.bTouchMode = true;
        if (!OverlayFingerDown(tFinger, fX, fY)) {
            FingerDown(tFinger);
        }
        break;
    case SDL_EVENT_FINGER_MOTION:
        if (!OverlayFingerMotion(tFinger, fY)) {
            FingerMotion(tFinger);
        }
        break;
    case SDL_EVENT_FINGER_UP:
        if (!OverlayFingerUp(tFinger)) {
            FingerUp(tFinger, false);
        }
        break;
    case SDL_EVENT_FINGER_CANCELED:
        if (!OverlayFingerUp(tFinger)) {
            FingerUp(tFinger, true);
        }
        break;
    default:
        break;
    }
}

// A real mouse, trackpad or hardware key: desktop behaviour until the next finger.
void LeaveTouchMode() {
    G().bTouchMode = false;
}

void UpdateTouch() {
    UpdateOverlay();
    TouchState& t = G().tTouch;
    if (t.nPhase != TouchState::kPending) {
        return;
    }
    uint64_t nAge = SDL_GetTicks() - t.nDownAt;
    if (t.bOverUi) {
        if (nAge >= kUiHoverMs) {
            t.nPhase = TouchState::kHover;
        }
    } else if (nAge >= kWorldHoldMs) {
        Press(t);
    }
}

Sint32 TouchWait() {
    const TouchState& t = G().tTouch;
    if (t.nPhase != TouchState::kPending) {
        return -1;
    }
    uint64_t nDue = t.nDownAt + (t.bOverUi ? kUiHoverMs : kWorldHoldMs);
    uint64_t nNow = SDL_GetTicks();
    return nDue <= nNow ? 0 : (Sint32)(nDue - nNow);
}

void ArmTouchRight(bool bArmed) {
    G().bTouchRightArmed = bArmed;
}

}  // namespace Win32Posix

using namespace Win32Posix;

void Win32Posix_SetTouchUiQuery(BOOL (*pfnQuery)(int nX, int nY, int nWidth, int nHeight)) {
    G().pfnTouchUiQuery = pfnQuery;
}

BOOL Win32Posix_TouchEnabled(void) {
    return TouchEnabled() ? TRUE : FALSE;
}

BOOL Win32Posix_TouchMode(void) {
    return G().bTouchMode ? TRUE : FALSE;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
