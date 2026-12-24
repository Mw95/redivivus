// Redivivus' own code, not recovered from any Blizzard binary.
//
// npcmenu.txt and npcstock.txt (NpcMenuTbls): the menu, store and services of an NPC a mod adds. The
// cases open a small archive of their own with the two tables, as a mod's would hold them, and play
// against a town where the added NPCs are copies of Akara's monstats.txt row.
#include "Redivivus/Server/test/engine/cmp4/cmp4_mpq.h"
#include "Redivivus/Server/test/engine/d2game_items/npc_fixture.h"

#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/DataTbls/NpcMenuTbls.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Logging/ProfCore.data.h"
#include "Source/Fog/Src/Excel/Excel.h"
#include "Source/Storm/Source/SFile.h"

#include <string>
#include <vector>

using namespace d2game_items;

namespace npc2_table {

namespace Tbl = D2Common::DATATBLS::NpcMenuTbls;
namespace F = Storm::Source::SFile;

constexpr uint16_t kGossipA = 100;
constexpr uint16_t kGossipB = 101;
constexpr uint16_t kUnknownString = 0x1506;

template <typename T>
std::vector<uint8_t> Bin(const std::vector<T> & aRows) {
    std::vector<uint8_t> v;
    cmp4_mpq::Append32(v, (uint32_t)aRows.size());
    const uint8_t * p = (const uint8_t *)aRows.data();
    v.insert(v.end(), p, p + aRows.size() * sizeof(T));
    return v;
}

// The two tables as loaded from an archive with the files; the destructor loads them without it,
// which leaves none, as in the original game.
struct ModTables {
    static constexpr const char * kPath = "npc2_table.mpq";
    ARCHIVEREC * pArchive = nullptr;

    explicit ModTables(const std::vector<cmp4_mpq::Entry> & aFiles) {
        if (cmp4_mpq::WriteFile(kPath, cmp4_mpq::BuildMpq(aFiles))) {
            F::SFileOpenArchive((char *)kPath, 0x7900, 0, &pArchive);
        }
        Tbl::AllocTables(nullptr);
    }
    ModTables(const std::vector<D2NpcMenuTxt> & aMenu, const std::vector<D2NpcStockTxt> & aStock)
        : ModTables({cmp4_mpq::Make("DATA\\GLOBAL\\EXCEL\\npcmenu.bin", Bin(aMenu)),
                     cmp4_mpq::Make("DATA\\GLOBAL\\EXCEL\\npcstock.bin", Bin(aStock))}) {}
    ~ModTables() {
        if (pArchive) {
            F::SFileCloseArchive(pArchive);
        }
        remove(kPath);
        Tbl::AllocTables(nullptr);
    }
};

// monstats.txt with nAdded copies of Akara's row at its end. The loaded table is put back.
struct AddedNpcs {
    D2MonStatsTxt * pSaved = D2Common::ITEMS::Items::sgptDataTable->ptMonsterStats;
    int nSaved = D2Common::ITEMS::Items::sgptDataTable->nMonsterStats;
    std::vector<D2MonStatsTxt> aRows;

    explicit AddedNpcs(int nAdded) : aRows(pSaved, pSaved + nSaved) {
        aRows.resize(nSaved + nAdded, pSaved[kAkara]);
        D2Common::ITEMS::Items::sgptDataTable->ptMonsterStats = aRows.data();
        D2Common::ITEMS::Items::sgptDataTable->nMonsterStats = (int)aRows.size();
    }
    ~AddedNpcs() {
        D2Common::ITEMS::Items::sgptDataTable->ptMonsterStats = pSaved;
        D2Common::ITEMS::Items::sgptDataTable->nMonsterStats = nSaved;
    }
};

// A new game that the item and NPC fixtures use as their town while it lives.
struct ModTown {
    Where tSaved = Town();

    ModTown() {
        Town().pGame = EngineTest::CreateGame("npc-table", 0, true, 1);
        if (Town().pGame) {
            D2Game::GAME::Level::EnsureDrlgActLoaded(Town().pGame, 0);
            Town().pRoom = D2Common::DUNGEON::Dungeon::SpawnUnit(Town().pGame->pAct[0], LEVEL_RogueEncampment, 0, &Town().nX, &Town().nY, 1);
        }
    }
    ~ModTown() {
        if (Town().pGame) {
            EngineTest::CloseGame(Town().pGame);
        }
        Town() = tSaved;
    }
};

D2NpcMenuTxt MenuRow(int32_t nNpc, int32_t nStoreLike) {
    D2NpcMenuTxt t = {};
    t.nNpc = nNpc;
    t.nStoreLike = nStoreLike;
    t.nAct = 1;
    return t;
}

D2NpcStockTxt StockRow(int32_t nNpc, const char * szCode, uint8_t nCount, uint8_t bPermanent) {
    D2NpcStockTxt t = {};
    t.nNpc = nNpc;
    t.nItem = ClassIdOf(szCode);
    t.nMin = nCount;
    t.nMax = nCount;
    t.bPermanent = bPermanent;
    return t;
}

UNIT * StoreItem(UNIT * pNpc, const char * szCode) {
    for (UNIT * pItem = Inv::GetFirstItem(InvOf(pNpc)); pItem; pItem = Inv::GetNextItem(pItem)) {
        if (pItem->nClassId == ClassIdOf(szCode)) {
            return pItem;
        }
    }
    return nullptr;
}

void Prepare(Hero & tHero, int32_t nGold) {
    SetStat(tHero.pPlayer, STATS_LEVEL, 10);  // the wand and cap are within the store level
    SetStat(tHero.pPlayer, STATS_STRENGTH, 200);
    SetStat(tHero.pPlayer, STATS_DEXTERITY, 200);
    SetStat(tHero.pPlayer, STATS_GOLD, nGold);
    SetStat(tHero.pPlayer, STATS_GOLDBANK, 0);
}

}  // namespace npc2_table

using namespace npc2_table;

TEST_CASE("npc2: npcmenu and npcstock are optional, and leave the original NPCs alone") {
    ENGINE_TEST_REQUIRE_DATA();
    int nStock = -1;
    CHECK(Tbl::GetLine(kAkara) == nullptr);
    CHECK(Tbl::GetStock(&nStock) == nullptr);
    CHECK(nStock == 0);
    CHECK(Tbl::GetVendorClass(kGheed) == kGheed);

    const int32_t nNew = D2Common::ITEMS::Items::sgptDataTable->nMonsterStats;
    D2NpcMenuTxt tSmith = MenuRow(nNew, kCharsi);
    tSmith.bTrade = 1;
    tSmith.bRepair = 1;
    tSmith.nAct = 9;
    tSmith.aGossip[1] = kGossipA;
    tSmith.aGossip[2] = kUnknownString;
    tSmith.aGossip[4] = kGossipB;
    D2NpcMenuTxt tTalker = MenuRow(nNew + 1, -1);
    tTalker.bRepair = 1;
    D2NpcMenuTxt tSecond = MenuRow(nNew, kGheed);
    D2NpcMenuTxt tAkara = MenuRow(kAkara, kGheed);
    tAkara.bGamble = 1;
    D2NpcStockTxt tStock = StockRow(nNew, "hax", 3, 0);
    tStock.nMax = 1;
    ModTables tMod({tAkara, tSmith, tTalker, tSecond}, {tStock});
    REQUIRE(tMod.pArchive != nullptr);

    CHECK(Tbl::GetLine(kAkara) == nullptr);
    CHECK(Tbl::GetLine(-1) == nullptr);
    CHECK(Tbl::GetVendorClass(kAkara) == kAkara);
    const D2NpcMenuTxt * pSmith = Tbl::GetLine(nNew);
    REQUIRE(pSmith != nullptr);
    CHECK(pSmith->nStoreLike == kCharsi);
    CHECK(pSmith->nAct == 1);
    CHECK(pSmith->aGossip[0] == kGossipA);
    CHECK(pSmith->aGossip[1] == kGossipB);
    CHECK(pSmith->aGossip[2] == 0);
    CHECK(Tbl::GetVendorClass(nNew) == kCharsi);
    // Repair needs a trade screen.
    REQUIRE(Tbl::GetLine(nNew + 1) != nullptr);
    CHECK(Tbl::GetLine(nNew + 1)->bRepair == 0);
    CHECK(Tbl::GetVendorClass(nNew + 1) == nNew + 1);
    const D2NpcStockTxt * pStock = Tbl::GetStock(&nStock);
    REQUIRE(nStock == 1);
    CHECK(pStock->nMax == 3);
}

TEST_CASE("npc2: npcmenu.txt and npcstock.txt as text name NPCs and items") {
    ENGINE_TEST_REQUIRE_DATA();
    // The monstats names exist only while monstats.txt itself is compiled: three stand in for them.
    D2TxtLinkStrc *& pLink = D2Common::DATATBLS::MonsterTbls::sgtDataTables.pTxtMonStatsLink;
    D2TxtLinkStrc * pSavedLink = pLink;
    pLink = Fog::Src::Excel::CreateTxtLinkStrc((char *)__FILE__, __LINE__);
    for (const char * szName : {"skeleton1", "zombie1", "newvendor"}) {
        Fog::Src::Excel::ParseStringField(pLink, (char *)szName);
    }
    const std::string sMenu = "npc\tstore like\tact\ttrade\tgamble\trepair\theal\r\n"
                              "newvendor\tzombie1\t3\t1\t1\t0\t1\r\n"
                              "zombie1\t\t2\t0\t0\t0\t0\r\n";
    const std::string sStock = "npc\tcode\tmin\tmax\tmagicmin\tmagicmax\tmagiclvl\tpermanent\r\n"
                               "newvendor\thax\t1\t2\t3\t4\t5\t0\r\n"
                               "newvendor\tzzz\t1\t1\t0\t0\t0\t1\r\n";
    const auto tSavedHeader = gbTxtAllocCountHeader;
    gbTxtAllocCountHeader = 0;
    {
        ModTables tMod({cmp4_mpq::Make("DATA\\GLOBAL\\EXCEL\\npcmenu.txt", std::vector<uint8_t>(sMenu.begin(), sMenu.end())),
                        cmp4_mpq::Make("DATA\\GLOBAL\\EXCEL\\npcstock.txt", std::vector<uint8_t>(sStock.begin(), sStock.end()))});
        const D2NpcMenuTxt * pRow = Tbl::GetLine(2);
        CHECK(pRow != nullptr);
        if (pRow) {
            CHECK(pRow->nStoreLike == 1);
            CHECK(pRow->nAct == 3);
            CHECK(pRow->bTrade == 1);
            CHECK(pRow->bGamble == 1);
            CHECK(pRow->bRepair == 0);
            CHECK(pRow->bHeal == 1);
            CHECK(pRow->aGossip[0] == 0);
        }
        CHECK(Tbl::GetLine(1) != nullptr);
        if (Tbl::GetLine(1)) {
            CHECK(Tbl::GetLine(1)->nStoreLike == -1);
        }
        int nStock = 0;
        const D2NpcStockTxt * pStock = Tbl::GetStock(&nStock);
        CHECK(nStock == 2);
        if (nStock == 2) {
            CHECK(pStock[0].nNpc == 2);
            CHECK(pStock[0].nItem == ClassIdOf("hax"));
            CHECK(pStock[0].nMin == 1);
            CHECK(pStock[0].nMax == 2);
            CHECK(pStock[0].nMagicMin == 3);
            CHECK(pStock[0].nMagicMax == 4);
            CHECK(pStock[0].nMagicLvl == 5);
            CHECK(pStock[1].nItem == -1);
        }
        Tbl::UnloadTables();
    }
    gbTxtAllocCountHeader = tSavedHeader;
    Fog::Src::Excel::FreeTxtLink(pLink);
    pLink = pSavedLink;
}

TEST_CASE("npc2: an added smith trades, sells its own stock, repairs and heals from the tables") {
    ITEMS_TEST_REQUIRE_TOWN();
    const int32_t nSmith = D2Common::ITEMS::Items::sgptDataTable->nMonsterStats;
    const int32_t nShop = nSmith + 1;
    const int32_t nGambler = nSmith + 2;
    const int32_t nNoRow = nSmith + 3;
    D2NpcMenuTxt tSmithRow = MenuRow(nSmith, kCharsi);
    tSmithRow.bTrade = 1;
    tSmithRow.bRepair = 1;
    tSmithRow.bHeal = 1;
    tSmithRow.nAct = 2;
    // A shop that copies no vendor: npcstock.txt alone fills it.
    D2NpcMenuTxt tShopRow = MenuRow(nShop, -1);
    tShopRow.bTrade = 1;
    D2NpcMenuTxt tGamblerRow = MenuRow(nGambler, kGheed);
    tGamblerRow.bGamble = 1;
    D2NpcStockTxt tBad = StockRow(nShop, "hax", 1, 0);
    tBad.nItem = -1;
    ModTables tMod({tSmithRow, tShopRow, tGamblerRow},
                   {StockRow(nSmith, "wnd", 1, 0), StockRow(nShop, "cap", 1, 0), StockRow(nShop, "hp5", 1, 1), tBad});
    REQUIRE(tMod.pArchive != nullptr);
    AddedNpcs tAdded(4);
    ModTown tTown;
    REQUIRE(Town().pRoom != nullptr);

    int nIndex = 0;
    const D2GameNpcStrc * pCharsi = D2Game::UNIT::sunitproxy::GetGameNpcbyClassId(Town().pGame, kCharsi, &nIndex);
    REQUIRE(pCharsi != nullptr);
    {
        Npc tNpc(nSmith);
        REQUIRE(tNpc.Data() != nullptr);
        CHECK(tNpc.Data()->sTrade.nAct == 1);
        CHECK(tNpc.Data()->sTrade.bHasStore == 1);
        CHECK(tNpc.Data()->bGambler == 0);
        CHECK(tNpc.Data()->sTrade.nTradeList1 == pCharsi->sTrade.nTradeList1 + 1);
        CHECK(tNpc.Data()->sTrade.nTradeList2 == pCharsi->sTrade.nTradeList2);
        REQUIRE(tNpc.Txt() != nullptr);
        CHECK(tNpc.Txt()->npc == kCharsi);

        Hero tHero(0, "npc2smith");
        Prepare(tHero, 50000);
        SetStat(tHero.pPlayer, STATS_MAXHP, 100 << 8);
        SetStat(tHero.pPlayer, STATS_HITPOINTS, 10 << 8);
        UNIT * pAxe = GiveItem(tHero.pPlayer, "hax", 0, 0);
        REQUIRE(pAxe != nullptr);
        SetStat(pAxe, STATS_DURABILITY, 1);
        tNpc.Talk(tHero.pPlayer);
        NPC::OnInteractHeal(Town().pGame, tHero.pPlayer, tNpc.pNpc);
        CHECK(Stat(tHero.pPlayer, STATS_HITPOINTS) == 100 << 8);
        tNpc.Menu(tHero.pPlayer, 1);

        // Charsi's stock besides the added wand, which Charsi does not sell.
        UNIT * pStock = StoreItem(tNpc.pNpc, "wnd");
        REQUIRE(pStock != nullptr);
        for (int i = 0; i < pCharsi->sTrade.nTradeList1; i++) {
            CHECK(D2Common::DATATBLS::ItemTbls::ItemsConvertItemCodeToItemClassId(pCharsi->sTrade.pTradeList1[i].dwItemCode) != ClassIdOf("wnd"));
        }
        CHECK(StoreItem(tNpc.pNpc, "aqv") != nullptr);
        const uint32_t nStock = UnitGetId(pStock);
        NPC::HandleBuyConfirmation(Town().pGame, tHero.pPlayer, tNpc.Guid(), nStock, 0, 0, 0, 0);
        CHECK(CountItems(tHero.pPlayer, ClassIdOf("wnd")) == 1);
        CHECK(Stat(tHero.pPlayer, STATS_GOLD) < 50000);

        NPC::ProcessRepair(Town().pGame, tHero.pPlayer, tNpc.Guid(), UnitGetId(pAxe), 0, 0);
        CHECK(Stat(pAxe, STATS_DURABILITY) == D2Common::Stats::StatsEx::StatsGetCurrentMaxDurability(pAxe));
        const int32_t nGold = Stat(tHero.pPlayer, STATS_GOLD);
        NPC::SellItem(Town().pGame, tHero.pPlayer, tNpc.Guid(), UnitGetId(pAxe), ITEM_MODE_INVGRID, 0);
        CHECK(Stat(tHero.pPlayer, STATS_GOLD) > nGold);
        tNpc.Close(tHero.pPlayer);
    }
    {
        Npc tNpc(nShop);
        REQUIRE(tNpc.Data() != nullptr);
        CHECK(tNpc.Data()->sTrade.nTradeList1 == 1);
        CHECK(tNpc.Data()->sTrade.nTradeList2 == 1);
        CHECK(tNpc.Txt()->npc == kAkara);
        Hero tHero(0, "npc2shop");
        Prepare(tHero, 5000);
        UNIT * pAxe = GiveItem(tHero.pPlayer, "hax", 0, 0);
        REQUIRE(pAxe != nullptr);
        SetStat(pAxe, STATS_DURABILITY, 1);
        tNpc.Talk(tHero.pPlayer);
        tNpc.Menu(tHero.pPlayer, 1);
        CHECK(StoreItem(tNpc.pNpc, "cap") != nullptr);
        CHECK(StoreItem(tNpc.pNpc, "hp5") != nullptr);
        CHECK(CountItems(tNpc.pNpc) == 2);
        // No repair column: the smith's service is refused.
        NPC::ProcessRepair(Town().pGame, tHero.pPlayer, tNpc.Guid(), UnitGetId(pAxe), 0, 0);
        CHECK(Stat(pAxe, STATS_DURABILITY) == 1);
        tNpc.Close(tHero.pPlayer);
    }
    {
        Npc tNpc(nGambler);
        REQUIRE(tNpc.Data() != nullptr);
        CHECK(tNpc.Data()->bGambler == 1);
        CHECK(tNpc.Data()->sTrade.pTradeList1 == nullptr);
        Hero tHero(0, "npc2gamb");
        Prepare(tHero, 5000);
        tNpc.Talk(tHero.pPlayer);
        // Trade is not on its menu; gamble opens an inventory for the player.
        tNpc.Menu(tHero.pPlayer, 1);
        CHECK(tNpc.Data()->pProxyInventories == nullptr);
        tNpc.Menu(tHero.pPlayer, 2);
        REQUIRE(tNpc.Data()->pProxyInventories != nullptr);
        CHECK(Inv::GetFirstItem(tNpc.Data()->pProxyInventories->pInventory) != nullptr);
        tNpc.Close(tHero.pPlayer);
    }
    {
        // An added NPC without a row has no store, as before the tables.
        Npc tNpc(nNoRow);
        REQUIRE(tNpc.Data() != nullptr);
        CHECK(tNpc.Data()->sTrade.bHasStore == 0);
        CHECK(tNpc.Txt() == nullptr);
    }
}
