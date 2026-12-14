// Smooth.cpp - high frame rate: the units drawn between updates (Smooth.h). Redivivus.
#include "Source/D2Client/Game/Smooth.h"

#include <stdlib.h>
#include <string.h>

#include <unordered_map>
#include <vector>

#include "Source/D2Common/D2UnitStrc.h"
#include "Source/D2Common/D2DynamicPathStrc.h"

#if D2_BACKEND_POSIX
#include "Source/StormMac/Win32Posix/Win32PosixUser.h"
#endif

namespace D2Client::GAME::Smooth {

namespace {

struct Track {
    uint32_t nGuid;
    uint32_t nType;
    int nPrevX, nPrevY;  // after the update before the last
    int nX, nY;          // after the last update
    uint32_t nSeen;      // the update that last saw the unit
};

struct Placed {
    D2DynamicPathStrc * pPath;
    int nX, nY;  // the real position, put back by EndDraw
};

std::unordered_map<D2UnitStrc *, Track> s_tTracks;
std::vector<Placed> s_aPlaced;
uint32_t s_nUpdate = 0;
uint32_t s_nUpdateTime = 0;
bool s_bHaveUpdate = false;

// The unit types whose position moves with a dynamic path (Units::GetScreenX).
bool Moves(const D2UnitStrc * pUnit) {
    uint32_t nType = (uint32_t)pUnit->eUnitType;
    return (nType == 0 || nType == 1 || nType == 3) && pUnit->pPath.pDynamicPath;
}

template <typename F>
void ForEachMoving(D2UnitStrc * (*apTables)[128], F fn) {
    const int anTypes[] = {0, 1, 3};
    for (int nType : anTypes) {
        for (int nBucket = 0; nBucket < 128; nBucket++) {
            for (D2UnitStrc * pUnit = apTables[nType][nBucket]; pUnit; pUnit = pUnit->pListNext) {
                if (Moves(pUnit)) {
                    fn(pUnit);
                }
            }
        }
    }
}

}  // namespace

bool Enabled() {
#if D2_BACKEND_POSIX
    return Win32Posix_HighFrameRate();
#else
    return false;
#endif
}

void AfterUpdate(D2UnitStrc * (*apTables)[128], uint32_t nNow) {
    s_nUpdate++;
    ForEachMoving(apTables, [&](D2UnitStrc * pUnit) {
        const POINT & tPos = pUnit->pPath.pDynamicPath->ScreenPos;
        auto it = s_tTracks.find(pUnit);
        if (it == s_tTracks.end() || it->second.nGuid != pUnit->nUnitGUID ||
            it->second.nType != (uint32_t)pUnit->eUnitType || it->second.nSeen + 1 != s_nUpdate) {
            // New, or this memory now holds another unit, or it was out of sight: no history.
            s_tTracks[pUnit] = {pUnit->nUnitGUID, (uint32_t)pUnit->eUnitType, (int)tPos.x, (int)tPos.y,
                                (int)tPos.x, (int)tPos.y, s_nUpdate};
            return;
        }
        Track & t = it->second;
        t.nPrevX = t.nX;
        t.nPrevY = t.nY;
        t.nX = (int)tPos.x;
        t.nY = (int)tPos.y;
        t.nSeen = s_nUpdate;
    });
    // Units gone since: forgotten.
    for (auto it = s_tTracks.begin(); it != s_tTracks.end();) {
        it = it->second.nSeen == s_nUpdate ? std::next(it) : s_tTracks.erase(it);
    }
    s_nUpdateTime = nNow;
    s_bHaveUpdate = true;
}

void BeginDraw(D2UnitStrc * (*apTables)[128], uint32_t nNow) {
    s_aPlaced.clear();
    if (!s_bHaveUpdate) {
        return;
    }
    // How far into the update: 0 shows the previous position, 1 the newest (and stays there if
    // the next update is late).
    uint32_t nInto = nNow - s_nUpdateTime;
    if (nInto >= (uint32_t)kUpdateMs) {
        return;
    }
    ForEachMoving(apTables, [&](D2UnitStrc * pUnit) {
        auto it = s_tTracks.find(pUnit);
        if (it == s_tTracks.end()) {
            return;
        }
        const Track & t = it->second;
        D2DynamicPathStrc * pPath = pUnit->pPath.pDynamicPath;
        if (t.nGuid != pUnit->nUnitGUID || t.nType != (uint32_t)pUnit->eUnitType || t.nSeen != s_nUpdate ||
            pPath->ScreenPos.x != t.nX || pPath->ScreenPos.y != t.nY) {
            return;  // another unit here now, or moved since the update
        }
        int nDx = t.nX - t.nPrevX, nDy = t.nY - t.nPrevY;
        if ((!nDx && !nDy) || abs(nDx) > kJumpPixels || abs(nDy) > kJumpPixels) {
            return;
        }
        s_aPlaced.push_back({pPath, t.nX, t.nY});
        // Rounded toward the previous position, so a unit never shows ahead of where it is.
        pPath->ScreenPos.x = t.nPrevX + (int)((int64_t)nDx * (int64_t)nInto / kUpdateMs);
        pPath->ScreenPos.y = t.nPrevY + (int)((int64_t)nDy * (int64_t)nInto / kUpdateMs);
    });
}

void EndDraw() {
    for (const Placed & p : s_aPlaced) {
        p.pPath->ScreenPos.x = p.nX;
        p.pPath->ScreenPos.y = p.nY;
    }
    s_aPlaced.clear();
}

void Reset() {
    EndDraw();
    s_tTracks.clear();
    s_bHaveUpdate = false;
}

}  // namespace D2Client::GAME::Smooth
