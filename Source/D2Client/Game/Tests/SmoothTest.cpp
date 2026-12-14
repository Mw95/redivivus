// SmoothTest.cpp - the high frame rate interpolation (Source/D2Client/Game/Smooth.cpp) on fake
// units: where a unit is drawn between two updates, and what is left alone. Redivivus.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <initializer_list>

#include "Source/D2Client/Game/Smooth.h"
#include "Source/D2Common/D2UnitStrc.h"
#include "Source/D2Common/D2DynamicPathStrc.h"

using namespace D2Client::GAME;

static D2UnitStrc * s_apTables[6][128];
static int s_nFailures = 0, s_nChecks = 0;

#define CHECK(cond)                                                              \
    do {                                                                         \
        s_nChecks++;                                                             \
        if (!(cond)) {                                                           \
            s_nFailures++;                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
        }                                                                        \
    } while (0)

struct FakeUnit {
    D2UnitStrc tUnit;
    D2DynamicPathStrc tPath;
};

static void Init(FakeUnit & u, int nType, uint32_t nGuid, int nX, int nY) {
    memset(&u, 0, sizeof(u));
    u.tUnit.eUnitType = (eD2UnitType)nType;
    u.tUnit.nUnitGUID = nGuid;
    u.tUnit.pPath.pDynamicPath = &u.tPath;
    u.tPath.ScreenPos.x = nX;
    u.tPath.ScreenPos.y = nY;
}

static void Link(FakeUnit & u) {
    D2UnitStrc *& pHead = s_apTables[(int)u.tUnit.eUnitType][u.tUnit.nUnitGUID & 127];
    u.tUnit.pListNext = pHead;
    pHead = &u.tUnit;
}

static void Unlink(FakeUnit & u) {
    D2UnitStrc ** pp = &s_apTables[(int)u.tUnit.eUnitType][u.tUnit.nUnitGUID & 127];
    while (*pp && *pp != &u.tUnit) {
        pp = &(*pp)->pListNext;
    }
    if (*pp) {
        *pp = u.tUnit.pListNext;
    }
    u.tUnit.pListNext = nullptr;
}

static void Move(FakeUnit & u, int nX, int nY) {
    u.tPath.ScreenPos.x = nX;
    u.tPath.ScreenPos.y = nY;
}

#define AT(u, X, Y) ((u).tPath.ScreenPos.x == (X) && (u).tPath.ScreenPos.y == (Y))

int main() {
    // The setting: D2_HIGH_FPS (read once by the user layer).
    setenv("D2_HIGH_FPS", "1", 1);
    CHECK(Smooth::Enabled());

    static FakeUnit player, monster, missile, object, teleporter, newcomer, still, pathless;
    Init(player, 0, 1, 100, 100);
    Init(monster, 1, 2, 200, 50);
    Init(missile, 3, 3, 0, 0);
    Init(object, 2, 4, 10, 10);           // objects never move: not interpolated
    Init(teleporter, 1, 5, 300, 300);
    Init(still, 1, 6, 40, 40);
    Init(pathless, 1, 7, 70, 70);
    pathless.tUnit.pPath.pDynamicPath = nullptr;  // static path: skipped (would crash if read)
    for (FakeUnit * p : {&player, &monster, &missile, &object, &teleporter, &still, &pathless}) {
        Link(*p);
    }

    // No update yet: nothing happens.
    Smooth::BeginDraw(s_apTables, 1000);
    CHECK(AT(player, 100, 100));
    Smooth::EndDraw();

    Smooth::AfterUpdate(s_apTables, 1000);
    // One update: no history, so nothing moves.
    Smooth::BeginDraw(s_apTables, 1020);
    CHECK(AT(player, 100, 100));
    Smooth::EndDraw();

    // The second update: everyone moves.
    Move(player, 108, 104);
    Move(monster, 196, 58);
    Move(missile, 40, -20);
    Move(object, 30, 30);
    Move(teleporter, 900, 300);           // more than kJumpPixels: shown where it is
    Smooth::AfterUpdate(s_apTables, 1040);

    Smooth::BeginDraw(s_apTables, 1060);  // halfway
    CHECK(AT(player, 104, 102));
    CHECK(AT(monster, 198, 54));
    CHECK(AT(missile, 20, -10));
    CHECK(AT(object, 30, 30));
    CHECK(AT(teleporter, 900, 300));
    CHECK(AT(still, 40, 40));
    Smooth::EndDraw();
    CHECK(AT(player, 108, 104));          // restored
    CHECK(AT(monster, 196, 58));
    CHECK(AT(missile, 40, -20));

    Smooth::BeginDraw(s_apTables, 1040);  // right at the update: the previous position
    CHECK(AT(player, 100, 100));
    Smooth::EndDraw();
    Smooth::BeginDraw(s_apTables, 1050);  // a quarter, rounded toward the previous position
    CHECK(AT(player, 102, 101));
    CHECK(AT(missile, 10, -5));
    Smooth::EndDraw();
    Smooth::BeginDraw(s_apTables, 1079);  // never ahead of the real position
    CHECK(player.tPath.ScreenPos.x <= 108 && player.tPath.ScreenPos.x >= 107);
    Smooth::EndDraw();
    Smooth::BeginDraw(s_apTables, 1080);  // the next update is late: the real position
    CHECK(AT(player, 108, 104));
    Smooth::EndDraw();
    Smooth::BeginDraw(s_apTables, 1200);
    CHECK(AT(player, 108, 104));
    Smooth::EndDraw();

    // Moved since the update (by a packet, say): drawn where it is.
    Move(monster, 150, 150);
    Smooth::BeginDraw(s_apTables, 1060);
    CHECK(AT(monster, 150, 150));
    CHECK(AT(player, 104, 102));
    Smooth::EndDraw();
    CHECK(AT(monster, 150, 150));
    Move(monster, 196, 58);

    // The player's memory reused by another unit: no history for it.
    player.tUnit.nUnitGUID = 129;          // same bucket, other GUID
    Smooth::BeginDraw(s_apTables, 1060);
    CHECK(AT(player, 108, 104));
    Smooth::EndDraw();
    Smooth::AfterUpdate(s_apTables, 1080);  // tracked anew
    Move(player, 112, 104);
    Smooth::AfterUpdate(s_apTables, 1120);
    Smooth::BeginDraw(s_apTables, 1140);
    CHECK(AT(player, 110, 104));
    // The monster stood still over the last update: left alone.
    CHECK(AT(monster, 196, 58));
    Smooth::EndDraw();

    // A unit new since the last update: no history.
    Init(newcomer, 1, 8, 500, 500);
    Link(newcomer);
    Smooth::AfterUpdate(s_apTables, 1160);
    Move(newcomer, 504, 500);
    Move(player, 116, 104);
    Smooth::AfterUpdate(s_apTables, 1200);
    Smooth::BeginDraw(s_apTables, 1220);
    CHECK(AT(newcomer, 502, 500));        // seen in both updates: interpolated
    CHECK(AT(player, 114, 104));
    Smooth::EndDraw();

    // Out of sight for an update, then back somewhere else: no history.
    Unlink(newcomer);
    Smooth::AfterUpdate(s_apTables, 1240);
    Move(newcomer, 520, 500);
    Link(newcomer);
    Smooth::AfterUpdate(s_apTables, 1280);
    Smooth::BeginDraw(s_apTables, 1300);
    CHECK(AT(newcomer, 520, 500));
    Smooth::EndDraw();

    // Reset (leaving a game) puts back what a draw changed and forgets the history.
    Move(player, 120, 104);
    Smooth::AfterUpdate(s_apTables, 1320);
    Smooth::BeginDraw(s_apTables, 1340);
    CHECK(AT(player, 118, 104));
    Smooth::Reset();
    CHECK(AT(player, 120, 104));
    Smooth::BeginDraw(s_apTables, 1340);
    CHECK(AT(player, 120, 104));
    Smooth::EndDraw();

    printf("d2_smooth_test: %d checks, %d failures\n", s_nChecks, s_nFailures);
    return s_nFailures ? 1 : 0;
}
