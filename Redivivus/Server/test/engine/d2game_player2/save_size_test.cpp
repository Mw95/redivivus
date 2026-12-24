// Redivivus' own code, not recovered from any Blizzard binary.
//
// Saves over 1.14d's 8 KB: a character with about 20 KB of items goes through every path that holds a
// whole save or item list (CHARACTER_SAVE_SIZE): the writer and the loader, the offline file, the
// realm, the upload and download of an open or LAN game, and the trade copy.
#include "Redivivus/Server/test/engine/d2game_player2/save_util.h"
#include "Redivivus/Server/test/engine/d2game_items/items_fixture.h"
#include "Redivivus/Server/test/engine/engine_world.h"

#include "Source/D2Common/Stats/StatsEx.h"
#include "Source/D2Game/D2Game.globals.h"
#include "Source/D2Game/Game/CCmd.h"
#include "Source/D2Game/Game/Clients.h"
#include "Source/D2Game/Game/Server.h"
#include "Source/D2Game/Game/Server.data.h"
#include "Source/D2Game/Player/PlayerTrade.h"
#include "Source/D2Net/Src/Server.h"

#include <algorithm>

using namespace D2GamePlayersTest;
using namespace D2GamePlayer2Save;

// Defined in PlayerTrade.cpp but not declared in its header.
namespace D2Game::PLAYER::PlayerTrade {
void __fastcall RestoreInventoryAfterTrade(::SGAMEDATA * pGame, ::UNIT * pUnit);
}
// Defined in PlayerSave.cpp for the replay (ReplayGame.cpp).
namespace D2Game::PLAYER::PlayerSave {
extern void (*gpfnSaveFileHook)(const char * szPath, const void * pBytes, uint32_t nSize);
}

namespace save_size {

namespace Clients = D2Game::GAME::Clients;
namespace PlayerSave = D2Game::PLAYER::PlayerSave;
namespace StatsEx = D2Common::Stats::StatsEx;

constexpr size_t kOriginalLimit = 0x2000;
constexpr eD2UnitStat kChargedSkill = (eD2UnitStat)204;  // ItemStatCost item_charged_skill: 41 bits a stat in a save

// Fills the page with magic rings that carry 34 charged skills each, about 200 bytes an item: more than
// the game's own items have, less than the 255 bytes one item packet can carry.
int FillPage(UNIT * pUnit, eInventoryPage ePage) {
    int n = 0;
    while (UNIT * pRing = d2game_items::GiveItem(pUnit, "rin", 0, 0, true, QUALITY_MAGIC, ePage)) {
        D2StatListExStrc * pList = StatsEx::StatsGetListWithStateOrFlag(pRing, UNIT_STATE_NONE, 0x40);
        if (!pList) {
            return 0;
        }
        for (uint16_t i = 0; i < 34; i++) {
            // The layer is skill << 6 | level, the value maximum << 8 | current charges.
            StatsEx::SetStatValue(pList, kChargedSkill, 0x1414, (uint16_t)((36 + i) << 6 | (1 + n % 60)));
        }
        n++;
    }
    return n;
}

// The player with inventory, cube and stash full.
bool Fill(UNIT * pUnit) {
    return d2game_items::GiveItem(pUnit, "box", 0, 0, true) && FillPage(pUnit, INVPAGE_CUBE) > 0 &&
           FillPage(pUnit, INVPAGE_INVENTORY) > 0 && FillPage(pUnit, INVPAGE_STASH) > 0;
}

// The save without what differs between two saves of one character: checksum and save time.
std::vector<uint8_t> Comparable(std::vector<uint8_t> a) {
    if (a.size() >= 0x34) {
        PutU32(a, kChecksum, 0);
        PutU32(a, 0x30, 0);
    }
    return a;
}

// A full character's save after one load, so its items have lost the "new" flag.
std::vector<uint8_t> BigSave(const char * szName) {
    std::vector<uint8_t> a;
    {
        TestPlayer tPlayer(1, szName);
        if (!tPlayer.Ok() || !Fill(tPlayer.pUnit)) {
            return a;
        }
        a = tPlayer.Save();
    }
    TestPlayer tLoaded(a.data(), (uint32_t)a.size(), 1, szName);
    return tLoaded.Ok() ? tLoaded.Save() : std::vector<uint8_t>();
}

std::vector<uint8_t> Stored(SCLIENT * pClient) {
    const uint8_t * p = (const uint8_t *)Clients::GetSaveGame(pClient);
    return p ? std::vector<uint8_t>(p, p + Clients::GetSaveGameSize(pClient)) : std::vector<uint8_t>();
}

struct GameTypeScope {
    ::SGAMEDATA * pGame;
    eD2HostGameType eSaved;
    GameTypeScope(::SGAMEDATA * p, eD2HostGameType eType) : pGame(p), eSaved(p->nGameType) { pGame->nGameType = eType; }
    ~GameTypeScope() { pGame->nGameType = eSaved; }
};

std::vector<uint8_t> gaWritten;
void CaptureFile(const char *, const void * pBytes, uint32_t nSize) {
    gaWritten.assign((const uint8_t *)pBytes, (const uint8_t *)pBytes + nSize);
}

int32_t gnDownloadClient = 0;
std::vector<std::vector<uint8_t>> gaDownload;
int32_t __stdcall CapturePacket(uint8_t, int32_t nClientId, const char * pBytes, uint32_t nSize) {
    if (nClientId == gnDownloadClient) {
        gaDownload.emplace_back((const uint8_t *)pBytes, (const uint8_t *)pBytes + nSize);
    }
    return (int32_t)nSize;
}

}  // namespace save_size

using namespace save_size;

TEST_CASE("d2game player: a save of over 16 KB loads and saves again byte for byte") {
    ENGINE_TEST_REQUIRE_DATA();
    const std::vector<uint8_t> aSave = BigSave("SaveSizeLoad");
    MESSAGE("save size " << aSave.size());
    REQUIRE(aSave.size() > 2 * kOriginalLimit);
    REQUIRE(aSave.size() <= CHARACTER_SAVE_SIZE);
    CHECK(ReadU32(&aSave[kSize]) == aSave.size());
    TestPlayer tLoaded(aSave.data(), (uint32_t)aSave.size(), 1, "SaveSizeLoad");
    REQUIRE(tLoaded.Ok());
    CHECK(Comparable(tLoaded.Save()) == Comparable(aSave));
}

TEST_CASE("d2game player: the offline file and the realm get a save of over 16 KB whole") {
    ENGINE_TEST_REQUIRE_DATA();
    const std::vector<uint8_t> aSave = BigSave("SaveSizeFile");
    REQUIRE(aSave.size() > 2 * kOriginalLimit);
    TestPlayer tPlayer(aSave.data(), (uint32_t)aSave.size(), 1, "SaveSizeFile");
    REQUIRE(tPlayer.Ok());
    char szName[16];
    strcpy(szName, "SaveSizeFile");
    if (pEventCallbackTable) {
        // A changed character is stored: the client's copy is what the realm was handed.
        StatsEx::SetUnitStat(tPlayer.pUnit, STATS_GOLD, 777, 0);
        CHECK(PlayerSave::SaveGameAllGameTypes(tPlayer.pGame, tPlayer.pUnit, szName, 0) == 1);
        CHECK(Comparable(Stored(tPlayer.pClient)) == Comparable(tPlayer.Save()));
    }
    const std::vector<uint8_t> aNow = tPlayer.Save();
    EngineTest::NoBattleNetScope tNoRealm;
    GameTypeScope tType(tPlayer.pGame, SGAMETYPE_SINGLEPLAYER);
    const BOOL bWriting = PlayerSave::gbSaveFileWritingEnabled;
    PlayerSave::gbSaveFileWritingEnabled = 1;
    PlayerSave::gpfnSaveFileHook = CaptureFile;  // no file is written
    gaWritten.clear();
    PlayerSave::SaveGameAllGameTypes(tPlayer.pGame, tPlayer.pUnit, szName, 0);
    PlayerSave::gpfnSaveFileHook = nullptr;
    PlayerSave::gbSaveFileWritingEnabled = bWriting;
    CHECK(Comparable(gaWritten) == Comparable(aNow));
}

TEST_CASE("d2game player: a LAN game takes and returns a save of over 16 KB in chunks") {
    ENGINE_TEST_REQUIRE_DATA();
    const std::vector<uint8_t> aSave = BigSave("SaveSizeLan");
    REQUIRE(aSave.size() > 2 * kOriginalLimit);
    ::SGAMEDATA * pGame = EngineTest::SharedGame();
    // Up: 0x6C packets of up to 255 bytes, [6c][chunk size][total u32][bytes], as SendSaveFile sends them.
    // The largest save the limit allows goes up too.
    std::vector<uint8_t> aLargest = aSave;
    aLargest.resize(CHARACTER_SAVE_SIZE, 0x5a);
    for (const std::vector<uint8_t> & aUp : {aSave, aLargest}) {
        const uint32_t nClientId = 0x7e180001;
        char szChar[16] = "SaveSizeUp";
        char szAccount[16] = "test";
        SCLIENT * pClient = Clients::CreateClient(pGame, nClientId, 1, szChar, szAccount, 0, 0, 0, 0);
        REQUIRE(pClient != nullptr);
        for (size_t i = 0; i < aUp.size(); i += 0xff) {
            const size_t n = std::min<size_t>(0xff, aUp.size() - i);
            std::vector<uint8_t> a(10);
            PutU32(a, 0, nClientId);
            a[4] = 0x6c;
            a[5] = (uint8_t)n;
            PutU32(a, 6, (uint32_t)aUp.size());
            a.insert(a.end(), aUp.begin() + (ptrdiff_t)i, aUp.begin() + (ptrdiff_t)(i + n));
            D2Game::GAME::CCmd::ProcessClientMessageGameSetup((D2GSClientMsgEnvelopeStrc *)a.data(), (int32_t)a.size() - 4);
        }
        CHECK(Stored(pClient) == aUp);
        Clients::CleanUpClient(pGame, nClientId, 0);
    }
    // Down: 0xB3 packets, [b3][chunk size][first][total u32][bytes].
    TestPlayer tPlayer(aSave.data(), (uint32_t)aSave.size(), 1, "SaveSizeLan");
    REQUIRE(tPlayer.Ok());
    GameTypeScope tType(pGame, SGAMETYPE_LAN_HOST);
    const auto pfnHook = D2Net::Game::Server::gpfnSendPacketHook;
    gnDownloadClient = (int32_t)tPlayer.nClientId;
    gaDownload.clear();
    D2Net::Game::Server::gpfnSendPacketHook = CapturePacket;
    D2Game::GAME::Server::SendSaveFileToClient(pGame);
    D2Net::Game::Server::gpfnSendPacketHook = pfnHook;
    std::vector<uint8_t> aDown;
    for (const std::vector<uint8_t> & a : gaDownload) {
        REQUIRE(a.size() > 7);
        CHECK(a[0] == 0xb3);
        CHECK(a[2] == (aDown.empty() ? 1 : 0));
        CHECK(ReadU32(&a[3]) == aSave.size());
        aDown.insert(aDown.end(), a.begin() + 7, a.end());
    }
    CHECK(Comparable(aDown) == Comparable(aSave));
}

TEST_CASE("d2game player: a cancelled trade gives back an inventory of over 16 KB") {
    ENGINE_TEST_REQUIRE_DATA();
    const std::vector<uint8_t> aSave = BigSave("SaveSizeTrade");
    REQUIRE(aSave.size() > 2 * kOriginalLimit);
    TestPlayer tPlayer(aSave.data(), (uint32_t)aSave.size(), 1, "SaveSizeTrade");
    REQUIRE(tPlayer.Ok());
    EngineTest::SettleItemCommands(tPlayer.pGame, tPlayer.pUnit);
    const int nItems = d2game_items::CountItems(tPlayer.pUnit);
    D2Game::PLAYER::PlayerTrade::RestoreInventoryAfterTrade(tPlayer.pGame, tPlayer.pUnit);
    EngineTest::SettleItemCommands(tPlayer.pGame, tPlayer.pUnit);
    CHECK(d2game_items::CountItems(tPlayer.pUnit) == nItems);
    CHECK(tPlayer.Save().size() == aSave.size());
}
