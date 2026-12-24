// Redivivus' own code, not recovered from any Blizzard binary.
//
// Objects (D2Game Objects/Objects, Objects/ObjectsMode, Unit/SUnit): every objects.txt row spawned
// through SpawnUnitByType into the shared game's Blood Moor, run for a second of timers, checked
// against its objects.txt row, and freed.
#include "Redivivus/Server/test/engine/d2game_units/units_world.h"

#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/DataTbls/ItemTbls.h"
#include "Source/D2Common/DataTbls/ObjectTbls.h"
#include "Source/D2Common/DataTbls/TokTbls.h"
#include "Source/D2Game/Objects/Objects.h"

#include <vector>

using namespace d2game_units;

namespace {

// jerhyn (121, 122) and the Dummy rows 378, 379, 382: their init functions read the quest record,
// which halts (QUESTS.cpp 0x82c) in a game whose quest set is not picked.
bool InitNeedsQuests(int nClass) {
    return nClass == 121 || nClass == 122 || nClass == 378 || nClass == 379 || nClass == 382;
}

UNIT * SpawnObject(int nClass, int nDx = 4, int nDy = 4) {
    World * pWorld = GetWorld();
    return D2Game::UNIT::SUnit::SpawnUnitByType(pWorld->pGame, pWorld->pRoom, UNIT_OBJECT, nClass, pWorld->nX + nDx, pWorld->nY + nDy, 0, 0);
}

}  // namespace

TEST_CASE("units: every objects.txt row spawns with its row, in a mode the row has, and is gone once freed") {
    UNITS_TEST_REQUIRE_WORLD();
    World * pWorld = GetWorld();
    const int nRows = D2Common::DATATBLS::ObjectTbls::sgtObjectDataTable.nObjectCount;
    CHECK(nRows == 573);  // objects.txt 1.14d: 573 rows
    int nSpawned = 0;
    for (int nClass = 0; nClass < nRows; nClass++) {
        if (InitNeedsQuests(nClass)) {
            continue;
        }
        CAPTURE(nClass);
        UnitScope tScope;
        ResetSeed(0x3000 + nClass);
        UNIT * pUnit = SpawnObject(nClass);
        if (!pUnit) {
            continue;
        }
        nSpawned++;
        const uint32_t nGuid = pUnit->dwId;
        CHECK(pUnit->eType == UNIT_OBJECT);
        CHECK(pUnit->nClassId == nClass);
        D2ObjectsTxt * pTxt = D2Common::DATATBLS::ObjectTbls::ObjectsGetLine(nClass);
        CHECK(pUnit->uTypeData.pUnitDataObject->pTxtObjectsLine == pTxt);
        CHECK(D2Game::UNIT::SUnit::FindUnitFromTable(pWorld->pGame, UNIT_OBJECT, nGuid) == pUnit);
        ROOM * pRoom = D2Common::Units::UnitGetRoom(pUnit);
        REQUIRE(pRoom != nullptr);
        CHECK(D2Common::DUNGEON::Dungeon::DrlgRoomGetLevelIdFromRoom(pRoom) == pWorld->eLevel);

        Tick(25);
        pUnit = D2Game::UNIT::SUnit::FindUnitFromTable(pWorld->pGame, UNIT_OBJECT, nGuid);
        if (pUnit) {
            // objects.txt Mode0..Mode7 list the modes the object has; one spawned in mode 0 that it
            // has stays in modes it has, and a row with none set never leaves mode 0. (Portal, 59,
            // lacks mode 0: the portal skill creates it operating.)
            bool bAnyMode = false;
            for (int i = 0; i < 8; i++) {
                bAnyMode = bAnyMode || pTxt->Mode[i];
            }
            const uint32_t eMode = pUnit->eAnimMode.eObjectMode;
            REQUIRE(eMode < 8);
            if (bAnyMode && pTxt->Mode[0]) {
                CHECK(pTxt->Mode[eMode]);
            } else if (!bAnyMode) {
                CHECK(eMode == OBJECT_MODE_NEUTRAL);
            }
        }
        tScope.FreeAdded();
        CHECK(D2Game::UNIT::SUnit::FindUnitFromTable(pWorld->pGame, UNIT_OBJECT, nGuid) == nullptr);
    }
    CHECK(nSpawned > 0);
}

namespace {

// Objects.txt grown to nRows for one case, every added row a copy of row nTemplate, and objtype.txt's
// token rows with it. The loaded tables are put back.
struct GrownObjectTables {
    // The leading fields of TokTbls.cpp's D2ObjectTokenTableStrc, whose address the getter returns.
    struct TokenTable {
        unsigned int nSize;
        D2ObjTypeTxt * ptTokenStats;
        D2ObjTypeTxt * ptTypeStats;
        D2ObjTypeTxt * ptModeStats;
    };
    D2Common::DATATBLS::ObjectTbls::D2ObjectDataTableStrc tObjects;
    TokenTable tTokens;
    std::vector<D2ObjectsTxt> aObjects;
    std::vector<D2ObjTypeTxt> aTokens;

    static TokenTable * Tokens() {
        return (TokenTable *)D2Common::DATATBLS::ItemTbls::GetObjTypeModeDataTables();
    }

    GrownObjectTables(int nRows, int nTemplate) : tObjects(D2Common::DATATBLS::ObjectTbls::sgtObjectDataTable), tTokens(*Tokens()) {
        aObjects.assign(tObjects.pTxtObjects, tObjects.pTxtObjects + tObjects.nObjectCount);
        aObjects.resize(nRows, tObjects.pTxtObjects[nTemplate]);
        const size_t nTypes = tTokens.ptModeStats - tTokens.ptTypeStats;
        aTokens.assign(tTokens.ptTypeStats, tTokens.ptModeStats);
        aTokens.resize(nRows, tTokens.ptTypeStats[nTemplate]);
        aTokens.insert(aTokens.end(), tTokens.ptModeStats, tTokens.ptModeStats + (tTokens.nSize - nTypes));
        D2Common::DATATBLS::ObjectTbls::sgtObjectDataTable.pTxtObjects = aObjects.data();
        D2Common::DATATBLS::ObjectTbls::sgtObjectDataTable.nObjectCount = nRows;
        *Tokens() = {(unsigned int)aTokens.size(), aTokens.data(), aTokens.data(), aTokens.data() + nRows};
    }
    ~GrownObjectTables() {
        D2Common::DATATBLS::ObjectTbls::sgtObjectDataTable = tObjects;
        *Tokens() = tTokens;
    }
};

}  // namespace

TEST_CASE("units: which preset class ids name an objects.txt row") {
    namespace Tbls = D2Common::DATATBLS::ObjectTbls;
    const Tbls::D2ObjectDataTableStrc tSaved = Tbls::sgtObjectDataTable;
    Tbls::sgtObjectDataTable.nObjectCount = 573;  // 1.14d's table: only its own rows
    CHECK_FALSE(Tbls::IsPresetObjectsTxtRow(-1));
    CHECK(Tbls::IsPresetObjectsTxtRow(0));
    CHECK(Tbls::IsPresetObjectsTxtRow(572));
    CHECK_FALSE(Tbls::IsPresetObjectsTxtRow(573));
    CHECK_FALSE(Tbls::IsPresetObjectsTxtRow(583));
    Tbls::sgtObjectDataTable.nObjectCount = 2000;  // a mod's: 573..582 stay the maps' special ids
    CHECK(Tbls::IsPresetObjectsTxtRow(572));
    CHECK_FALSE(Tbls::IsPresetObjectsTxtRow(573));
    CHECK_FALSE(Tbls::IsPresetObjectsTxtRow(582));
    CHECK(Tbls::IsPresetObjectsTxtRow(583));
    CHECK(Tbls::IsPresetObjectsTxtRow(1999));
    CHECK_FALSE(Tbls::IsPresetObjectsTxtRow(2000));
    Tbls::sgtObjectDataTable = tSaved;
}

TEST_CASE("units: objects.txt rows past 1.14d's 573 spawn") {
    UNITS_TEST_REQUIRE_WORLD();
    World * pWorld = GetWorld();
    constexpr int kRows = 2000;
    constexpr int kCasket = 1;
    GrownObjectTables tGrown(kRows, kCasket);
    for (int nClass : {583, 1024, kRows - 1}) {
        CAPTURE(nClass);
        UnitScope tScope;
        ResetSeed(0x3000 + nClass);
        UNIT * pUnit = SpawnObject(nClass);
        REQUIRE(pUnit != nullptr);
        CHECK(pUnit->nClassId == nClass);
        CHECK(pUnit->uTypeData.pUnitDataObject->pTxtObjectsLine == &tGrown.aObjects[nClass]);
        Tick(25);
        tScope.FreeAdded();
    }
    {
        // The maps' ids keep their meaning: 0x23d is nothing, 0x23e a random shrine (class 0x88).
        UnitScope tScope;
        CHECK(SpawnObject(0x23d) == nullptr);
        UNIT * pShrine = SpawnObject(0x23e);
        REQUIRE(pShrine != nullptr);
        CHECK(pShrine->nClassId == 0x88);
        // A reserved row can still be made directly, as objgroup.txt's populate functions do.
        UNIT * pUnit = D2Game::UNIT::SUnit::CreateUnit(UNIT_OBJECT, 0x23e, pWorld->nX + 6, pWorld->nY + 6, pWorld->pGame, pWorld->pRoom, 1, 0, 0);
        REQUIRE(pUnit != nullptr);
        CHECK(pUnit->nClassId == 0x23e);
        tScope.FreeAdded();
    }
    CHECK(SpawnObject(kRows) == nullptr);
}
