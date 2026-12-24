// Redivivus' own code, not recovered from any Blizzard binary.
//
// Life and damage past 1.14d's 8,388,607 points (int32 fixed point, 8 fraction bits): the 64-bit
// arithmetic of D2LifeDamage.h against 1.14d's own, the stat lists, a monster scaled above the old
// limit from MonLvl.txt, hits on it, poison, a missile, its record while its room is away, and a player's life above
// the 15 bits of the vitals packets.
#include "Redivivus/Server/test/engine/d2game_player2/msg_common.h"
#include "Redivivus/Server/test/engine/d2game_skills/skills_fixture.h"

#include "Source/D2Common/DataTbls/DataTbls.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Game/D2DamageStrc.h"
#include "Source/D2Game/Missiles/MissilesMode.h"
#include "Source/D2Game/Unit/SUnitInactive.h"
#include "Source/D2Headers/D2LifeDamage.h"

#include <string.h>

namespace limits_life {

namespace StatsEx = D2Common::Stats::StatsEx;
namespace Dmg = D2Game::UNIT::SUnitDmg;
namespace Inactive = D2Game::UNIT::SUnitInactive;

constexpr int64_t Points(int64_t n) {
    return n * 256;
}

int64_t Life(UNIT * pUnit) {
    return StatsEx::StatsGetCurrentStat64(pUnit, STATS_HITPOINTS, 0);
}

void SetLife(UNIT * pUnit, int64_t nLife) {
    StatsEx::SetUnitStat64(pUnit, STATS_MAXHP, nLife, 0);
    StatsEx::SetUnitStat64(pUnit, STATS_HITPOINTS, nLife, 0);
}

// The next value of a plain generator: the sweeps' inputs, the same in every run.
uint32_t Next(uint64_t * pState) {
    *pState = *pState * 6364136223846793005ull + 1442695040888963407ull;
    return (uint32_t)(*pState >> 32);
}

// A hit that lands (result flag 1) with physical damage nDamage and nothing else.
D2DamageStrc Hit(int64_t nDamage) {
    D2DamageStrc t;
    memset(&t, 0, sizeof(t));
    t.wResultFlags = 1;
    t.dwPhysDamage = nDamage;
    return t;
}

// Every MonLvl.txt life of the row a unit's level reads, set to nLife until the end of the scope.
struct MonLvlLife {
    explicit MonLvlLife(int nLevel, int nLife) : pRow(D2Common::ITEMS::Items::sgptDataTable->pTxtMonLvl + nLevel), tKept(*pRow) {
        for (int i = 0; i < 3; i++) {
            pRow->HP[i] = nLife;
            pRow->L_HP[i] = nLife;
        }
    }
    ~MonLvlLife() {
        *pRow = tKept;
    }
    D2MonLvlTxt * pRow;
    D2MonLvlTxt tKept;
};

}  // namespace limits_life

using namespace limits_life;

TEST_CASE("limits: D2ApplyPercent64 gives 1.14d's result wherever that fits an int32") {
    uint64_t nState = 0x11fe;
    int nCompared = 0;
    for (int i = 0; i < 400000; i++) {
        const int32_t nValue = (int32_t)Next(&nState) >> (Next(&nState) % 31);
        const int32_t nPercent = (int32_t)Next(&nState) >> (Next(&nState) % 31);
        int32_t nHundred = (int32_t)(Next(&nState) >> 1) >> (Next(&nState) % 31);
        if (i % 3 == 0) {
            nHundred = 100;
        }
        // Twice the room of the product, so none of D2ApplyPercent's paths wraps.
        if (!nHundred || (int64_t)nValue * nPercent > INT32_MAX || (int64_t)nValue * nPercent < INT32_MIN) {
            continue;
        }
        nCompared++;
        const int64_t nWide = D2ApplyPercent64(nValue, nPercent, nHundred);
        const int32_t nOriginal = D2Common::DATATBLS::DataTbls::D2ApplyPercent(nValue, nPercent, nHundred);
        if (nWide != nOriginal) {
            CAPTURE(nValue);
            CAPTURE(nPercent);
            CAPTURE(nHundred);
            CHECK(nWide == nOriginal);
        }
    }
    CHECK(nCompared > 100000);
    CHECK(D2ApplyPercent64(5000, 50, 0) == 0);
    // The coarse path above 0x100000: 1.14d divides first, and so does this.
    CHECK(D2Common::DATATBLS::DataTbls::D2ApplyPercent(0x100001 + 98, 150, 100) == (0x100001 + 98) / 100 * 150);
    CHECK(D2ApplyPercent64(0x100001 + 98, 150, 100) == (0x100001 + 98) / 100 * 150);
}

TEST_CASE("limits: D2ApplyPercent64 carries and limits what an int32 cannot") {
    CHECK(D2ApplyPercent64(Points(50000000), 300, 100) == Points(150000000));
    CHECK(D2ApplyPercent64(Points(2000000000), 50, 100) == Points(1000000000));
    CHECK(D2ApplyPercent64(Points(2000000000), 500, 100) == D2_LIFE_MAX);
    CHECK(D2ApplyPercent64(Points(-2000000000), 500, 100) == -D2_LIFE_MAX);
    // A life by the ratio of two lives: the product alone passes 64 bits.
    const int64_t nHalf = D2ApplyPercent64(Points(2000000000), Points(1000000000), Points(2000000000));
    CHECK(nHalf > Points(999000000));
    CHECK(nHalf <= Points(1000000000));
}

TEST_CASE("limits: D2RollLife draws as RandomRandomNumberSelector and keeps going past an int32") {
    uint64_t nState = 0x5eed;
    for (int i = 0; i < 20000; i++) {
        D2SeedStrc tA;
        tA.nSeedLow = Next(&nState);
        tA.nSeedHigh = Next(&nState);
        D2SeedStrc tB = tA;
        const int32_t nRange = (int32_t)Next(&nState) >> (Next(&nState) % 31);
        const int64_t nWide = D2RollLife(&tA, nRange);
        const int32_t nOriginal = (int32_t)D2Common::Seed::RandomRandomNumberSelector(&tB, nRange);
        if (nWide != nOriginal || memcmp(&tA, &tB, sizeof(tA)) != 0) {
            CAPTURE(nRange);
            CHECK(nWide == nOriginal);
            CHECK(memcmp(&tA, &tB, sizeof(tA)) == 0);
        }
    }
    D2SeedStrc tSeed;
    tSeed.nSeedLow = 12345;
    tSeed.nSeedHigh = 666;
    int64_t nHighest = 0;
    for (int i = 0; i < 2000; i++) {
        const int64_t nRoll = D2RollLife(&tSeed, Points(100000000));
        REQUIRE(nRoll >= 0);
        REQUIRE(nRoll < Points(100000000));
        nHighest = nRoll > nHighest ? nRoll : nHighest;
    }
    CHECK(nHighest > Points(90000000));
}

TEST_CASE("limits: the stat lists hold life and damage in full and other stats as 1.14d does") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(4, "LimStats");
    REQUIRE(tPlayer.Ok());
    UNIT * pUnit = tPlayer.Unit();
    const int64_t nMaxHp = StatsEx::GetUnitStat64(pUnit, STATS_MAXHP, 0);
    const int64_t nHp = StatsEx::GetUnitStat64(pUnit, STATS_HITPOINTS, 0);
    const eD2UnitStat aWide[] = {STATS_MAXHP, STATS_HITPOINTS, STATS_MINDAMAGE, STATS_MAXDAMAGE, STATS_FIREMAXDAM, STATS_POISONMAXDAM};
    for (eD2UnitStat eStat : aWide) {
        CAPTURE((int)eStat);
        const int64_t nKept = StatsEx::GetUnitStat64(pUnit, eStat, 0);
        StatsEx::SetUnitStat64(pUnit, eStat, Points(1500000000), 0);
        CHECK(StatsEx::GetUnitStat64(pUnit, eStat, 0) == Points(1500000000));
        // What still reads an int32 sees the most an int32 holds, not the low bits.
        CHECK(StatsEx::GetUnitStat(pUnit, eStat, 0) == INT32_MAX);
        StatsEx::AddUnitStat64(pUnit, eStat, Points(1), 0);
        CHECK(StatsEx::GetUnitStat64(pUnit, eStat, 0) == Points(1500000001));
        StatsEx::AddUnitStat64(pUnit, eStat, Points(1500000000), 0);
        CHECK(StatsEx::GetUnitStat64(pUnit, eStat, 0) == D2_LIFE_MAX);
        StatsEx::SetUnitStat64(pUnit, eStat, nKept, 0);
    }
    CHECK(StatsEx::GetUnitStat64(pUnit, STATS_MAXHP, 0) == nMaxHp);
    CHECK(StatsEx::GetUnitStat64(pUnit, STATS_HITPOINTS, 0) == nHp);
    // Experience runs past 2^31 in an int32 and wraps there in 1.14d.
    const int32_t nExp = StatsEx::GetUnitStat(pUnit, STATS_EXPERIENCE, 0);
    StatsEx::SetUnitStat(pUnit, STATS_EXPERIENCE, INT32_MAX, 0);
    StatsEx::AddUnitStat(pUnit, STATS_EXPERIENCE, 1, 0);
    CHECK(StatsEx::GetUnitStat(pUnit, STATS_EXPERIENCE, 0) == INT32_MIN);
    StatsEx::SetUnitStat(pUnit, STATS_EXPERIENCE, nExp, 0);
}

TEST_CASE("limits: MonLvl.txt can scale a monster past 8,388,607 life") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(4, "LimMonLvl");
    REQUIRE(tPlayer.Ok());
    d2game_units::UnitScope tScope;
    UNIT * pPlain = d2game_skills::SpawnNear(tPlayer.Unit(), 0, 3, 0);
    REQUIRE(pPlain != nullptr);
    const int nLevel = StatsEx::StatsGetCurrentStat(pPlain, STATS_LEVEL, 0);
    D2MonStatsTxt * pTxt = d2game_units::MonStats(0);
    REQUIRE(pTxt != nullptr);
    REQUIRE((pTxt->aFlagBytes[0] & 4) == 0);  // not noRatio: MonLvl.txt scales it
    const int nMinPct = pTxt->aMinHP[0];
    const int nMaxPct = pTxt->aMaxHP[0];
    REQUIRE(nMinPct > 0);
    MonLvlLife tLife(nLevel, 1000000000 / nMaxPct * 100);
    UNIT * pMonster = d2game_skills::SpawnNear(tPlayer.Unit(), 0, 4, 0);
    REQUIRE(pMonster != nullptr);
    CHECK(Life(pMonster) > Points(1000000000LL * nMinPct / nMaxPct - 1000000));
    CHECK(Life(pMonster) <= Points(1000000001));
    CHECK(StatsEx::StatsGetCurrentMaxHP64(pMonster) == Life(pMonster));
    CHECK(D2Common::Units::GetCurrentLifePercentage(pMonster) == 100);
}

TEST_CASE("limits: hits past 8,388,607 damage take exactly that from a monster and kill it") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(4, "LimHit");
    REQUIRE(tPlayer.Ok());
    d2game_units::UnitScope tScope;
    UNIT * pUnit = tPlayer.Unit();
    UNIT * pMonster = d2game_skills::SpawnNear(pUnit, 0, 3, 0);
    REQUIRE(pMonster != nullptr);
    ::SGAMEDATA * pGame = d2game_skills::Game();
    StatsEx::SetUnitStat(pMonster, STATS_DAMAGERESIST, 0, 0);
    StatsEx::SetUnitStat(pMonster, STATS_FIRERESIST, 50, 0);
    StatsEx::SetUnitStat64(pMonster, STATS_HPREGEN, 0, 0);
    SetLife(pMonster, Points(1000000000));
    D2DamageStrc tHit = Hit(Points(300000000));
    Dmg::DamageApplyDamageToUnit(pGame, pUnit, pMonster, 1, &tHit);
    CHECK(Life(pMonster) == Points(700000000));
    CHECK(tHit.dwDmgTotal == Points(300000000));
    CHECK((tHit.wResultFlags & 2) == 0);  // still alive
    // Resistance and the physical part add up in full.
    tHit = Hit(Points(100000000));
    tHit.dwFireDmg = Points(400000000);
    Dmg::DamageApplyDamageToUnit(pGame, pUnit, pMonster, 1, &tHit);
    CHECK(Life(pMonster) == Points(400000000));
    CHECK(D2Common::Units::GetCurrentLifePercentage(pMonster) == 40);
    tHit = Hit(Points(2000000000));
    Dmg::DamageApplyDamageToUnit(pGame, pUnit, pMonster, 1, &tHit);
    CHECK(Life(pMonster) <= 0);
    CHECK((tHit.wResultFlags & 2) != 0);  // killed
}

TEST_CASE("limits: poison past 8,388,607 a frame drains exactly its rate") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(4, "LimPoison");
    REQUIRE(tPlayer.Ok());
    d2game_units::UnitScope tScope;
    UNIT * pUnit = tPlayer.Unit();
    UNIT * pMonster = d2game_skills::SpawnNear(pUnit, 0, 3, 0);
    REQUIRE(pMonster != nullptr);
    StatsEx::SetUnitStat(pMonster, STATS_POISONRESIST, 0, 0);
    SetLife(pMonster, Points(2000000000));
    // The new maximum set the monster's own regeneration (MonStats.txt DamageRegen).
    CHECK(StatsEx::GetUnitStat64(pMonster, STATS_HPREGEN, 0) == (Points(2000000000) >> 12) * d2game_units::MonStats(0)->nRegenRate);
    StatsEx::SetUnitStat64(pMonster, STATS_HPREGEN, 0, 0);
    D2DamageStrc tHit = Hit(0);
    tHit.dwPoisDamage = Points(20000000);
    tHit.dwPoisLength = 50;
    Dmg::DamageApplyDamageToUnit(d2game_skills::Game(), pUnit, pMonster, 1, &tHit);
    CHECK(StatsEx::StatsGetCurrentStat64(pMonster, STATS_HPREGEN, 0) == -Points(20000000));
    const int64_t nBefore = Life(pMonster);
    d2game_units::Tick(10);
    const int64_t nDrained = nBefore - Life(pMonster);
    CHECK(nDrained % Points(20000000) == 0);
    CHECK(nDrained >= Points(20000000) * 9);
    CHECK(nDrained <= Points(20000000) * 10);
}

TEST_CASE("limits: a missile hands its damage stats on past 8,388,607") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(1, "LimMissile");
    REQUIRE(tPlayer.Ok());
    d2game_units::UnitScope tScope;
    UNIT * pUnit = tPlayer.Unit();
    ::SGAMEDATA * pGame = d2game_skills::Game();
    UNIT * pMissile = D2Game::SKILLS::SkillsServer::CreateMissileFromUnit(pGame, 0, pUnit, 0, 1, 0, 0, d2game_skills::X(pUnit) + 3, d2game_skills::Y(pUnit), 0);
    REQUIRE(pMissile != nullptr);
    StatsEx::SetUnitStat64(pMissile, STATS_MINDAMAGE, Points(50000000), 0);
    StatsEx::SetUnitStat64(pMissile, STATS_MAXDAMAGE, Points(60000000), 0);
    StatsEx::SetUnitStat64(pMissile, STATS_FIREMINDAM, Points(70000000), 0);
    StatsEx::SetUnitStat64(pMissile, STATS_FIREMAXDAM, Points(80000000), 0);
    D2DamageStrc tHit;
    memset(&tHit, 0, sizeof(tHit));
    D2Game::MISSILES::MissilesMode::SetDamage(pGame, pUnit, pMissile, nullptr, &tHit);
    CHECK(tHit.dwPhysDamage >= Points(50000000));
    CHECK(tHit.dwPhysDamage < Points(60000000));
    CHECK(tHit.dwFireDmg >= Points(70000000));
    CHECK(tHit.dwFireDmg < Points(80000000));
}

TEST_CASE("limits: a weapon's damage percent past an int32 is rolled in full") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(4, "LimRoll");
    REQUIRE(tPlayer.Ok());
    UNIT * pUnit = tPlayer.Unit();
    // 1,000,000 points raised by 5,000 percent, before the character's own bonuses.
    const int64_t nDamage = Dmg::DamageCalcPhysicalDamage(pUnit, 0, nullptr, Points(1000000), Points(1000001), 5000, 0, 0x80);
    CHECK(nDamage >= Points(51000000));
    CHECK(nDamage < Points(60000000));
}

TEST_CASE("limits: a monster keeps its life past 8,388,607 while its room is away") {
    SKILLS_TEST_REQUIRE_WORLD();
    d2game_skills::FieldPlayer tPlayer(4, "LimAway");
    REQUIRE(tPlayer.Ok());
    d2game_units::UnitScope tScope;
    UNIT * pMonster = d2game_skills::SpawnNear(tPlayer.Unit(), 0, 3, 0);
    REQUIRE(pMonster != nullptr);
    ::SGAMEDATA * pGame = d2game_skills::Game();
    ROOM * pRoom = D2Common::Units::UnitGetRoom(pMonster);
    const uint32_t nGuid = UnitGetId(pMonster);
    StatsEx::SetUnitStat64(pMonster, STATS_MAXHP, Points(900000000), 0);
    StatsEx::SetUnitStat64(pMonster, STATS_HITPOINTS, Points(123456789), 0);
    Inactive::SaveOrFreeUnit(pGame, pMonster);
    Inactive::RoomInit(pGame, pRoom);
    UNIT * pBack = D2Game::UNIT::SUnit::FindUnitFromTable(pGame, UNIT_MONSTER, nGuid);
    if (!pBack) {
        for (UNIT * p : d2game_units::UnitsOfType(UNIT_MONSTER)) {
            if (StatsEx::StatsGetCurrentMaxHP64(p) == Points(900000000)) {
                pBack = p;
            }
        }
    }
    REQUIRE(pBack != nullptr);
    CHECK(StatsEx::StatsGetCurrentMaxHP64(pBack) == Points(900000000));
    // It regenerates for the time away, never past its maximum.
    CHECK(Life(pBack) >= Points(123456789));
    CHECK(Life(pBack) <= Points(900000000));
}

TEST_CASE("limits: a player's life past the vitals packet's 15 bits follows as the plain stat") {
    ENGINE_TEST_REQUIRE_DATA();
    using namespace D2GamePlayer2Msg;
    using D2GamePlayersTest::FindFramedPacket;
    using D2GamePlayersTest::ReadU32;
    TestPlayer tA(4, "LimVitals");
    REQUIRE(tA.Ok());
    UNIT * pUnit = tA.pUnit;
    const auto Send = [&](int64_t nLife) {
        SetLife(pUnit, nLife);
        tA.Drain();
        CHECK(D2Game::PLAYER::PlayerMsg::SendLifeManaStaminaLocationUpdate(pUnit, pUnit, 1) == 1);
        return tA.Drain();
    };
    // 32,767 is the most the 15 bits hold: the packet alone, as in 1.14d.
    std::vector<uint8_t> aStream = Send(Points(32767));
    std::vector<uint8_t> a = FindFramedPacket(aStream, 0x95, 13);
    if (a.empty()) {
        a = FindFramedPacket(aStream, 0x18, 15);
    }
    REQUIRE(a.size() >= 13);
    CHECK(((a[1] | a[2] << 8) & 0x7fff) == 32767);
    CHECK(FindFramedPacket(aStream, 0x1f, 6).empty());
    // One more: the packet says its most, and 0x1f sets the stat.
    const int64_t aLife[] = {Points(32768), Points(65536), Points(5000000) + 77, Points(100000000)};
    for (int64_t nLife : aLife) {
        CAPTURE(nLife);
        aStream = Send(nLife);
        a = FindFramedPacket(aStream, 0x95, 13);
        if (a.empty()) {
            a = FindFramedPacket(aStream, 0x18, 15);
        }
        REQUIRE(a.size() >= 13);
        CHECK(((a[1] | a[2] << 8) & 0x7fff) == 32767);
        a = FindFramedPacket(aStream, 0x1f, 6);
        REQUIRE(a.size() == 6);
        CHECK(a[1] == STATS_HITPOINTS);
        CHECK(ReadU32(&a[2]) == (uint32_t)D2ClampToInt32(nLife));
    }
}
