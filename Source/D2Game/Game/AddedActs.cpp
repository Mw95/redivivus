// Redivivus' own code, not recovered from any Blizzard binary.

#include "Source/D2Game/Game/AddedActs.h"
#include "Source/D2Client/SCLIENT.h"
#include "Source/D2Common/D2Common.h"
#include "Source/D2Common/Collision.h"
#include "Source/D2Common/D2UnitStrc.h"
#include "Source/D2Common/Drlg/Drlg.h"
#include "Source/D2Common/Dungeon/Dungeon.h"
#include "Source/D2Common/QuestRecord/QuestRecord.h"
#include "Source/D2Common/Units/Units.h"
#include "Source/D2Game/Game/Clients.h"
#include "Source/D2Game/Game/Level.h"
#include "Source/D2Game/Player/PlayerMsg.h"
#include "Source/D2Game/Quests/QUESTS.h"
#include "Source/D2Game/Unit/SUnit.h"
#include "Source/D2Headers/D2MaxLevels.h"
#include "Source/D2Headers/D2UnitAccess.h"

namespace D2Game::GAME::AddedActs {

namespace ActTbls = D2Common::DATATBLS::ActTbls;

constexpr int kRedPortal = 0x3c;   // objects.txt "PermanentTownPortal"
constexpr int kPortalSize = 3;
constexpr uint32_t kPortalCheckFrames = 25;

static bool sHasDoneQuest(::SGAMEDATA * pGame, ::UNIT * pPlayer, int nQuest) {
    if (!nQuest) {
        return true;
    }
    D2BitBufferStrc * pQuests = Quests::QUESTS::GetQuestBitBuffer(pGame, pPlayer);
    return pQuests
        && (D2Common::QuestRecord::GetQuestState(pQuests, (eD2Quests)nQuest, QUESTSTATE_JustCompleted)
            || D2Common::QuestRecord::GetQuestState(pQuests, (eD2Quests)nQuest, QUESTSTATE_Completed));
}

static eAct sActOfUnit(::UNIT * pUnit) {
    return D2Common::Drlg::DrlgGetActNum(D2Common::DUNGEON::Dungeon::DrlgRoomGetLevelIdFromRoom(D2Common::Units::UnitGetRoom(pUnit)));
}

// SkillsServer SpawnPortal opens both ends and wants them in one act, so this one is its own.
static bool sSpawnPortal(::SGAMEDATA * pGame, ::UNIT * pPlayer, eD2LevelId eTown) {
    POINT ptSpot;
    D2Common::Units::GetCoords(pPlayer, &ptSpot);
    ROOM * pRoom = D2Common::Collision::GetFreeCoordinatesWithNeighboorRooms(D2Common::Units::UnitGetRoom(pPlayer), &ptSpot, kPortalSize, 0x3e01, 0);
    if (!pRoom) {
        return false;
    }
    ::UNIT * pPortal = UNIT::SUnit::CreateUnit(UNIT_OBJECT, kRedPortal, ptSpot.x, ptSpot.y, pGame, pRoom, 1, OBJECT_MODE_OPERATING, 0);
    if (!pPortal) {
        return false;
    }
    D2Common::Units::ChangeAnimMode(pPortal, OBJECT_MODE_OPERATING);
    D2SetPortalLevelId(pPortal->uTypeData.pUnitDataObject, eTown);
    D2Common::Units::SetObjectPortalFlags(pPortal, (uint8_t)(D2Common::Units::GetObjectPortalFlags(pPortal) | 3));
    D2Common::DUNGEON::Dungeon::ToggleHasPortalFlagRoom(pRoom, 0);
    return true;
}

void UpdatePortals(::SGAMEDATA * pGame) {
    if (D2ActCount() == NUM_ACTS || pGame->dwGameFrame % kPortalCheckFrames) {
        return;
    }
    for (int nAct = NUM_ACTS; nAct < D2ActCount(); nAct++) {
        const D2AddedActTxt * pAct = ActTbls::GetLine(nAct);
        uint8_t & bOpen = GameAddedActs(pGame)->bPortalOpen[nAct - NUM_ACTS];
        if (bOpen || !pAct->nPortalLevel) {
            continue;
        }
        for (SCLIENT * pClient = pGame->pClient; pClient && !bOpen; pClient = pClient->pNext) {
            ::UNIT * pPlayer = pClient->ConnectionState == 4 ? Clients::ClientGetControlUnit(pClient, 0) : nullptr;
            ROOM * pRoom = pPlayer ? D2Common::Units::UnitGetRoom(pPlayer) : nullptr;
            if (pRoom && D2Common::DUNGEON::Dungeon::DrlgRoomGetLevelIdFromRoom(pRoom) == (eD2LevelId)pAct->nPortalLevel && sHasDoneQuest(pGame, pPlayer, pAct->nPortalQuest)) {
                bOpen = sSpawnPortal(pGame, pPlayer, (eD2LevelId)pAct->nTown);
            }
        }
    }
}

BOOL LeadsToOtherAct(::UNIT * pPortal, ::UNIT * pUnit) {
    if (D2ActCount() == NUM_ACTS || UnitGetClass(pPortal) != kRedPortal) {
        return 0;
    }
    const eAct eFrom = sActOfUnit(pUnit);
    const eAct eTo = D2Common::Drlg::DrlgGetActNum((eD2LevelId)D2GetPortalLevelId(pPortal->uTypeData.pUnitDataObject));
    return eFrom != eTo && (eFrom >= NUM_ACTS || eTo >= NUM_ACTS);
}

void TakePortal(::SGAMEDATA * pGame, ::UNIT * pPortal, ::UNIT * pPlayer) {
    const eD2LevelId eTown = (eD2LevelId)D2GetPortalLevelId(pPortal->uTypeData.pUnitDataObject);
    const D2AddedActTxt * pAct = ActTbls::GetLine(ActTbls::GetActOfAddedTown(eTown));
    if (pAct && !sHasDoneQuest(pGame, pPlayer, pAct->nPortalQuest)) {
        UNIT::SUnit::InitUpdateEventAttachEventSound(pPlayer, 0x13, pPlayer);   // "I can't"
        return;
    }
    int16_t nWaypointId;
    if (D2Common::Waypoints::WaypointRecordConvertLevelId(eTown, &nWaypointId)) {
        D2Common::Waypoints::EnableWaypoint(PLAYER::PlayerMsg::GetWaypointsForCurrentDifficulty(pGame, pPlayer), nWaypointId);
    }
    Level::InitLevel(pGame, pPlayer, eTown, 0);
}

} // namespace D2Game::GAME::AddedActs
