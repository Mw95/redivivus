// Redivivus' own code, not recovered from any Blizzard binary.
//
// The game's NPC records (sunitproxy AllocNpcControl, 1.14d halts when monstats.txt has more than 64
// interactable rows): a mod's table with more of them, from the game's creation to its end.
#include "Redivivus/Server/test/engine/d2game_units/units_world.h"

#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Skills/Skills.h"
#include "Source/D2Game/Unit/sunitproxy.h"

#include <vector>

namespace npc2_limit {

namespace Proxy = D2Game::UNIT::sunitproxy;

constexpr int32_t kSkeleton1 = 0;
constexpr int32_t kAkara = 0x94;
constexpr int kOriginalLimit = 64;

int StockRows() {
    return D2Common::ITEMS::Items::sgptDataTable->nMonsterStats;
}

int InteractRows() {
    int n = 0;
    for (int i = 0; i < StockRows(); i++) {
        n += D2Common::DATATBLS::MonsterTbls::MonsterClassTestFlag(i, MONFLAG_INTERACT) != 0;
    }
    return n;
}

// monstats.txt with copies of Akara's row added until it has nNpcs interactable rows. The loaded
// table is put back.
struct GrownMonStats {
    D2MonStatsTxt * pSaved = D2Common::ITEMS::Items::sgptDataTable->ptMonsterStats;
    int nSaved = D2Common::ITEMS::Items::sgptDataTable->nMonsterStats;
    std::vector<D2MonStatsTxt> aRows;

    explicit GrownMonStats(int nNpcs) : aRows(pSaved, pSaved + nSaved) {
        aRows.resize(nSaved + nNpcs - InteractRows(), pSaved[kAkara]);
        D2Common::ITEMS::Items::sgptDataTable->ptMonsterStats = aRows.data();
        D2Common::ITEMS::Items::sgptDataTable->nMonsterStats = (int)aRows.size();
    }
    ~GrownMonStats() {
        D2Common::ITEMS::Items::sgptDataTable->ptMonsterStats = pSaved;
        D2Common::ITEMS::Items::sgptDataTable->nMonsterStats = nSaved;
    }
};

// A town room of the game with a free spot, for one NPC.
UNIT * SpawnInTown(::SGAMEDATA * pGame, int32_t nClass) {
    D2Game::GAME::Level::EnsureDrlgActLoaded(pGame, 0);
    int nX = 0;
    int nY = 0;
    ROOM * pRoom = D2Common::DUNGEON::Dungeon::SpawnUnit(pGame->pAct[0], LEVEL_RogueEncampment, 0, &nX, &nY, 1);
    return pRoom ? D2Game::Monsters::Spawn::SpawnMonster(pGame, pRoom, nClass, nX + 2, nY, MMODE_NEUTRAL) : nullptr;
}

}  // namespace npc2_limit

using namespace npc2_limit;

TEST_CASE("npc2: a game has a record for every interactable monstats.txt row, past 1.14d's 64") {
    ENGINE_TEST_REQUIRE_DATA();
    const int nStockRows = StockRows();
    REQUIRE(InteractRows() < kOriginalLimit);
    // 64 fills 1.14d's array, 65 is the first it halts on, 1000 a big mod.
    for (int nNpcs : {kOriginalLimit, kOriginalLimit + 1, 1000}) {
        CAPTURE(nNpcs);
        GrownMonStats tGrown(nNpcs);
        ::SGAMEDATA * pGame = EngineTest::CreateGame("npc-limit", 0, true, 1);
        REQUIRE(pGame != nullptr);
        CHECK(pGame->pNpcControl->nNpcCount == nNpcs);

        int nIndex = -1;
        int nMissing = 0;
        for (int nClass = nStockRows; nClass < StockRows(); nClass++) {
            D2GameNpcStrc * pNpc = Proxy::GetGameNpcbyClassId(pGame, nClass, &nIndex);
            nMissing += !(pNpc && pNpc->nMonStatsId == nClass && pNpc->pInventory);
        }
        CHECK(nMissing == 0);
        CHECK(nIndex == nNpcs - 1);

        // A class with no record: none for a monster, an empty one (not a halt) for class 0.
        CHECK(Proxy::GetGameNpcbyClassId(pGame, 1, &nIndex) == nullptr);
        D2GameNpcStrc * pEmpty = Proxy::GetGameNpcbyClassId(pGame, kSkeleton1, &nIndex);
        REQUIRE(pEmpty != nullptr);
        CHECK(pEmpty->pInventory == nullptr);

        // Akara still has her store, and the last added NPC stands in town with its own inventory.
        D2GameNpcStrc * pAkara = Proxy::GetGameNpcbyClassId(pGame, kAkara, &nIndex);
        REQUIRE(pAkara != nullptr);
        CHECK(pAkara->sTrade.bHasStore == 1);
        CHECK(pAkara->sTrade.nTradeList1 > 0);
        const int32_t nLast = StockRows() - 1;
        UNIT * pUnit = SpawnInTown(pGame, nLast);
        REQUIRE(pUnit != nullptr);
        CHECK(pUnit->nClassId == nLast);
        CHECK(pUnit->pInventory == Proxy::GetNpcInventory(pGame, nLast));
        CHECK(pUnit->pInventory != nullptr);
        CHECK(EngineTest::CloseGame(pGame));
    }
}
