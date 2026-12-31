// Redivivus' own code, not recovered from any Blizzard binary.
#pragma once

// What a game keeps for the acts a mod adds (addedact.txt). SGAMEDATA has room for five acts and
// keeps 1.14d's layout, which the replay recorder reads, so the rest follows it in the same block.

#include "Source/D2Client/Game/Game/SGAMEDATA.h"
#include "Source/D2Common/DataTbls/ActTbls.h"

struct D2AddedActsStrc {
    struct ACT * pAct[D2_MAX_ACTS - NUM_ACTS];
    struct D2InactiveUnitListStrc * pInactiveUnitList[D2_MAX_ACTS - NUM_ACTS];
    uint8_t bPortalOpen[D2_MAX_ACTS - NUM_ACTS];   // the red portal to the act's town stands
};

// The extra bytes to allocate a game with. The table can change what the count is, never the room.
constexpr uint32_t ADDEDACTS_OFFSET = (sizeof(::SGAMEDATA) + alignof(D2AddedActsStrc) - 1) & ~(alignof(D2AddedActsStrc) - 1);
constexpr uint32_t ADDEDACTS_EXTRA_BYTES = ADDEDACTS_OFFSET - sizeof(::SGAMEDATA) + sizeof(D2AddedActsStrc);

inline D2AddedActsStrc * GameAddedActs(::SGAMEDATA * pGame) {
    return (D2AddedActsStrc *)((char *)pGame + ADDEDACTS_OFFSET);
}

// pGame->pAct and pGame->pInactiveUnitList for any act below D2ActCount().
inline struct ACT *& GameAct(::SGAMEDATA * pGame, uint32_t nAct) {
    return nAct < NUM_ACTS ? pGame->pAct[nAct] : GameAddedActs(pGame)->pAct[nAct - NUM_ACTS];
}
inline struct D2InactiveUnitListStrc *& GameInactiveUnits(::SGAMEDATA * pGame, uint32_t nAct) {
    return nAct < NUM_ACTS ? pGame->pInactiveUnitList[nAct] : GameAddedActs(pGame)->pInactiveUnitList[nAct - NUM_ACTS];
}

namespace D2Game::GAME::AddedActs {

// Opens the red portals to the added acts: a portal whose quest a player in its level has done, or
// that needs none, is put next to that player, once per game. ServerGameLoop calls it every frame;
// it looks once a second.
void UpdatePortals(::SGAMEDATA * pGame);

// Whether a portal object leads to another act than the one pUnit is in, where one of them is added.
BOOL LeadsToOtherAct(::UNIT * pPortal, ::UNIT * pUnit);

// Takes a player through such a portal.
void TakePortal(::SGAMEDATA * pGame, ::UNIT * pPortal, ::UNIT * pPlayer);

} // namespace D2Game::GAME::AddedActs
