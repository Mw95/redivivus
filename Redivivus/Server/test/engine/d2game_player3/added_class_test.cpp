// Redivivus' own code, not recovered from any Blizzard binary.
//
// Player classes a mod adds after the Assassin (ClassTbls, addedclass.txt). The cases open a small
// archive with the table, as a mod's would hold it, and give charstats.txt a row more: a character
// of class 7 joins, follows the rules of the class it names, and comes back from its save.
#include "Redivivus/Server/test/engine/cmp4/cmp4_mpq.h"
#include "Redivivus/Server/test/engine/d2game_players/player_fixture.h"
#include "Redivivus/Server/test/engine/engine_test.h"

#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/D2CharStatsTxt.h"
#include "Source/D2Common/DataTbls/ClassTbls.h"
#include "Source/D2Common/DataTbls/DataTbls.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Skills/Skills.h"
#include "Source/D2Common/Units/Units.h"
#include "Source/Storm/Source/SFile.h"

#include <stdio.h>
#include <string.h>

#include <string>
#include <vector>

using D2GamePlayersTest::TestPlayer;

namespace added_class {

namespace Tbl = D2Common::DATATBLS::ClassTbls;
namespace F = Storm::Source::SFile;

constexpr int kAdded = NUM_PLAYERCLASS;
constexpr size_t kSaveClassOffset = 0x28;

// Whether the run's own archives (RD_TEST_EXTRA_ARCHIVES) already add classes; the cases then do
// not check what the original tables hold.
bool HasModClasses() {
    return D2Common::ITEMS::Items::sgptDataTable->nTxtCharStatsSize > NUM_PLAYERCLASS;
}

D2AddedClassTxt Row(const char * szToken, const char * szLike) {
    D2AddedClassTxt t = {};
    strcpy(t.szName, "Warlock");
    memcpy(t.szToken, szToken, strlen(szToken));
    memcpy(t.szLike, szLike, strlen(szLike));
    strcpy(t.szStrName, "NoSuchStringKey");
    return t;
}

// The table as loaded from an archive that holds it, and charstats.txt with a copy of a class's row
// for each added one. The destructor puts both back.
struct ModClasses {
    static constexpr const char * kPath = "added_class.mpq";
    D2CharStatsTxt * pSaved = D2Common::ITEMS::Items::sgptDataTable->pTxtCharStats;
    int nSaved = D2Common::ITEMS::Items::sgptDataTable->nTxtCharStatsSize;
    std::vector<D2CharStatsTxt> aCharStats;
    ARCHIVEREC * pArchive = nullptr;

    explicit ModClasses(const std::vector<D2AddedClassTxt> & aRows, int nStatsOf = PLAYERCLASS_NECROMANCER) : aCharStats(pSaved, pSaved + NUM_PLAYERCLASS) {
        std::vector<uint8_t> aBin;
        cmp4_mpq::Append32(aBin, (uint32_t)aRows.size());
        const uint8_t * p = (const uint8_t *)aRows.data();
        aBin.insert(aBin.end(), p, p + aRows.size() * sizeof(D2AddedClassTxt));
        if (cmp4_mpq::WriteFile(kPath, cmp4_mpq::BuildMpq({cmp4_mpq::Make("DATA\\GLOBAL\\EXCEL\\addedclass.bin", aBin)}))) {
            F::SFileOpenArchive((char *)kPath, 0x7900, 0, &pArchive);
        }
        Tbl::Load(nullptr, 0);
        aCharStats.resize(NUM_PLAYERCLASS + aRows.size(), pSaved[nStatsOf]);
        D2Common::ITEMS::Items::sgptDataTable->pTxtCharStats = aCharStats.data();
        D2Common::ITEMS::Items::sgptDataTable->nTxtCharStatsSize = (int)aCharStats.size();
    }
    ~ModClasses() {
        if (pArchive) {
            F::SFileCloseArchive(pArchive);
        }
        remove(kPath);
        Tbl::Load(nullptr, 0);
        D2Common::ITEMS::Items::sgptDataTable->pTxtCharStats = pSaved;
        D2Common::ITEMS::Items::sgptDataTable->nTxtCharStatsSize = nSaved;
    }
};

}  // namespace added_class

using namespace added_class;

TEST_CASE("added class: without the table there are the original seven") {
    ENGINE_TEST_REQUIRE_DATA();
    if (HasModClasses()) {
        return;
    }
    CHECK(Tbl::GetClassCount() == 7);
    CHECK(Tbl::GetLine(kAdded) == nullptr);
    for (int i = 0; i < NUM_PLAYERCLASS; i++) {
        CHECK(Tbl::IsPlayable(i));
        CHECK(PlayerLikeClass(i) == i);
    }
    CHECK_FALSE(Tbl::IsPlayable(kAdded));
    CHECK_FALSE(Tbl::IsPlayable(CLASS_COUNT));
    CHECK_FALSE(Tbl::IsPlayable(0xff));
    CHECK(PlayerLikeClass(-1) == -1);
    CHECK(PlayerLikeClass(CLASS_COUNT) == CLASS_COUNT);
    CHECK(UnitLikeClass(nullptr) == -1);
    CHECK(D2Common::Skills::AmountOfSkillsByClassId(PLAYERCLASS_ASSASSIN) == 30);
    CHECK(D2Common::Skills::AmountOfSkillsByClassId(kAdded) == 0);
    CHECK(D2Common::Skills::AmountOfSkillsByClassId(CLASS_COUNT) == 0);
}

TEST_CASE("added class: the table's rows are the classes after the Assassin") {
    ENGINE_TEST_REQUIRE_DATA();
    D2AddedClassTxt tFirst = Row("wk", "BAR");
    tFirst.aCloseColumn[0] = 2;
    tFirst.aCloseColumn[1] = 1;
    ModClasses tMod({tFirst, Row("XY", "")});
    REQUIRE(tMod.pArchive != nullptr);
    CHECK(Tbl::GetClassCount() == 9);
    const D2AddedClassTxt * pFirst = Tbl::GetLine(kAdded);
    REQUIRE(pFirst != nullptr);
    CHECK(memcmp(pFirst->szToken, "WK  ", 4) == 0);
    CHECK(pFirst->aCloseColumn[0] == 2);
    CHECK(pFirst->aCloseColumn[1] == 1);
    CHECK(pFirst->aCloseColumn[2] == 3);  // blank: the right column
    CHECK(PlayerLikeClass(kAdded) == PLAYERCLASS_BARBARIAN);
    CHECK(PlayerLikeClass(kAdded + 1) == PLAYERCLASS_NECROMANCER);  // names none
    CHECK(Tbl::GetLine(kAdded + 2) == nullptr);
    CHECK(Tbl::IsPlayable(kAdded + 1));
    CHECK_FALSE(Tbl::IsPlayable(kAdded + 2));
    // A key that no string table has shows itself.
    const uint16_t * pwszText = Tbl::GetText(pFirst->szStrName);
    CHECK(std::string(pwszText, pwszText + strlen("NoSuchStringKey")) == "NoSuchStringKey");
}

TEST_CASE("added class: a character joins, follows its class and survives its save") {
    ENGINE_TEST_REQUIRE_DATA();
    ModClasses tMod({Row("WK", "ass")}, PLAYERCLASS_ASSASSIN);
    std::vector<uint8_t> aSave;
    {
        TestPlayer tPlayer(kAdded, "warlocka");
        REQUIRE(tPlayer.Ok());
        CHECK(UnitGetClass(tPlayer.pUnit) == kAdded);
        CHECK(UnitLikeClass(tPlayer.pUnit) == PLAYERCLASS_ASSASSIN);
        TestPlayer tAssassin(PLAYERCLASS_ASSASSIN, "assassina", tPlayer);
        REQUIRE(tAssassin.Ok());
        CHECK(D2Common::Units::UnitCanCarryTwoWeapons(tPlayer.pUnit));
        CHECK(D2Common::Units::GetInventoryRecordId(tPlayer.pUnit, 0, 1) == D2Common::Units::GetInventoryRecordId(tAssassin.pUnit, 0, 1));
        aSave = tPlayer.Save();
        D2GamePlayersTest::ClearUnitCollision(tPlayer.pUnit);
        D2GamePlayersTest::ClearUnitCollision(tAssassin.pUnit);
    }
    REQUIRE(aSave.size() > kSaveClassOffset);
    CHECK(aSave[kSaveClassOffset] == kAdded);
    TestPlayer tLoaded(aSave.data(), (uint32_t)aSave.size(), kAdded, "warlocka");
    CHECK(tLoaded.nJoinResult == 0);
    REQUIRE(tLoaded.Ok());
    CHECK(UnitGetClass(tLoaded.pUnit) == kAdded);
    D2GamePlayersTest::ClearUnitCollision(tLoaded.pUnit);
}

TEST_CASE("added class: addedclass.txt compiles to the same rows") {
    ENGINE_TEST_REQUIRE_DATA();
    const std::string szTxt =
        "Class\tToken\tLike\tX\tY\tClose1\tClose2\tClose3\tStrName\tStrDesc\tStrTab1\tStrTab2\tStrTab3\t"
        "FrontEnd\tSkillIcon\tSkillTree\tPartyIcon\tSelectSound\tDeselectSound\r\n"
        "Warlock\tWK\tnec\t165\t-340\t2\t1\t\tN\tD\tT1\tT2\tT3\t"
        "warlock\\wk\tSpells\\WaSkillicon\tSpells\\skltree_w_back\tHireables\\WarlockIcon\ts.wav\td.wav\r\n";
    const char * szPath = "added_class_txt.mpq";
    ARCHIVEREC * pArchive = nullptr;
    REQUIRE(cmp4_mpq::WriteFile(szPath, cmp4_mpq::BuildMpq({cmp4_mpq::Make("DATA\\GLOBAL\\EXCEL\\addedclass.txt", std::vector<uint8_t>(szTxt.begin(), szTxt.end()))})));
    REQUIRE(F::SFileOpenArchive((char *)szPath, 0x7900, 0, &pArchive));
    Tbl::Load(nullptr, 1);
    CHECK(Tbl::GetClassCount() == 8);
    if (const D2AddedClassTxt * p = Tbl::GetLine(kAdded)) {
        CHECK(std::string(p->szName) == "Warlock");
        CHECK(memcmp(p->szToken, "WK  ", 4) == 0);
        CHECK(p->nLikeClass == PLAYERCLASS_NECROMANCER);
        CHECK(p->nPosX == 165);
        CHECK(p->nPosY == -340);
        CHECK(p->aCloseColumn[0] == 2);
        CHECK(p->aCloseColumn[1] == 1);
        CHECK(p->aCloseColumn[2] == 3);
        CHECK(std::string(p->szStrName) == "N");
        CHECK(std::string(p->szStrDesc) == "D");
        CHECK(std::string(p->aszStrTab[0]) == "T1");
        CHECK(std::string(p->aszStrTab[1]) == "T2");
        CHECK(std::string(p->aszStrTab[2]) == "T3");
        CHECK(std::string(p->szFrontEnd) == "warlock\\wk");
        CHECK(std::string(p->szSkillIcon) == "Spells\\WaSkillicon");
        CHECK(std::string(p->szSkillTree) == "Spells\\skltree_w_back");
        CHECK(std::string(p->szPartyIcon) == "Hireables\\WarlockIcon");
        CHECK(std::string(p->szSelectSound) == "s.wav");
        CHECK(std::string(p->szDeselectSound) == "d.wav");
    }
    F::SFileCloseArchive(pArchive);
    remove(szPath);
    Tbl::Load(nullptr, 0);
}
