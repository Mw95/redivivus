// Win32Posix: the on-screen buttons of touch mode (docs/ios-port-plan.md, phase 3). They belong to
// the platform layer, not to the game's UI: laid out in the window's points inside the safe area,
// hit before a finger reaches the game (UserTouch.cpp), and sending the keys a hardware keyboard
// would (OnSdlKey), so the game needs nothing new. They show while touch mode is on and the game
// says a game is running (Win32Posix_SetTouchInGameQuery), and not while the on-screen keyboard is up.
//
// Right-handed (mirrored for the left hand):
//   bottom right  the right-skill button; the hotbar F1 to F8 in two rows of four beside it
//   bottom left   the belt, 1 to 4
//   top left      I (inventory), C (character), T (skills), Q (quests), and Shift (stand still)
//   top right     Esc (menu), Tab (map), Enter (chat), and Alt (show items)
// A key button is held while the finger is; Shift and Alt toggle. The right-skill button makes
// the next finger on the game a right button: held while another finger taps, or tapped to arm
// it for the next touch (tapped again to disarm). A swipe up from it is S (the skill picker).
#include "Source/StormMac/Win32Posix/UserInternal.h"

#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "Source/StormMac/Win32Posix/Win32PosixShell.h"

namespace Win32Posix {

namespace {

constexpr float kSwipeUp = 40.0f;  // points up from the right-skill button that make a swipe

struct ButtonSpec {
    const char* szLabel;
    SDL_Scancode nKey;
    int nKind;
};

const ButtonSpec kBelt[4] = {
    {"1", SDL_SCANCODE_1, kWin32PosixTouchKey}, {"2", SDL_SCANCODE_2, kWin32PosixTouchKey},
    {"3", SDL_SCANCODE_3, kWin32PosixTouchKey}, {"4", SDL_SCANCODE_4, kWin32PosixTouchKey}};
const ButtonSpec kHotbar[8] = {
    {"F1", SDL_SCANCODE_F1, kWin32PosixTouchKey}, {"F2", SDL_SCANCODE_F2, kWin32PosixTouchKey},
    {"F3", SDL_SCANCODE_F3, kWin32PosixTouchKey}, {"F4", SDL_SCANCODE_F4, kWin32PosixTouchKey},
    {"F5", SDL_SCANCODE_F5, kWin32PosixTouchKey}, {"F6", SDL_SCANCODE_F6, kWin32PosixTouchKey},
    {"F7", SDL_SCANCODE_F7, kWin32PosixTouchKey}, {"F8", SDL_SCANCODE_F8, kWin32PosixTouchKey}};
const ButtonSpec kPanels[5] = {
    {"I", SDL_SCANCODE_I, kWin32PosixTouchKey}, {"C", SDL_SCANCODE_C, kWin32PosixTouchKey},
    {"T", SDL_SCANCODE_T, kWin32PosixTouchKey}, {"Q", SDL_SCANCODE_Q, kWin32PosixTouchKey},
    {"Stand", SDL_SCANCODE_LSHIFT, kWin32PosixTouchToggle}};
const ButtonSpec kMenus[4] = {
    {"Alt", SDL_SCANCODE_LALT, kWin32PosixTouchToggle}, {"Chat", SDL_SCANCODE_RETURN, kWin32PosixTouchKey},
    {"Map", SDL_SCANCODE_TAB, kWin32PosixTouchKey}, {"Esc", SDL_SCANCODE_ESCAPE, kWin32PosixTouchKey}};
const ButtonSpec kRightSkill = {"Right", SDL_SCANCODE_UNKNOWN, kWin32PosixTouchRightSkill};

struct Layout {
    float fLeft, fTop, fRight, fBottom;  // the safe area
    bool bLeftHanded;
    Win32PosixTouchButton* pOut;
    SDL_Scancode* pKeys;
    int nMax, nCount;

    // A button at x measured from the near edge (the right one, or the left one when mirrored for
    // the left hand) and y from the top.
    void Add(const ButtonSpec& tSpec, float fFromNear, float fY, float fW, float fH, bool bNearIsRight) {
        if (nCount >= nMax) {
            return;
        }
        bool bRightEdge = bNearIsRight != bLeftHanded;
        float fX = bRightEdge ? fRight - fFromNear - fW : fLeft + fFromNear;
        pOut[nCount] = {fX, fY, fW, fH, tSpec.szLabel, tSpec.nKind};
        if (pKeys) {
            pKeys[nCount] = tSpec.nKey;
        }
        nCount++;
    }
};

int LayOut(float fWidth, float fHeight, float fSafeLeft, float fSafeTop, float fSafeRight, float fSafeBottom,
           bool bLarge, bool bLeftHanded, Win32PosixTouchButton* pOut, SDL_Scancode* pKeys, int nMax) {
    // At least 44 points a button on a phone (Apple's smallest target); larger and more spread on
    // a tablet, where the thumbs reach less of the screen.
    const float fSize = bLarge ? 56.0f : 46.0f, fGap = bLarge ? 10.0f : 6.0f;
    const float fBig = bLarge ? 88.0f : 74.0f, fSmall = bLarge ? 48.0f : 44.0f;
    const float fMargin = bLarge ? 16.0f : 8.0f;
    Layout t = {fSafeLeft, fSafeTop, fWidth - fSafeRight, fHeight - fSafeBottom, bLeftHanded, pOut, pKeys, nMax, 0};
    // The right-skill button in the corner, the hotbar beside it.
    t.Add(kRightSkill, fMargin, t.fBottom - fMargin - fBig, fBig, fBig, true);
    for (int i = 0; i < 8; i++) {
        int nRow = i / 4, nColumn = 3 - i % 4;  // F1 farthest from the corner, F4 next to it
        float fFromNear = fMargin + fBig + fGap + nColumn * (fSize + fGap);
        float fY = t.fBottom - fMargin - (nRow == 0 ? fSize : 2 * fSize + fGap);
        t.Add(kHotbar[i], fFromNear, fY, fSize, fSize, true);
    }
    for (int i = 0; i < 4; i++) {
        t.Add(kBelt[i], fMargin + i * (fSize + fGap), t.fBottom - fMargin - fSize, fSize, fSize, false);
    }
    for (int i = 0; i < 5; i++) {
        t.Add(kPanels[i], fMargin + i * (fSmall + fGap), t.fTop + fMargin, fSmall, fSmall, false);
    }
    for (int i = 0; i < 4; i++) {
        t.Add(kMenus[i], fMargin + (3 - i) * (fSmall + fGap), t.fTop + fMargin, fSmall, fSmall, true);
    }
    return t.nCount;
}

bool Inside(const Win32PosixTouchButton& tButton, float fX, float fY) {
    return fX >= tButton.fX && fX < tButton.fX + tButton.fW && fY >= tButton.fY && fY < tButton.fY + tButton.fH;
}

void SendKey(SDL_WindowID nWindow, SDL_Scancode nKey, bool bDown) {
    SDL_KeyboardEvent tKey;
    SDL_zero(tKey);
    tKey.type = bDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    tKey.timestamp = SDL_GetTicksNS();
    tKey.windowID = nWindow;
    tKey.scancode = nKey;
    tKey.key = SDL_GetKeyFromScancode(nKey, SDL_KMOD_NONE, false);
    tKey.down = bDown;
    OnSdlKey(tKey);
}

// The player's settings, [Touch] in Win32Posix.ini (in the app's folder on iOS, so the Files app
// reaches it): LeftHanded=1 mirrors the layout, Opacity=10..100 (percent) is how strongly the
// buttons are drawn. Written with their defaults the first time, so the file shows them.
constexpr const char* kTouchSection = "Touch";

int ReadTouchSetting(const char* szKey, int nDefault) {
    char szValue[32];
    if (GetPrivateProfileStringA(kTouchSection, szKey, "", szValue, sizeof(szValue), POSIX_SettingsFile()) &&
        *szValue) {
        return atoi(szValue);
    }
    snprintf(szValue, sizeof(szValue), "%d", nDefault);
    WritePrivateProfileStringA(kTouchSection, szKey, szValue, POSIX_SettingsFile());
    return nDefault;
}

void ReadTouchSettings() {
    OverlayState& o = G().tOverlay;
    if (o.bSettingsRead) {
        return;
    }
    o.bSettingsRead = true;
    o.bLeftHanded = ReadTouchSetting("LeftHanded", o.bLeftHanded ? 1 : 0) != 0;
    int nPercent = ReadTouchSetting("Opacity", (int)lroundf((o.fOpacity > 0 ? o.fOpacity : kOverlayDefaultOpacity) * 100));
    o.fOpacity = nPercent < 10 ? 0.1f : nPercent > 100 ? 1.0f : (float)nPercent / 100.0f;
}

// The layout for the window as it is now, made again when its size or safe area changes.
void EnsureLayout(SDL_Window* pWindow) {
    ReadTouchSettings();
    OverlayState& o = G().tOverlay;
    int nWidth = 0, nHeight = 0;
    SDL_GetWindowSize(pWindow, &nWidth, &nHeight);
    SDL_Rect rcSafe = {0, 0, nWidth, nHeight};
    SDL_GetWindowSafeArea(pWindow, &rcSafe);
    if (o.nCount && nWidth == o.nWidth && nHeight == o.nHeight && SDL_RectsEqual(&rcSafe, &o.rcSafe) &&
        o.bLaidOutLeftHanded == o.bLeftHanded) {
        return;
    }
    o.nWidth = nWidth, o.nHeight = nHeight, o.rcSafe = rcSafe;
    o.bLaidOutLeftHanded = o.bLeftHanded;
    // A tablet: the shorter side is at least 600 points (every iPad; no iPhone comes close).
    bool bLarge = (nWidth < nHeight ? nWidth : nHeight) >= 600;
    o.nCount = LayOut((float)nWidth, (float)nHeight, (float)rcSafe.x, (float)rcSafe.y,
                      (float)(nWidth - rcSafe.x - rcSafe.w), (float)(nHeight - rcSafe.y - rcSafe.h), bLarge,
                      o.bLeftHanded, o.aButtons, o.aKeys, kOverlayMaxButtons);
    for (int i = 0; i < o.nCount; i++) {
        o.anFinger[i] = 0;
    }
}

// Lets every toggle go (Shift and Alt up): the overlay is hidden, so they would stay held.
void ReleaseToggles(SDL_WindowID nWindow) {
    OverlayState& o = G().tOverlay;
    for (int i = 0; i < o.nCount; i++) {
        if (o.abOn[i] && o.aButtons[i].nKind == kWin32PosixTouchToggle) {
            o.abOn[i] = false;
            SendKey(nWindow, o.aKeys[i], false);
        }
    }
}

}  // namespace

bool OverlayVisible() {
    State& g = G();
    if (!TouchEnabled() || !g.bTouchMode || !g.tOverlay.pfnInGameQuery || !g.tOverlay.pfnInGameQuery()) {
        return false;
    }
    return !(g.bTextInputOn && TextInputOnDemand());
}

bool OverlayFingerDown(const SDL_TouchFingerEvent& tFinger, float fX, float fY) {
    State& g = G();
    OverlayState& o = g.tOverlay;
    SDL_Window* pWindow = SDL_GetWindowFromID(tFinger.windowID);
    if (!pWindow || !OverlayVisible()) {
        return false;
    }
    EnsureLayout(pWindow);
    for (int i = 0; i < o.nCount; i++) {
        if (!Inside(o.aButtons[i], fX, fY)) {
            continue;
        }
        o.anFinger[i] = tFinger.fingerID;
        o.afDownY[i] = fY;
        o.nWindow = tFinger.windowID;
        switch (o.aButtons[i].nKind) {
        case kWin32PosixTouchKey:
            SendKey(tFinger.windowID, o.aKeys[i], true);
            break;
        case kWin32PosixTouchToggle:
            o.abOn[i] = !o.abOn[i];
            SendKey(tFinger.windowID, o.aKeys[i], o.abOn[i]);
            break;
        case kWin32PosixTouchRightSkill:
            o.bWasArmed = g.bTouchRightArmed;
            o.nRightUsesAtDown = g.nTouchRightUses;
            o.bSwiped = false;
            ArmTouchRight(true);
            break;
        default:
            break;
        }
        return true;
    }
    return false;
}

bool OverlayFingerMotion(const SDL_TouchFingerEvent& tFinger, float fY) {
    State& g = G();
    OverlayState& o = g.tOverlay;
    for (int i = 0; i < o.nCount; i++) {
        if (o.anFinger[i] != tFinger.fingerID || tFinger.fingerID == 0) {
            continue;
        }
        if (o.aButtons[i].nKind == kWin32PosixTouchRightSkill && !o.bSwiped && o.afDownY[i] - fY >= kSwipeUp) {
            // A swipe up: the skill picker, and the right button is not armed after all.
            o.bSwiped = true;
            ArmTouchRight(o.bWasArmed);
            SendKey(tFinger.windowID, SDL_SCANCODE_S, true);
            SendKey(tFinger.windowID, SDL_SCANCODE_S, false);
        }
        return true;
    }
    return false;
}

bool OverlayFingerUp(const SDL_TouchFingerEvent& tFinger) {
    State& g = G();
    OverlayState& o = g.tOverlay;
    for (int i = 0; i < o.nCount; i++) {
        if (o.anFinger[i] != tFinger.fingerID || tFinger.fingerID == 0) {
            continue;
        }
        o.anFinger[i] = 0;
        if (o.aButtons[i].nKind == kWin32PosixTouchKey) {
            SendKey(tFinger.windowID, o.aKeys[i], false);
        } else if (o.aButtons[i].nKind == kWin32PosixTouchRightSkill && !o.bSwiped) {
            if (g.nTouchRightUses != o.nRightUsesAtDown) {
                ArmTouchRight(false);  // held while another finger used it: done
            } else if (o.bWasArmed) {
                ArmTouchRight(false);  // tapped again: disarmed
            }  // else tapped: stays armed for the next touch
        }
        return true;
    }
    return false;
}

void UpdateOverlay() {
    State& g = G();
    OverlayState& o = g.tOverlay;
    bool bVisible = OverlayVisible();
    if (o.bWasVisible && !bVisible) {
        ReleaseToggles(o.nWindow);
        for (int i = 0; i < o.nCount; i++) {
            if (o.anFinger[i] && o.aButtons[i].nKind == kWin32PosixTouchKey) {
                SendKey(o.nWindow, o.aKeys[i], false);
            }
            o.anFinger[i] = 0;
        }
        ArmTouchRight(false);
    }
    o.bWasVisible = bVisible;
}

}  // namespace Win32Posix

using namespace Win32Posix;

void Win32Posix_SetTouchInGameQuery(BOOL (*pfnQuery)(void)) {
    G().tOverlay.pfnInGameQuery = pfnQuery;
}

void Win32Posix_SetTouchLeftHanded(BOOL bLeftHanded) {
    G().tOverlay.bLeftHanded = bLeftHanded != FALSE;
}

void Win32Posix_SetTouchOverlayOpacity(float fOpacity) {
    G().tOverlay.fOpacity = fOpacity < 0.1f ? 0.1f : fOpacity > 1.0f ? 1.0f : fOpacity;
}

float Win32Posix_TouchOverlayOpacity(void) {
    ReadTouchSettings();
    float fOpacity = G().tOverlay.fOpacity;
    return fOpacity > 0.0f ? fOpacity : kOverlayDefaultOpacity;
}

int Win32Posix_TouchOverlayLayout(float fWidth, float fHeight, float fSafeLeft, float fSafeTop, float fSafeRight,
                                  float fSafeBottom, BOOL bLarge, BOOL bLeftHanded, Win32PosixTouchButton* pOut,
                                  int nMax) {
    return LayOut(fWidth, fHeight, fSafeLeft, fSafeTop, fSafeRight, fSafeBottom, bLarge != FALSE,
                  bLeftHanded != FALSE, pOut, nullptr, nMax);
}

int Win32Posix_TouchOverlayButtons(Win32PosixTouchButton* pOut, int nMax) {
    State& g = G();
    OverlayState& o = g.tOverlay;
    if (!OverlayVisible()) {
        return 0;
    }
    HWND hMain = MainWindow();
    Wnd* pWnd = WndFromHandle(hMain);
    if (!pWnd || !pWnd->pSdlWindow) {
        return 0;
    }
    EnsureLayout(pWnd->pSdlWindow);
    int nCount = o.nCount < nMax ? o.nCount : nMax;
    for (int i = 0; i < nCount; i++) {
        pOut[i] = o.aButtons[i];
        bool bOn = o.abOn[i] || o.anFinger[i] != 0;
        if (o.aButtons[i].nKind == kWin32PosixTouchRightSkill) {
            bOn = g.bTouchRightArmed;
        }
        pOut[i].nKind |= bOn ? kWin32PosixTouchOn : 0;
    }
    return nCount;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
