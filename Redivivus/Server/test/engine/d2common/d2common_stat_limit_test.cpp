// Redivivus' own code, not recovered from any Blizzard binary.
//
// Stat tables longer than 1.14d's 511 rows (docs/stat-limit.md): how a stat id is spelled in a bit
// stream (StatIdStream.inline.h), and items and characters with stats past row 511 through a save
// and back. A table of up to 511 rows must still be written bit for bit as 1.14d writes it.
#include "Source/globals/globals.h"
#include "Source/D2Common/D2Common.h"
#include "Source/D2Common/D2UnitStrc.h"
#include "Source/D2Common/D2BitBufferStrc.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Stats/StatIdStream.inline.h"
#include "Source/D2Common/Stats/StatsEx.h"
#include "Source/D2Game/Player/PlayerSave2.h"
#include "Source/Fog/BitBuffer.h"
#include "Redivivus/Server/test/engine/d2common/d2common_items.h"
#include "Redivivus/Server/test/engine/engine_test.h"

#include <stdint.h>
#include <string.h>

#include <vector>

namespace CItems = D2Common::ITEMS::Items;
namespace SE = D2Common::Stats::StatsEx;

namespace {

// The stat table with nRows rows until the end of the scope: the loaded rows below
// STAT_ID_ESCAPE, then copies of nTemplate's. Without the MPQs every row is zero.
struct TableOfRows {
    D2DataTableTxtStrc * t;
    int nOldRows;
    D2ItemStatCostTxt * pOldTable;
    std::vector<D2ItemStatCostTxt> aRows;

    explicit TableOfRows(int nRows, int nTemplate = 0) : t(CItems::sgptDataTable), nOldRows(t->nNumStats), pOldTable(t->pTxtItemStatCost) {
        D2ItemStatCostTxt tRow;
        memset(&tRow, 0, sizeof(tRow));
        if (nTemplate < nOldRows) {
            tRow = pOldTable[nTemplate];
        }
        aRows.assign((size_t)nRows, tRow);
        for (int i = 0; i < nOldRows && i < nRows && i < STAT_ID_ESCAPE; i++) {
            aRows[(size_t)i] = pOldTable[i];
        }
        t->nNumStats = nRows;
        t->pTxtItemStatCost = aRows.data();
    }
    ~TableOfRows() {
        t->nNumStats = nOldRows;
        t->pTxtItemStatCost = pOldTable;
    }
    TableOfRows(const TableOfRows &) = delete;
    TableOfRows & operator=(const TableOfRows &) = delete;
};

struct Stream {
    uint8_t a[0x400];
    D2BitBufferStrc t;
    Stream() {
        memset(a, 0, sizeof(a));
        Rewind();
    }
    void Rewind() { Fog::BitBuffer::InitBitBuffer(&t, a, (uint32_t)sizeof(a)); }
    int Bits() const { return (int)(t.nCurByte * 8 + t.nCurBit); }
};

const uint32_t kVersion = 0x60;
D2StatListExStrc * const kSaveForm = reinterpret_cast<D2StatListExStrc *>(static_cast<uintptr_t>(1));

std::vector<uint8_t> SaveItem(UNIT * pItem) {
    std::vector<uint8_t> a(0x400);
    const int32_t n = CItems::SerializeItem(pItem, a.data(), a.size(), kSaveForm, FALSE, FALSE);
    REQUIRE(n > 0);
    a.resize((size_t)n);
    return a;
}

UNIT * LoadItem(std::vector<uint8_t> a) {
    UNIT * pItem = D2cNewItemOfCode("hax");
    int nError = -1;
    uint32_t nSockets = 0;
    const int32_t n = CItems::LoadFromSaveData(pItem, a.data(), a.size(), 1, &nSockets, kVersion, &nError);
    CHECK(nError == 0);
    CHECK(n == (int32_t)a.size());
    return pItem;
}

D2StatListExStrc * ModList(UNIT * pItem) {
    return SE::StatsGetListWithStateOrFlag(pItem, UNIT_STATE_NONE, 0x40);
}

UNIT * MagicAxe() {
    UNIT * pAxe = D2cNewItemOfCode("hax", QUALITY_MAGIC);
    D2cItemFlag(pAxe, ITEM_FLAG_IDENTIFIED);
    CItems::SetItemDataItemVersion(pAxe, 101);
    SE::SetUnitStat(pAxe, STATS_MAXDURABILITY, 28, 0);
    SE::SetUnitStat(pAxe, STATS_DURABILITY, 20, 0);
    D2StatListExStrc * p = (D2StatListExStrc *)SE::AllocStatList(nullptr, 0x40, 0, UNIT_ITEM, 1);
    SE::AttachStatListToUnit(pAxe, p, 1);
    SE::SetStatValue(p, STATS_ITEM_GOLDBONUS, 25, 0);
    return pAxe;
}

}  // namespace

TEST_CASE("stat limit: a table of up to 511 rows spells every id in 9 bits, as 1.14d does") {
    TableOfRows tTable(MAX_STATS_CLASSIC);
    for (int nStat : {0, 1, 358, 509, 510}) {
        CAPTURE(nStat);
        Stream s, sOriginal;
        D2Common::Stats::WriteStatIdInline(&s.t, nStat);
        D2Common::Stats::WriteStatListEndInline(&s.t);
        Fog::BitBuffer::WriteValueToBitBuffer(&sOriginal.t, nStat, 9);
        Fog::BitBuffer::WriteValueToBitBuffer(&sOriginal.t, 0x1ff, 9);
        CHECK(s.Bits() == 18);
        CHECK(memcmp(s.a, sOriginal.a, sizeof(s.a)) == 0);
        s.Rewind();
        CHECK(D2Common::Stats::ReadStatIdInline(&s.t) == nStat);
        CHECK(D2Common::Stats::ReadStatIdInline(&s.t) == STATS_NONE);
    }
}

TEST_CASE("stat limit: a longer table escapes the ids from 510 up and keeps the others") {
    TableOfRows tTable(MAX_STATS);
    struct { int nStat; int nBits; } const aIds[] = {{0, 9}, {358, 9}, {509, 9}, {510, 25}, {511, 25}, {512, 25}, {MAX_STATS - 1, 25}};
    Stream s;
    for (const auto & t : aIds) {
        CAPTURE(t.nStat);
        const int nBefore = s.Bits();
        D2Common::Stats::WriteStatIdInline(&s.t, t.nStat);
        CHECK(s.Bits() - nBefore == t.nBits);
    }
    D2Common::Stats::WriteStatListEndInline(&s.t);
    s.Rewind();
    for (const auto & t : aIds) {
        CHECK(D2Common::Stats::ReadStatIdInline(&s.t) == t.nStat);
    }
    CHECK(D2Common::Stats::ReadStatIdInline(&s.t) == STATS_NONE);
}

TEST_CASE("stat limit: an item keeps its stats past row 511 through a save") {
    ENGINE_TEST_REQUIRE_DATA();
    UNIT * pAxe = MagicAxe();
    const std::vector<uint8_t> aClassic = SaveItem(pAxe);

    TableOfRows tTable(MAX_STATS, STATS_ITEM_GOLDBONUS);
    // Without a stat past 509 the longer table writes the same bytes and reads the old ones.
    CHECK(SaveItem(pAxe) == aClassic);
    UNIT * pOld = LoadItem(aClassic);
    CHECK(SE::GetBaseStatValue(ModList(pOld), STATS_ITEM_GOLDBONUS, 0) == 25);

    const int aStats[] = {510, 511, 512, 700, MAX_STATS - 1};
    for (int nStat : aStats) {
        SE::SetStatValue(ModList(pAxe), (eD2UnitStat)nStat, nStat % 90 + 1, 0);
    }
    const std::vector<uint8_t> aLong = SaveItem(pAxe);
    UNIT * pCopy = LoadItem(aLong);
    CHECK(SE::GetBaseStatValue(ModList(pCopy), STATS_ITEM_GOLDBONUS, 0) == 25);
    for (int nStat : aStats) {
        CAPTURE(nStat);
        CHECK(SE::GetBaseStatValue(ModList(pCopy), (eD2UnitStat)nStat, 0) == nStat % 90 + 1);
    }
    CHECK(SaveItem(pCopy) == aLong);
    D2cFreeItem(pCopy);
    D2cFreeItem(pOld);
    D2cFreeItem(pAxe);
}

TEST_CASE("stat limit: a character keeps its stats past row 511 through a save") {
    ENGINE_TEST_REQUIRE_DATA();
    // Rows like strength: Save Bits of the character file (CSvBits), no param.
    TableOfRows tTable(MAX_STATS, STATS_STRENGTH);
    UNIT * pFrom = D2cNewUnit(UNIT_PLAYER, 0, 1);
    UNIT * pTo = D2cNewUnit(UNIT_PLAYER, 0, 2);
    const int aStats[] = {STATS_STRENGTH, 510, 511, 700, MAX_STATS - 1};
    for (int nStat : aStats) {
        SE::SetUnitStat(pFrom, (eD2UnitStat)nStat, nStat % 90 + 1, 0);
    }
    uint8_t a[0x200];
    memset(a, 0, sizeof(a));
    uint8_t * pEnd = a;
    REQUIRE(D2Game::PLAYER::PlayerSave2::SaveStats(nullptr, pFrom, &pEnd, a + sizeof(a)) == 0);
    short * pRead = (short *)a;
    REQUIRE(D2Game::PLAYER::PlayerSave2::ReadStats(nullptr, pTo, &pRead, (short *)(a + sizeof(a)), kVersion, 0) == 0);
    CHECK((uint8_t *)pRead == pEnd);
    for (int nStat : aStats) {
        CAPTURE(nStat);
        CHECK(SE::GetUnitStat(pTo, (eD2UnitStat)nStat, 0) == nStat % 90 + 1);
    }
    D2cFreeUnit(pTo);
    D2cFreeUnit(pFrom);
}
