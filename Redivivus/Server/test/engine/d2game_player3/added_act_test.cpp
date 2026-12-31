// Redivivus' own code, not recovered from any Blizzard binary.
//
// Acts a mod adds after Act V (ActTbls, addedact.txt). The cases open a small archive with the table,
// as a mod's would hold it, and give levels.txt and its companions rows for two acts more: Act VI
// has a copy of Harrogath and two of the Arreat Plateau, Act VII a copy of the Rogue Encampment, the Blood
// Moor and the Den of Evil. A player goes there through the red portal, plays some frames, leaves
// through a waypoint and comes back from a save.
#include "Redivivus/Server/test/engine/cmp4/cmp4_mpq.h"
#include "Redivivus/Server/test/engine/d2game_players/player_fixture.h"
#include "Redivivus/Server/test/engine/engine_test.h"
#include "Redivivus/Server/test/engine/engine_world.h"

#include "Source/D2Client/SCLIENT.h"
#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/D2UnitStrc.h"
#include "Source/D2Common/DataTbls/ActTbls.h"
#include "Source/D2Common/DataTbls/LvlTbls.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/Drlg/Drlg.h"
#include "Source/D2Common/Dungeon/Dungeon.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/QuestRecord/QuestRecord.h"
#include "Source/D2Common/Units/Units.h"
#include "Source/D2Common/Waypoints.h"
#include "Source/D2Game/D2GameRoot.h"
#include "Source/D2Game/Game/AddedActs.h"
#include "Source/D2Game/Game/Clients.h"
#include "Source/D2Game/Game/Level.h"
#include "Source/D2Game/Game/Server.h"
#include "Source/D2Game/Objects/ObjectsMode.h"
#include "Source/D2Game/Player/PlayerMsg.h"
#include "Source/D2Game/Quests/QUESTS.h"
#include "Source/D2Game/Unit/SUnit.h"
#include "Source/D2Headers/D2MaxLevels.h"
#include "Source/D2Headers/D2UnitAccess.h"
#include "Source/Storm/Source/SFile.h"

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

using D2GamePlayersTest::TestPlayer;

namespace D2Common::DATATBLS::LvlTbls {
extern D2LvlMazeTxt * sgptMazeDefs;
extern int sgnMazeDefs;
}

namespace added_act {

namespace Tbl = D2Common::DATATBLS::ActTbls;
namespace Lvl = D2Common::DATATBLS::LvlTbls;
namespace MonTbls = D2Common::DATATBLS::MonsterTbls;
namespace Dungeon = D2Common::DUNGEON::Dungeon;
namespace F = Storm::Source::SFile;

constexpr int kActVI = 5;
constexpr int kActVII = 6;
constexpr int kFirst = D2_LAST_ORIGINAL_LEVEL + 1;
constexpr int kTownVI = kFirst;
constexpr int kFieldVI = kFirst + 1;
constexpr int kTownVII = kFirst + 2;
constexpr int kMoorVII = kFirst + 3;
constexpr int kDenVII = kFirst + 4;
constexpr int kSouthVI = kFirst + 5;
constexpr int kWaypointVI = 39;
constexpr int kWaypointVII = 40;
constexpr int kPortalLevel = LEVEL_BloodMoor;
constexpr size_t kSaveActOffset = 0xa8;

bool HasModActs() {
    return D2Common::ITEMS::Items::sgptDataTable->nTxtLevelsSize > kFirst;
}

D2AddedActTxt Row(int nTown, int nLike) {
    D2AddedActTxt t = {};
    strcpy(t.szName, "Act");
    t.nTown = nTown;
    t.nLike = nLike;
    return t;
}

// An archive with one file, open while the object lives.
struct Archive {
    const char * szPath;
    ARCHIVEREC * p = nullptr;
    Archive(const char * szPath_, const char * szFile, const std::vector<uint8_t> & aBytes) : szPath(szPath_) {
        if (cmp4_mpq::WriteFile(szPath, cmp4_mpq::BuildMpq({cmp4_mpq::Make(szFile, aBytes)}))) {
            F::SFileOpenArchive((char *)szPath, 0x7900, 0, &p);
        }
    }
    ~Archive() {
        if (p) {
            F::SFileCloseArchive(p);
        }
        remove(szPath);
    }
};

std::vector<uint8_t> Bin(const std::vector<D2AddedActTxt> & aRows) {
    std::vector<uint8_t> aBin;
    cmp4_mpq::Append32(aBin, (uint32_t)aRows.size());
    const uint8_t * p = (const uint8_t *)aRows.data();
    aBin.insert(aBin.end(), p, p + aRows.size() * sizeof(D2AddedActTxt));
    return aBin;
}

// The level tables with the five added levels. The destructor puts the game's back.
struct ModLevels {
    decltype(D2Common::ITEMS::Items::sgptDataTable) p = D2Common::ITEMS::Items::sgptDataTable;
    D2LevelsTxt * pLevels = p->pTxtLevels;
    D2LevelDefsTxt * pDefs = p->pTxtLevelDefs;
    D2LvlPrestTxt * pPrest = p->pTxtLvlPrest;
    D2LvlMazeTxt * pMaze = Lvl::sgptMazeDefs;
    int nLevels = p->nTxtLevelsSize;
    int nPrest = p->nTxtLvlPrestSize;
    int nMaze = Lvl::sgnMazeDefs;
    std::vector<D2LevelsTxt> aLevels{pLevels, pLevels + nLevels};
    std::vector<D2LevelDefsTxt> aDefs{pDefs, pDefs + nLevels};
    std::vector<D2LvlPrestTxt> aPrest{pPrest, pPrest + nPrest};
    std::vector<D2LvlMazeTxt> aMaze{pMaze, pMaze + nMaze};

    ModLevels() {
        Add(LEVEL_Harrogath, kActVI, kWaypointVI);
        Add(LEVEL_ArreatPlateau, kActVI, 0xff);
        Add(LEVEL_RogueEncampment, kActVII, kWaypointVII);
        Add(LEVEL_BloodMoor, kActVII, 0xff);
        Add(LEVEL_DenOfEvil, kActVII, 0xff);
        Add(LEVEL_ArreatPlateau, kActVI, 0xff);
        // The plateau's own size is -1: the original's code sets it, a mod's row must.
        for (int eField : {kFieldVI, kSouthVI}) {
            for (int i = 0; i < (int)_countof(aDefs[eField].SizeX); i++) {
                aDefs[eField].SizeX[i] = 80;
                aDefs[eField].SizeY[i] = 64;
            }
        }
        // Fields north and south of the sixth act's town, one south of the seventh's; the den hangs on
        // the moor by stairs. Act V's own fields never have a neighbour to the north, as kSouthVI has.
        Beside(kFieldVI, kTownVI, 0, -aDefs[kFieldVI].SizeY[0]);
        Beside(kSouthVI, kTownVI, 1, aDefs[kTownVI].SizeY[0]);
        Beside(kMoorVII, kTownVII, 0, aDefs[kTownVII].SizeY[0]);
        for (int i = 0; i < (int)_countof(D2LevelDefsTxt::Vis); i++) {
            if (pDefs[LEVEL_BloodMoor].Vis[i] == LEVEL_DenOfEvil) {
                aDefs[kMoorVII].Vis[1] = kDenVII;
                aDefs[kMoorVII].Warp[1] = pDefs[LEVEL_BloodMoor].Warp[i];
            }
            if (pDefs[LEVEL_DenOfEvil].Vis[i] == LEVEL_BloodMoor) {
                aDefs[kDenVII].Vis[0] = kMoorVII;
                aDefs[kDenVII].Warp[0] = pDefs[LEVEL_DenOfEvil].Warp[i];
            }
        }
        p->pTxtLevels = aLevels.data();
        p->nTxtLevelsSize = (int)aLevels.size();
        p->pTxtLevelDefs = aDefs.data();
        p->pTxtLvlPrest = aPrest.data();
        p->nTxtLvlPrestSize = (int)aPrest.size();
        Lvl::sgptMazeDefs = aMaze.data();
        Lvl::sgnMazeDefs = (int)aMaze.size();
    }
    ~ModLevels() {
        p->pTxtLevels = pLevels;
        p->nTxtLevelsSize = nLevels;
        p->pTxtLevelDefs = pDefs;
        p->pTxtLvlPrest = pPrest;
        p->nTxtLvlPrestSize = nPrest;
        Lvl::sgptMazeDefs = pMaze;
        Lvl::sgnMazeDefs = nMaze;
    }

private:
    void Add(int eModel, int nAct, int nWaypoint) {
        const int eNew = (int)aLevels.size();
        aLevels.push_back(pLevels[eModel]);
        aLevels.back().Id = (uint16_t)eNew;
        aLevels.back().Act = (char)nAct;
        aLevels.back().Waypoint = (uint8_t)nWaypoint;
        aDefs.push_back(pDefs[eModel]);
        aDefs.back().Depend = 0;
        aDefs.back().OffsetX = 1000 + 400 * (eNew - kFirst);
        aDefs.back().OffsetY = 1000;
        for (int i = 0; i < (int)_countof(D2LevelDefsTxt::Vis); i++) {
            aDefs.back().Vis[i] = 0;
            aDefs.back().Warp[i] = -1;
        }
        for (int i = 0; i < nPrest; i++) {
            if (pPrest[i].LevelId == eModel) {
                aPrest.push_back(pPrest[i]);
                aPrest.back().Def = (int)aPrest.size() - 1;
                aPrest.back().LevelId = eNew;
            }
        }
        for (int i = 0; i < nMaze; i++) {
            if (pMaze[i].Level == eModel) {
                aMaze.push_back(pMaze[i]);
                aMaze.back().Level = eNew;
            }
        }
    }
    void Beside(int eField, int eTown, int nVis, int nOffsetY) {
        aDefs[eField].Depend = eTown;
        aDefs[eField].OffsetX = 0;
        aDefs[eField].OffsetY = nOffsetY;
        aDefs[eField].Vis[0] = eTown;
        aDefs[eTown].Vis[nVis] = eField;
    }
};

struct ModActs {
    ModLevels tLevels;
    Archive tArchive;
    ModActs(const std::vector<D2AddedActTxt> & aRows) : tArchive("added_act.mpq", "DATA\\GLOBAL\\EXCEL\\addedact.bin", Bin(aRows)) {
        Tbl::Load(nullptr, 0);
    }
};

// Loads the table again once the archive is closed: declared before the scope that opens it.
struct ReloadAfter {
    ~ReloadAfter() { Tbl::Load(nullptr, 0); }
};

std::vector<D2AddedActTxt> TwoActs() {
    D2AddedActTxt tVI = Row(kTownVI, 5);
    tVI.nPortalLevel = kPortalLevel;
    tVI.nPortalQuest = QUEST_DenOfEvil;
    tVI.nStartLevel = 60;
    tVI.nItemLevel = 70;
    D2AddedActTxt tVII = Row(kTownVII, 1);
    return {tVI, tVII};
}

// A game of the case's own, closed at the end.
struct OwnGame {
    ::SGAMEDATA * p;
    explicit OwnGame(const char * szName) : p(EngineTest::CreateGame(szName, 0, true, 1)) {}
    ~OwnGame() {
        if (p) {
            EngineTest::CloseGame(p);
        }
    }
    void Run(int nFrames) {
        for (int i = 0; i < nFrames; i++) {
            D2Game::GAME::Server::ServerGameLoop(p);
        }
    }
};

// What the client's answer to the act's data does (it asks to join the act it was told to load).
void Arrive(TestPlayer & tPlayer) {
    tPlayer.Drain();
    D2Game::GAME::Clients::SetConnectionState(tPlayer.pClient, 4);
}

int LevelOf(UNIT * pUnit) {
    ROOM * pRoom = D2Common::Units::UnitGetRoom(pUnit);
    return pRoom ? (int)Dungeon::DrlgRoomGetLevelIdFromRoom(pRoom) : 0;
}

int MonstersIn(::SGAMEDATA * pGame, int eLevel) {
    int nFound = 0;
    for (UNIT * pUnit : pGame->pUnitList[UNIT_MONSTER]) {
        for (; pUnit; pUnit = pUnit->pListNext) {
            nFound += LevelOf(pUnit) == eLevel;
        }
    }
    return nFound;
}

// Breaks chests beside the player until one drops something.
bool ChestDrops(::SGAMEDATA * pGame, UNIT * pPlayer) {
    for (int i = 0; i < 30; i++) {
        POINT tSpot;
        D2Common::Units::GetCoords(pPlayer, &tSpot);
        UNIT * pChest = D2Game::UNIT::SUnit::CreateUnit(UNIT_OBJECT, 1, tSpot.x, tSpot.y, pGame, D2Common::Units::UnitGetRoom(pPlayer), 1, OBJECT_MODE_OPENED, 0);
        if (!pChest) {
            return false;
        }
        pChest->uTypeData.pUnitDataObject->nShrineId = 1;
        D2Game::Objects::ObjectsMode::KillUnit(pGame, pChest);
        if (UnitGetMode(pChest) == OBJECT_MODE_SPECIAL0) {
            return true;
        }
    }
    return false;
}

std::vector<UNIT *> RedPortals(::SGAMEDATA * pGame) {
    std::vector<UNIT *> aFound;
    for (UNIT * pUnit : pGame->pUnitList[UNIT_OBJECT]) {
        for (; pUnit; pUnit = pUnit->pListNext) {
            if (UnitGetClass(pUnit) == 0x3c) {
                aFound.push_back(pUnit);
            }
        }
    }
    return aFound;
}

}  // namespace added_act

using namespace added_act;

TEST_CASE("added act: without the table there are the original five") {
    ENGINE_TEST_REQUIRE_DATA();
    if (HasModActs()) {
        return;
    }
    CHECK(Tbl::GetActCount() == 5);
    CHECK(Tbl::GetLine(kActVI) == nullptr);
    CHECK(Tbl::GetLine(-1) == nullptr);
    for (int i = 0; i < NUM_ACTS; i++) {
        CHECK(LikeAct(i) == i);
    }
    CHECK(Tbl::GetActOfAddedTown(LEVEL_Harrogath) == -1);
    CHECK(D2Common::Drlg::LevelCheckIfLevelIsTown(LEVEL_Harrogath));
    CHECK_FALSE(D2Common::Drlg::LevelCheckIfLevelIsTown(kTownVI));
}

TEST_CASE("added act: the table's rows are the acts after the fifth") {
    ENGINE_TEST_REQUIRE_DATA();
    if (HasModActs()) {
        return;
    }
    ReloadAfter tReload;
    ModActs tMod(TwoActs());
    REQUIRE(tMod.tArchive.p != nullptr);
    CHECK(Tbl::GetActCount() == 7);
    CHECK(LikeAct(kActVI) == ACT_V);
    CHECK(LikeAct(kActVII) == ACT_I);
    CHECK((int)Dungeon::GetTownLevelIdFromActNo(kActVI) == kTownVI);
    CHECK((int)Dungeon::GetTownLevelIdFromActNo(ACT_V) == LEVEL_Harrogath);
    CHECK(D2Common::Drlg::LevelCheckIfLevelIsTown(kTownVII));
    CHECK_FALSE(D2Common::Drlg::LevelCheckIfLevelIsTown(kMoorVII));
    CHECK(D2Common::Drlg::DrlgGetActNum(kFieldVI) == kActVI);
    CHECK(D2Common::Drlg::DrlgGetActNum(kDenVII) == kActVII);
    // Blank cells: Act V's numbers.
    const D2AddedActTxt * pVII = Tbl::GetLine(kActVII);
    REQUIRE(pVII != nullptr);
    CHECK(pVII->nStartLevel == 32);
    CHECK(pVII->nItemLevel == 45);
    CHECK(pVII->nChestLevelMin == 0);
    // No treasure classes of its own: those of the act it is like.
    CHECK(MonTbls::GetChestTreasureClass(0, kActVII, 1) == MonTbls::GetChestTreasureClass(0, ACT_I, 1));
    CHECK(MonTbls::GetChestTreasureClass(0, kActVI, 1) == MonTbls::GetChestTreasureClass(0, ACT_V, 1));
}

TEST_CASE("added act: a row whose town is not a level of its act ends the table") {
    ENGINE_TEST_REQUIRE_DATA();
    if (HasModActs()) {
        return;
    }
    ReloadAfter tReload;
    {
        ModActs tMod({Row(kTownVII, 1), Row(kTownVII, 1)});
        CHECK(Tbl::GetActCount() == 5);
    }
    {
        ModActs tMod({Row(LEVEL_Harrogath, 1)});
        CHECK(Tbl::GetActCount() == 5);
    }
    {
        ModActs tMod({Row(kTownVI, 9), Row(4000, 1)});
        CHECK(Tbl::GetActCount() == 6);
        CHECK(LikeAct(kActVI) == ACT_V);   // no such act to be like
    }
}

TEST_CASE("added act: addedact.txt compiles to the same rows") {
    ENGINE_TEST_REQUIRE_DATA();
    if (HasModActs()) {
        return;
    }
    const std::string szTxt =
        "Act\tTown\tLike\tStartLevel\tItemLevel\tChestLevelMin\tChestLevelMax\tPortalLevel\tPortalQuest\r\n"
        "The Isles\t137\t3\t60\t70\t138\t138\t109\t40\r\n"
        "Beyond\t139\t\t\t\t\t\t\t\r\n";
    ReloadAfter tReload;
    ModLevels tLevels;
    Archive tArchive("added_act_txt.mpq", "DATA\\GLOBAL\\EXCEL\\addedact.txt", std::vector<uint8_t>(szTxt.begin(), szTxt.end()));
    REQUIRE(tArchive.p != nullptr);
    Tbl::Load(nullptr, 1);
    CHECK(Tbl::GetActCount() == 7);
    if (const D2AddedActTxt * p = Tbl::GetLine(kActVI)) {
        CHECK(std::string(p->szName) == "The Isles");
        CHECK(p->nTown == 137);
        CHECK(p->nLike == 3);
        CHECK(p->nStartLevel == 60);
        CHECK(p->nItemLevel == 70);
        CHECK(p->nChestLevelMin == 138);
        CHECK(p->nChestLevelMax == 138);
        CHECK(p->nPortalLevel == LEVEL_Harrogath);
        CHECK(p->nPortalQuest == QUEST_EveOfDestruction);
    }
    CHECK(LikeAct(kActVI) == ACT_III);
    CHECK(LikeAct(kActVII) == ACT_V);
}

TEST_CASE("added act: a player goes through the portal, plays there and comes back from a save") {
    ENGINE_TEST_REQUIRE_DATA();
    if (HasModActs()) {
        return;
    }
    ReloadAfter tReload;
    ModActs tMod(TwoActs());
    REQUIRE(Tbl::GetActCount() == 7);
    std::vector<uint8_t> aSave;
    {
        OwnGame tGame("act6");
        REQUIRE(tGame.p != nullptr);
        TestPlayer tPlayer(tGame.p, PLAYERCLASS_AMAZON, "traveller");
        REQUIRE(tPlayer.Ok());
        UNIT * pUnit = tPlayer.pUnit;

        // The portal waits for a player who has done its quest, in its level.
        tGame.Run(30);
        CHECK(RedPortals(tGame.p).empty());
        D2Game::GAME::Level::InitLevel(tGame.p, pUnit, kPortalLevel, 0);
        REQUIRE(LevelOf(pUnit) == kPortalLevel);
        tGame.Run(30);
        CHECK(RedPortals(tGame.p).empty());
        D2BitBufferStrc * pQuests = D2Game::Quests::QUESTS::GetQuestBitBuffer(tGame.p, pUnit);
        D2Common::QuestRecord::SetQuestState(pQuests, QUEST_DenOfEvil, QUESTSTATE_Completed);
        tGame.Run(60);
        const std::vector<UNIT *> aPortals = RedPortals(tGame.p);
        REQUIRE(aPortals.size() == 1);   // and only one
        UNIT * pPortal = aPortals[0];
        CHECK(LevelOf(pPortal) == kPortalLevel);
        CHECK((int)D2GetPortalLevelId(pPortal->uTypeData.pUnitDataObject) == kTownVI);

        // Through it.
        D2ObjectOperateFnArg tOperate = {};
        tOperate.sArg.pGame = tGame.p;
        tOperate.sArg.hObject = pPortal;
        tOperate.hPlayer = pUnit;
        tOperate.nObjectClassId = 0x3c;
        D2Common::QuestRecord::UnsetQuestState(pQuests, QUEST_DenOfEvil, QUESTSTATE_Completed);
        D2Game::Objects::ObjectsMode::OperateFuncPortal(&tOperate);
        CHECK(LevelOf(pUnit) == kPortalLevel);   // not without the quest
        D2Common::QuestRecord::SetQuestState(pQuests, QUEST_DenOfEvil, QUESTSTATE_Completed);
        tPlayer.Drain();
        D2Game::Objects::ObjectsMode::OperateFuncPortal(&tOperate);
        REQUIRE(LevelOf(pUnit) == kTownVI);
        CHECK(pUnit->nAct == kActVI);
        CHECK(D2Game::GAME::Clients::GetAct(tPlayer.pClient) == kActVI);
        CHECK(Dungeon::DungeonTestRoomTown(D2Common::Units::UnitGetRoom(pUnit)));
        // 0x03 LoadAct: the act, then the map seed and the town.
        const std::vector<uint8_t> tLoad = D2GamePlayersTest::FindFramedPacket(tPlayer.Drain(), 0x03, 12);
        REQUIRE(tLoad.size() == 12);
        CHECK(tLoad[1] == kActVI);
        CHECK(D2GamePlayersTest::ReadU16(&tLoad[6]) == kTownVI);
        D2WaypointStrc * pWaypoints = D2Game::PLAYER::PlayerMsg::GetWaypointsForCurrentDifficulty(tGame.p, pUnit);
        CHECK(D2Common::Waypoints::WaypointRecordTestFlag(pWaypoints, kWaypointVI));
        Arrive(tPlayer);
        tGame.Run(60);
        CHECK(LevelOf(pUnit) == kTownVI);

        // Every added level generates and runs. How many monsters stand near the player is chance, and
        // can be none at the entrance of the cave, so they are counted by act.
        int nMonsters[2] = {};
        for (int eLevel : {kFieldVI, kSouthVI, kTownVII, kMoorVII, kDenVII}) {
            CAPTURE(eLevel);
            D2Game::GAME::Level::InitLevel(tGame.p, pUnit, eLevel, 0);
            REQUIRE(LevelOf(pUnit) == eLevel);
            Arrive(tPlayer);
            tGame.Run(60);
            CHECK(LevelOf(pUnit) == eLevel);
            if (eLevel != kTownVII) {
                nMonsters[pUnit->nAct - kActVI] += MonstersIn(tGame.p, eLevel);
            }
            tPlayer.Drain();
        }
        CHECK(nMonsters[0] > 0);
        CHECK(nMonsters[1] > 0);
        CHECK(tGame.p->pMonsterRegion[kDenVII]->nAct == kActVII);
        CHECK(ChestDrops(tGame.p, pUnit));
        // The act left behind goes to sleep: its units are kept on its own inactive list.
        tGame.Run(400);
        CHECK(GameInactiveUnits(tGame.p, kActVI) != nullptr);
        for (int i = 0; i < NUM_ACTS; i++) {
            CAPTURE(i);
            CHECK((i == 0) == (tGame.p->pInactiveUnitList[i] != nullptr));
        }

        // Back to the first added act, and the save.
        D2Game::GAME::Level::InitLevel(tGame.p, pUnit, kTownVI, 0);
        REQUIRE(LevelOf(pUnit) == kTownVI);
        Arrive(tPlayer);
        tGame.Run(30);
        aSave = tPlayer.Save();
        // And home to the original game.
        D2Game::GAME::Level::InitLevel(tGame.p, pUnit, LEVEL_Harrogath, 0);
        CHECK(LevelOf(pUnit) == LEVEL_Harrogath);
        Arrive(tPlayer);
        tGame.Run(30);
    }
    REQUIRE(aSave.size() > kSaveActOffset);
    CHECK(aSave[kSaveActOffset] == (0x80 | kActVI));
    {
        OwnGame tGame("act6b");
        REQUIRE(tGame.p != nullptr);
        TestPlayer tPlayer(tGame.p, aSave.data(), (uint32_t)aSave.size(), PLAYERCLASS_AMAZON, "traveller");
        REQUIRE(tPlayer.Ok());
        CHECK(LevelOf(tPlayer.pUnit) == kTownVI);
        CHECK(D2Common::Waypoints::WaypointRecordTestFlag(D2Game::PLAYER::PlayerMsg::GetWaypointsForCurrentDifficulty(tGame.p, tPlayer.pUnit), kWaypointVI));
        tGame.Run(30);
    }
    // Without the table the character is back in Act I, as in 1.14d for an act it does not know.
    tMod.tLevels.aLevels[kTownVI].Act = 0;
    Tbl::Load(nullptr, 0);
    REQUIRE(Tbl::GetActCount() == 5);
    {
        OwnGame tGame("act6c");
        REQUIRE(tGame.p != nullptr);
        TestPlayer tPlayer(tGame.p, aSave.data(), (uint32_t)aSave.size(), PLAYERCLASS_AMAZON, "traveller");
        REQUIRE(tPlayer.Ok());
        CHECK(LevelOf(tPlayer.pUnit) == LEVEL_RogueEncampment);
    }
}
