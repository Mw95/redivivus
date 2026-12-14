// Smooth.h - high frame rate (docs/ios-port-plan.md, step 4.3). Redivivus, not in the original.
//
// The game keeps its 25 updates a second. With HighFrameRate on, the client draws every pass of
// its loop (paced by the display's vsync) and places each moving unit (players, monsters,
// missiles), and so the camera, between where it stood after the last two updates. Only what is
// drawn moves: the positions are put back as soon as the frame is drawn, so no game logic sees
// them.
#pragma once

#include <cstdint>

struct D2UnitStrc;

namespace D2Client::GAME::Smooth {

// Whether high frame rate is on ([Video] HighFrameRate=1 in the settings file, or D2_HIGH_FPS=1;
// D2_HIGH_FPS=0 turns it off). Win32Posix builds only; elsewhere always off.
bool Enabled();

// After the client's update: each moving unit's screen position becomes its newest, the one
// before it its previous. nNow is the update's time in milliseconds (GetTickCount).
void AfterUpdate(D2UnitStrc * (*apTables)[128], uint32_t nNow);

// Around a frame's drawing: BeginDraw places each moving unit between its two positions, by how
// far nNow is into the update's 40 ms; EndDraw puts the positions back. A unit that is new since
// the update before, moved more than a jump's distance in one update (a teleport, a warp), or
// was moved since the last update (a packet) is drawn where it is.
void BeginDraw(D2UnitStrc * (*apTables)[128], uint32_t nNow);
void EndDraw();

// Forget every unit (leaving a game).
void Reset();

constexpr int kUpdateMs = 40;
constexpr int kJumpPixels = 96;

}  // namespace D2Client::GAME::Smooth
