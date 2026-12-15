// Win32Posix: gamepads (SDL3's gamepad API: Xbox, PlayStation, Switch Pro, MFi and the many SDL
// maps). Like touch (UserTouch.cpp), the pad becomes the mouse and keyboard messages the game
// already reads, so the game needs no gamepad code of its own.
//
//   the right stick  moves the cursor, faster the further it is pushed;
//   the left stick   in a game, walks: the left button is held at a point beside the player in the
//                    stick's direction, as a held mouse button walks toward the cursor, and the
//                    cursor goes back where it was when the stick is let go. Outside a game, and
//                    over a menu that covers the game (the game's query says so), it moves the
//                    cursor as the right stick does;
//   the buttons      a click or a key each, held while the button is. The defaults, by the Xbox
//                    names (on a PlayStation pad Cross is A, Circle B, Square X, Triangle Y):
//                      A  left click          B  Esc              X  right click     Y  I (inventory)
//                      LB S (skill list)      RB Alt (labels)     LT Shift (stand)   RT right click
//                      Back Tab (map)         Start Esc           L3 C (character)   R3 T (skills)
//                      d-pad up, right, down, left: the belt's 1, 2, 3, 4       Misc (Share): W
//
// [Gamepad] in Win32Posix.ini changes them: a button's name (as above, L3 is LeftStick, R3
// RightStick) = LeftClick, RightClick, None or a key as SDL names it (Escape, Tab, Left Shift,
// F1, Q, ...; Esc, Shift, Alt, Ctrl and Enter too). CursorSpeed (percent, 100) and Deadzone
// (percent of the stick's travel, 20) tune the sticks; Enabled=0 leaves gamepads alone. The
// defaults are written the first time, so the file shows them.
//
// Last input wins, as with touch: the pad leaves touch mode (the on-screen buttons go). Several
// pads may be connected; they act as one. D2_POSIX_GAMEPAD=0 turns gamepads off for the run.
#include "Source/StormMac/Win32Posix/UserInternal.h"

#if !defined(_WIN32) && D2_BACKEND_POSIX

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Source/StormMac/Win32Posix/Win32PosixShell.h"

namespace Win32Posix {

namespace {

constexpr const char* kSection = "Gamepad";
constexpr float kPressTrigger = 0.5f, kReleaseTrigger = 0.3f;  // a trigger as a button
constexpr float kCursorScreensPerSecond = 1.6f;  // the client's height, at full deflection
constexpr float kWalkRadius = 0.2f;              // the walk point, as a part of the client's height
constexpr int kLeftTrigger = SDL_GAMEPAD_BUTTON_COUNT, kRightTrigger = SDL_GAMEPAD_BUTTON_COUNT + 1;

struct InputSpec {
    const char* szName;
    int nInput;
    const char* szDefault;
};
const InputSpec kInputs[] = {
    {"A", SDL_GAMEPAD_BUTTON_SOUTH, "LeftClick"},
    {"B", SDL_GAMEPAD_BUTTON_EAST, "Escape"},
    {"X", SDL_GAMEPAD_BUTTON_WEST, "RightClick"},
    {"Y", SDL_GAMEPAD_BUTTON_NORTH, "I"},
    {"LB", SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, "S"},
    {"RB", SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, "Left Alt"},
    {"LT", kLeftTrigger, "Left Shift"},
    {"RT", kRightTrigger, "RightClick"},
    {"Back", SDL_GAMEPAD_BUTTON_BACK, "Tab"},
    {"Start", SDL_GAMEPAD_BUTTON_START, "Escape"},
    {"Guide", SDL_GAMEPAD_BUTTON_GUIDE, "None"},
    {"LeftStick", SDL_GAMEPAD_BUTTON_LEFT_STICK, "C"},
    {"RightStick", SDL_GAMEPAD_BUTTON_RIGHT_STICK, "T"},
    {"Up", SDL_GAMEPAD_BUTTON_DPAD_UP, "1"},
    {"Right", SDL_GAMEPAD_BUTTON_DPAD_RIGHT, "2"},
    {"Down", SDL_GAMEPAD_BUTTON_DPAD_DOWN, "3"},
    {"Left", SDL_GAMEPAD_BUTTON_DPAD_LEFT, "4"},
    {"Misc", SDL_GAMEPAD_BUTTON_MISC1, "W"},
};

const struct {
    const char* szAlias;
    SDL_Scancode nKey;
} kKeyAliases[] = {
    {"Esc", SDL_SCANCODE_ESCAPE}, {"Shift", SDL_SCANCODE_LSHIFT}, {"Alt", SDL_SCANCODE_LALT},
    {"Ctrl", SDL_SCANCODE_LCTRL}, {"Control", SDL_SCANCODE_LCTRL}, {"Enter", SDL_SCANCODE_RETURN},
};

bool Enabled() {
    GamepadState& p = G().tPad;
    if (p.nEnabled < 0) {
        const char* szEnv = getenv("D2_POSIX_GAMEPAD");
        p.nEnabled = !(szEnv && !strcmp(szEnv, "0"));
    }
    return p.nEnabled != 0;
}

void ReadSettings() {
    GamepadState& p = G().tPad;
    if (p.bSettingsRead) {
        return;
    }
    p.bSettingsRead = true;
    const char* szFile = POSIX_SettingsFile();
    char szValue[64];
    for (const InputSpec& tSpec : kInputs) {
        if (!GetPrivateProfileStringA(kSection, tSpec.szName, "", szValue, sizeof(szValue), szFile) || !*szValue) {
            WritePrivateProfileStringA(kSection, tSpec.szName, tSpec.szDefault, szFile);
            snprintf(szValue, sizeof(szValue), "%s", tSpec.szDefault);
        }
        GamepadAction tAction;
        if (!Win32Posix_ParseGamepadAction(szValue, &tAction.nKind, (int*)&tAction.nKey)) {
            fprintf(stderr, "Win32Posix: [Gamepad] %s=%s: not a click or key, the default %s is used\n",
                    tSpec.szName, szValue, tSpec.szDefault);
            Win32Posix_ParseGamepadAction(tSpec.szDefault, &tAction.nKind, (int*)&tAction.nKey);
        }
        p.aActions[tSpec.nInput] = tAction;
    }
    auto ReadPercent = [&](const char* szKey, int nDefault, int nMin, int nMax) {
        int nValue = nDefault;
        if (GetPrivateProfileStringA(kSection, szKey, "", szValue, sizeof(szValue), szFile) && *szValue) {
            nValue = atoi(szValue);
        } else {
            snprintf(szValue, sizeof(szValue), "%d", nDefault);
            WritePrivateProfileStringA(kSection, szKey, szValue, szFile);
        }
        return nValue < nMin ? nMin : nValue > nMax ? nMax : nValue;
    };
    if (GetPrivateProfileStringA(kSection, "Enabled", "", szValue, sizeof(szValue), szFile) && *szValue) {
        if (atoi(szValue) == 0) {
            p.nEnabled = 0;
        }
    } else {
        WritePrivateProfileStringA(kSection, "Enabled", "1", szFile);
    }
    p.fSpeed = (float)ReadPercent("CursorSpeed", 100, 10, 500) / 100.0f;
    p.fDeadzone = (float)ReadPercent("Deadzone", 20, 5, 90) / 100.0f;
}

// The main window and its client size, where the pad's mouse goes.
Wnd* Target() {
    HWND hMain = MainWindow();
    Wnd* pWnd = hMain ? WndFromHandle(hMain) : nullptr;
    return pWnd && pWnd->pSdlWindow && pWnd->nClientWidth > 0 && pWnd->nClientHeight > 0 ? pWnd : nullptr;
}

// The cursor in the client's coordinates, as the layer has it now.
void CursorClient(const Wnd* pWnd, float* pfX, float* pfY) {
    POINT ptOrigin;
    ClientOrigin(pWnd, &ptOrigin);
    *pfX = (float)(G().ptCursor.x - ptOrigin.x);
    *pfY = (float)(G().ptCursor.y - ptOrigin.y);
}

void ClampToClient(const Wnd* pWnd, float* pfX, float* pfY) {
    float fMaxX = (float)(pWnd->nClientWidth - 1), fMaxY = (float)(pWnd->nClientHeight - 1);
    *pfX = *pfX < 0.0f ? 0.0f : *pfX > fMaxX ? fMaxX : *pfX;
    *pfY = *pfY < 0.0f ? 0.0f : *pfY > fMaxY ? fMaxY : *pfY;
}

// Moves the cursor to the client point, as a mouse would.
void MoveCursor(Wnd* pWnd, float fX, float fY) {
    GamepadState& p = G().tPad;
    ClampToClient(pWnd, &fX, &fY);
    p.fCursorX = fX, p.fCursorY = fY;
    int nX = (int)fX, nY = (int)fY;
    float fOldX, fOldY;
    CursorClient(pWnd, &fOldX, &fOldY);
    if ((int)fOldX == nX && (int)fOldY == nY) {
        return;
    }
    float fSdlX, fSdlY, fSdlOldX, fSdlOldY;
    ClientToSdl(pWnd, nX, nY, &fSdlX, &fSdlY);
    ClientToSdl(pWnd, (int)fOldX, (int)fOldY, &fSdlOldX, &fSdlOldY);
    SDL_MouseMotionEvent tMotion;
    SDL_zero(tMotion);
    tMotion.type = SDL_EVENT_MOUSE_MOTION;
    tMotion.timestamp = SDL_GetTicksNS();
    tMotion.windowID = pWnd->nSdlId;
    tMotion.x = fSdlX;
    tMotion.y = fSdlY;
    tMotion.xrel = fSdlX - fSdlOldX;  // relative mouse mode moves the layer's cursor by these
    tMotion.yrel = fSdlY - fSdlOldY;
    OnSdlMouseMotion(tMotion);
}

void Button(Wnd* pWnd, bool bRight, bool bDown) {
    float fX, fY;
    CursorClient(pWnd, &fX, &fY);
    float fSdlX, fSdlY;
    ClientToSdl(pWnd, (int)fX, (int)fY, &fSdlX, &fSdlY);
    SDL_MouseButtonEvent tButton;
    SDL_zero(tButton);
    tButton.type = bDown ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP;
    tButton.timestamp = SDL_GetTicksNS();
    tButton.windowID = pWnd->nSdlId;
    tButton.button = bRight ? SDL_BUTTON_RIGHT : SDL_BUTTON_LEFT;
    tButton.down = bDown;
    tButton.clicks = 1;
    tButton.x = fSdlX;
    tButton.y = fSdlY;
    OnSdlMouseButton(tButton);
}

// A mouse button is down while anything holds it (a pad button, the walking stick): down on the
// first hold, up on the last release.
void Hold(Wnd* pWnd, bool bRight, bool bDown) {
    int& nHolders = G().tPad.anHolders[bRight ? 1 : 0];
    if (bDown) {
        if (nHolders++ == 0) {
            Button(pWnd, bRight, true);
        }
    } else if (nHolders > 0 && --nHolders == 0) {
        Button(pWnd, bRight, false);
    }
}

void SendKey(const Wnd* pWnd, SDL_Scancode nKey, bool bDown) {
    SDL_KeyboardEvent tKey;
    SDL_zero(tKey);
    tKey.type = bDown ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    tKey.timestamp = SDL_GetTicksNS();
    tKey.windowID = pWnd->nSdlId;
    tKey.scancode = nKey;
    tKey.key = SDL_GetKeyFromScancode(nKey, SDL_KMOD_NONE, false);
    tKey.down = bDown;
    OnSdlKey(tKey);
}

// A button or trigger pressed or let go: its action.
void Input(int nInput, bool bDown) {
    State& g = G();
    GamepadState& p = g.tPad;
    if (nInput < 0 || nInput >= kGamepadInputs || p.abDown[nInput] == bDown) {
        return;
    }
    Wnd* pWnd = Target();
    if (!pWnd) {
        return;
    }
    p.abDown[nInput] = bDown;
    if (bDown) {
        LeaveTouchMode();
    }
    const GamepadAction& tAction = p.aActions[nInput];
    switch (tAction.nKind) {
    case kWin32PosixGamepadLeftClick:
    case kWin32PosixGamepadRightClick:
        Hold(pWnd, tAction.nKind == kWin32PosixGamepadRightClick, bDown);
        break;
    case kWin32PosixGamepadKey:
        SendKey(pWnd, tAction.nKey, bDown);
        break;
    default:
        break;
    }
}

float Axis(Sint16 nValue) {
    return nValue < 0 ? (float)nValue / 32768.0f : (float)nValue / 32767.0f;
}

// A stick past the dead zone: its direction and how far past (0 to 1), else false.
bool Stick(float fX, float fY, float fDeadzone, float* pfDirX, float* pfDirY, float* pfAmount) {
    float fLength = hypotf(fX, fY);
    if (fLength <= fDeadzone) {
        return false;
    }
    float fAmount = (fLength - fDeadzone) / (1.0f - fDeadzone);
    *pfDirX = fX / fLength, *pfDirY = fY / fLength;
    *pfAmount = fAmount > 1.0f ? 1.0f : fAmount;
    return true;
}

// Whether the game's query puts the client point on its UI (a panel, the control panel).
bool OverUi(const Wnd* pWnd, float fX, float fY) {
    State& g = G();
    return g.pfnTouchUiQuery &&
           g.pfnTouchUiQuery((int)fX, (int)fY, pWnd->nClientWidth, pWnd->nClientHeight) != FALSE;
}

void StopWalking(Wnd* pWnd) {
    GamepadState& p = G().tPad;
    if (!p.bWalking) {
        return;
    }
    p.bWalking = false;
    Hold(pWnd, false, false);
    MoveCursor(pWnd, p.fAimX, p.fAimY);
}

}  // namespace

bool GamepadEnabled() {
    return Enabled();
}

void OnSdlGamepad(const SDL_Event& tEvent) {
    if (!Enabled()) {
        return;
    }
    ReadSettings();
    if (!Enabled()) {
        return;  // Enabled=0 in the settings
    }
    GamepadState& p = G().tPad;
    switch (tEvent.type) {
    case SDL_EVENT_GAMEPAD_ADDED:
        if (SDL_Gamepad* pPad = SDL_OpenGamepad(tEvent.gdevice.which)) {
            fprintf(stderr, "Win32Posix: gamepad %s\n", SDL_GetGamepadName(pPad) ? SDL_GetGamepadName(pPad) : "?");
        }
        break;
    case SDL_EVENT_GAMEPAD_REMOVED:
        if (SDL_Gamepad* pPad = SDL_GetGamepadFromID(tEvent.gdevice.which)) {
            SDL_CloseGamepad(pPad);
        }
        // What it held is let go: another pad, or none, carries on.
        for (int i = 0; i < kGamepadInputs; i++) {
            Input(i, false);
        }
        for (float& fAxis : p.afAxes) {
            fAxis = 0.0f;
        }
        if (Wnd* pWnd = Target()) {
            StopWalking(pWnd);
        }
        break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
        Input(tEvent.gbutton.button, tEvent.gbutton.down);
        break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION: {
        int nAxis = tEvent.gaxis.axis;
        if (nAxis < 0 || nAxis >= SDL_GAMEPAD_AXIS_COUNT) {
            break;
        }
        float fValue = Axis(tEvent.gaxis.value);
        p.afAxes[nAxis] = fValue;
        if (nAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER || nAxis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) {
            int nInput = nAxis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ? kLeftTrigger : kRightTrigger;
            if (!p.abDown[nInput] && fValue >= kPressTrigger) {
                Input(nInput, true);
            } else if (p.abDown[nInput] && fValue <= kReleaseTrigger) {
                Input(nInput, false);
            }
        } else if (fabsf(fValue) > p.fDeadzone) {
            LeaveTouchMode();
        }
        break;
    }
    default:
        break;
    }
}

void UpdateGamepad() {
    State& g = G();
    GamepadState& p = g.tPad;
    uint64_t nNow = SDL_GetTicksNS();
    float fSeconds = p.nLastUpdate ? (float)(nNow - p.nLastUpdate) / 1e9f : 0.0f;
    p.nLastUpdate = nNow;
    fSeconds = fSeconds > 0.05f ? 0.05f : fSeconds;  // a long frame does not fling the cursor
    if (!p.bSettingsRead || !Enabled()) {
        return;
    }
    Wnd* pWnd = Target();
    if (!pWnd) {
        return;
    }
    float fDirX, fDirY, fAmount;
    float fCursorStep = kCursorScreensPerSecond * p.fSpeed * (float)pWnd->nClientHeight * fSeconds;
    // The left stick walks where the game says a player stands in view.
    int nPlayerX = 0, nPlayerY = 0;
    bool bInWorld = g.pfnGamepadPlayerQuery && g.pfnGamepadPlayerQuery(&nPlayerX, &nPlayerY);
    bool bLeft = Stick(p.afAxes[SDL_GAMEPAD_AXIS_LEFTX], p.afAxes[SDL_GAMEPAD_AXIS_LEFTY], p.fDeadzone, &fDirX,
                       &fDirY, &fAmount);
    if (bLeft && bInWorld && p.anHolders[0] == (p.bWalking ? 1 : 0)) {
        if (!p.bWalking) {
            CursorClient(pWnd, &p.fAimX, &p.fAimY);
            p.bWalking = true;
        }
        // The point beside the player, drawn in when it would land on the UI (a panel, the control
        // panel), where a click would not walk.
        float fRadius = kWalkRadius * (float)pWnd->nClientHeight;
        float fX = (float)nPlayerX, fY = (float)nPlayerY;
        static const float kParts[] = {1.0f, 0.6f, 0.35f};
        for (float fPart : kParts) {
            fX = (float)nPlayerX + fDirX * fRadius * fPart;
            fY = (float)nPlayerY + fDirY * fRadius * fPart;
            ClampToClient(pWnd, &fX, &fY);
            if (!OverUi(pWnd, fX, fY)) {
                break;
            }
        }
        MoveCursor(pWnd, fX, fY);
        if (p.anHolders[0] == 0) {
            Hold(pWnd, false, true);
        }
    } else if (p.bWalking && (!bLeft || !bInWorld)) {
        StopWalking(pWnd);
    } else if (bLeft && !bInWorld) {
        float fX, fY;
        CursorClient(pWnd, &fX, &fY);
        if ((int)p.fCursorX == (int)fX && (int)p.fCursorY == (int)fY) {
            fX = p.fCursorX, fY = p.fCursorY;  // the sub-pixel part, while nothing else moved it
        }
        float fStep = fCursorStep * fAmount * fAmount;
        MoveCursor(pWnd, fX + fDirX * fStep, fY + fDirY * fStep);
    }
    // The right stick moves the cursor; while walking, the place it goes back to.
    if (Stick(p.afAxes[SDL_GAMEPAD_AXIS_RIGHTX], p.afAxes[SDL_GAMEPAD_AXIS_RIGHTY], p.fDeadzone, &fDirX, &fDirY,
              &fAmount)) {
        float fStep = fCursorStep * fAmount * fAmount;
        if (p.bWalking) {
            p.fAimX += fDirX * fStep, p.fAimY += fDirY * fStep;
            ClampToClient(pWnd, &p.fAimX, &p.fAimY);
        } else {
            float fX, fY;
            CursorClient(pWnd, &fX, &fY);
            if ((int)p.fCursorX == (int)fX && (int)p.fCursorY == (int)fY) {
                fX = p.fCursorX, fY = p.fCursorY;
            }
            MoveCursor(pWnd, fX + fDirX * fStep, fY + fDirY * fStep);
        }
    }
}

Sint32 GamepadWait() {
    const GamepadState& p = G().tPad;
    if (!p.bSettingsRead || !Enabled()) {
        return -1;
    }
    static const int kSticks[] = {SDL_GAMEPAD_AXIS_LEFTX, SDL_GAMEPAD_AXIS_LEFTY, SDL_GAMEPAD_AXIS_RIGHTX,
                                  SDL_GAMEPAD_AXIS_RIGHTY};
    for (int nAxis : kSticks) {
        if (fabsf(p.afAxes[nAxis]) > p.fDeadzone) {
            return 16;  // a stick held: the cursor moves every frame
        }
    }
    return p.bWalking ? 16 : -1;
}

void ResetGamepad() {
    GamepadState& p = G().tPad;
    for (bool& bDown : p.abDown) {
        bDown = false;
    }
    p.anHolders[0] = p.anHolders[1] = 0;
    p.bWalking = false;
}

}  // namespace Win32Posix

using namespace Win32Posix;

bool Win32Posix_ParseGamepadAction(const char* szName, int* pnKind, int* pnKey) {
    *pnKey = SDL_SCANCODE_UNKNOWN;
    if (!SDL_strcasecmp(szName, "None")) {
        *pnKind = kWin32PosixGamepadNone;
        return true;
    }
    if (!SDL_strcasecmp(szName, "LeftClick")) {
        *pnKind = kWin32PosixGamepadLeftClick;
        return true;
    }
    if (!SDL_strcasecmp(szName, "RightClick")) {
        *pnKind = kWin32PosixGamepadRightClick;
        return true;
    }
    SDL_Scancode nKey = SDL_SCANCODE_UNKNOWN;
    for (const auto& tAlias : kKeyAliases) {
        if (!SDL_strcasecmp(szName, tAlias.szAlias)) {
            nKey = tAlias.nKey;
        }
    }
    if (nKey == SDL_SCANCODE_UNKNOWN) {
        nKey = SDL_GetScancodeFromName(szName);
    }
    if (nKey == SDL_SCANCODE_UNKNOWN) {
        return false;
    }
    *pnKind = kWin32PosixGamepadKey;
    *pnKey = (int)nKey;
    return true;
}

void Win32Posix_SetGamepadPlayerQuery(BOOL (*pfnQuery)(int* pnX, int* pnY)) {
    G().pfnGamepadPlayerQuery = pfnQuery;
}

#endif  // !defined(_WIN32) && D2_BACKEND_POSIX
