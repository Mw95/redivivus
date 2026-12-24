// Redivivus' own code, not recovered from any Blizzard binary.
//
// More States.txt rows than 1.14d's 255: the state flags of a unit and the unit state packets
// (0xA7, 0xA8, 0xA9, 0xAA). Each case points the engine at a copy of its tables with a made-up number of
// states, so none of the game's own units sees it. The expected bytes are built here from the
// layout in Source/D2Common/DataTbls/StateWire.h.
#include "Redivivus/Server/test/engine/d2common/d2common_fixtures.h"
#include "Redivivus/Server/test/engine/engine_test.h"

#include "Source/D2Client/SCLIENT.h"
#include "Source/D2Common/DataTbls/ItemStats.h"
#include "Source/D2Common/DataTbls/StateWire.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Skills/Skills.h"
#include "Source/D2Common/Stats/StatsEx.h"
#include "Source/D2Game/Game/Clients.h"
#include "Source/D2Game/Game/SCmd.h"
#include "Source/D2Game/Unit/SUnitMsg.h"

#include <string.h>

#include <initializer_list>
#include <vector>

namespace D2StateLimitTest {
namespace {

namespace SE = D2Common::Stats::StatsEx;
namespace States = D2Common::DATATBLS::ItemStats;
namespace Wire = D2Common::DATATBLS::StateWire;

constexpr uint32_t kGuid = 0x01020304;

// The engine's tables with nStates blank States.txt rows, until destroyed.
struct StatesScope {
    D2DataTableTxtStrc * pSaved;
    std::vector<D2DataTableTxtStrc> aTables;
    std::vector<D2StatesTxt> aRows;

    explicit StatesScope(int nStates) : pSaved(D2Common::ITEMS::Items::sgptDataTable), aTables(1, *pSaved), aRows((size_t)nStates) {
        memset((void *)aRows.data(), 0, aRows.size() * sizeof(D2StatesTxt));
        aTables[0].pTxtStates = aRows.data();
        aTables[0].nStates = nStates;
        D2Common::ITEMS::Items::sgptDataTable = aTables.data();
    }
    ~StatesScope() { D2Common::ITEMS::Items::sgptDataTable = pSaved; }
    StatesScope(const StatesScope &) = delete;
    StatesScope & operator=(const StatesScope &) = delete;
};

// A monster with a state list sized for the tables in force.
struct Unit {
    UNIT * p = D2cNewUnit(UNIT_MONSTER, 1, kGuid);
    ~Unit() { D2cFreeUnit(p); }
};

struct Capture {
    SCLIENT sClient;
    D2PacketListStrc sList;

    Capture() { Reset(); }
    void Reset() {
        memset(&sClient, 0, sizeof(sClient));
        memset(&sList, 0, sizeof(sList));
        sClient.pEmpty = &sList;
    }
    std::vector<uint8_t> Take() {
        std::vector<uint8_t> a((const uint8_t *)sList.pBytes, (const uint8_t *)sList.pBytes + sList.nSize);
        Reset();
        return a;
    }
};

// A 7 byte 0xA7 or 0xA9 packet.
std::vector<uint8_t> OnOff(uint8_t nPacketId, uint8_t nTypeByte, uint8_t nStateByte) {
    return {nPacketId, nTypeByte, 0x04, 0x03, 0x02, 0x01, nStateByte};
}

// A 0xAA packet of states without stats: each id in nIdBits bits and a 0 bit, then the marker.
std::vector<uint8_t> List(std::initializer_list<uint32_t> aIds, int nIdBits) {
    std::vector<uint8_t> aBits;
    auto Put = [&](uint32_t v, int n) {
        for (int i = 0; i < n; i++) {
            aBits.push_back(v >> i & 1);
        }
    };
    for (uint32_t nId : aIds) {
        Put(nId, nIdBits);
        Put(0, 1);
    }
    Put(0xffffffff, nIdBits);
    std::vector<uint8_t> a = {0xaa, UNIT_MONSTER, 0x04, 0x03, 0x02, 0x01, 0};
    a.resize(7 + (aBits.size() + 7) / 8);
    for (size_t i = 0; i < aBits.size(); i++) {
        a[7 + i / 8] |= (uint8_t)(aBits[i] << (i % 8));
    }
    a[6] = (uint8_t)a.size();
    return a;
}

}  // namespace
}  // namespace D2StateLimitTest

using namespace D2StateLimitTest;

TEST_CASE("state limit: a unit holds every state up to the last row") {
    for (int nStates : {185, 255, 256, 257, 1300, (int)MAX_STATES}) {
        CAPTURE(nStates);
        StatesScope tStates(nStates);
        Unit u;
        const int nLast = nStates - 1;
        SE::SetUnitState(u.p, (eD2States)nLast, 1);
        CHECK(States::StatsGetState(u.p, (eD2States)nLast) != 0);
        CHECK(States::StatsTestStateChanged(u.p, (eD2States)nLast) != 0);
        // Only that one: neither its low byte, its neighbour, nor a row past the end.
        CHECK(States::StatsGetState(u.p, (eD2States)(nLast - 1)) == 0);
        CHECK(States::StatsGetState(u.p, (eD2States)nStates) == 0);
        if (nLast > 0xff) {
            CHECK(States::StatsGetState(u.p, (eD2States)(nLast & 0xff)) == 0);
        }
        SE::SetUnitState(u.p, (eD2States)nLast, 0);
        CHECK(States::StatsGetState(u.p, (eD2States)nLast) == 0);
    }
}

TEST_CASE("state limit: 255 rows keep 1.14d's packets, 256 rows start the wide form") {
    Capture c;
    {
        StatesScope tStates(255);
        CHECK_FALSE(Wire::IsWide());
        D2Game::GAME::SCmd::SendUnitStateOnEx(&c.sClient, UNIT_MONSTER, kGuid, 254);
        CHECK(c.Take() == OnOff(0xa7, UNIT_MONSTER, 254));
        Unit u;
        SE::SetUnitState(u.p, (eD2States)2, 1);
        SE::SetUnitState(u.p, (eD2States)254, 1);
        D2Game::UNIT::SUnitMsg::PlayerSendStateListToClient(u.p, &c.sClient);
        CHECK(c.Take() == List({2, 254}, 8));
    }
    {
        StatesScope tStates(256);
        CHECK(Wire::IsWide());
        Unit u;
        SE::SetUnitState(u.p, (eD2States)2, 1);
        SE::SetUnitState(u.p, (eD2States)255, 1);
        D2Game::UNIT::SUnitMsg::PlayerSendStateListToClient(u.p, &c.sClient);
        CHECK(c.Take() == List({2, 255}, 12));
    }
}

TEST_CASE("state limit: ids above 255 arrive whole in 0xA7, 0xA9 and 0xAA") {
    StatesScope tStates(MAX_STATES);
    Capture c;
    // 0x123: low byte 0x23, high part 1 in bits 3..6 of the type byte.
    D2Game::GAME::SCmd::SendUnitStateOnEx(&c.sClient, UNIT_MONSTER, kGuid, 0x123);
    CHECK(c.Take() == OnOff(0xa7, UNIT_MONSTER | 1 << 3, 0x23));
    D2Game::GAME::SCmd::SendUnitStateOffEx(&c.sClient, UNIT_MONSTER, kGuid, 0xffe);
    CHECK(c.Take() == OnOff(0xa9, UNIT_MONSTER | 0xf << 3, 0xfe));

    Unit u;
    for (uint32_t nId : {7u, 0x123u, 0xffeu}) {
        SE::SetUnitState(u.p, (eD2States)nId, 1);
    }
    D2Game::UNIT::SUnitMsg::PlayerSendStateListToClient(u.p, &c.sClient);
    CHECK(c.Take() == List({7, 0x123, 0xffe}, 12));

    // The delta sends one packet per changed state.
    States::StatesClearGfxFlags(u.p);
    SE::SetUnitState(u.p, (eD2States)0x123, 0);
    D2Game::UNIT::SUnitMsg::PlayerSendStateDeltaToClient(u.p, &c.sClient);
    CHECK(c.Take() == OnOff(0xa9, UNIT_MONSTER | 1 << 3, 0x23));
}

TEST_CASE("state limit: the client reads back every id and unit type the server packs") {
    for (int nStates : {255, 256, (int)MAX_STATES}) {
        StatesScope tStates(nStates);
        int nBad = 0;
        for (int eType = 0; eType < NUM_UNITTYPE; eType++) {
            for (int nId = 0; nId < nStates; nId++) {
                const uint8_t nTypeByte = Wire::PackUnitType((uint32_t)eType, (eD2States)nId);
                nBad += (int)Wire::UnpackUnitType(nTypeByte) != eType;
                nBad += (int)Wire::UnpackState(nTypeByte, (uint8_t)nId) != nId;
                nBad += nId >= Wire::ListEndMarker();
            }
        }
        CHECK(nBad == 0);
    }
}

TEST_CASE("state limit: 0xA8 carries an id above 255 beside its stats") {
    ENGINE_TEST_REQUIRE_DATA();
    StatesScope tStates(400);
    Unit u;
    const eD2States eState = (eD2States)0x18f;
    D2StatListExStrc * pList = (D2StatListExStrc *)SE::AllocStatList(nullptr, 0, 0, UNIT_MONSTER, (int32_t)kGuid);
    SE::SetState(pList, eState);
    // velocitypercent is sent to clients (itemstatcost.txt "Send Bits").
    SE::SetStatValue(pList, STATS_VELOCITYPERCENT, 20, 0);
    SE::AttachStatListToUnit(u.p, pList, 1);
    SE::SetUnitState(u.p, eState, 1);
    Capture c;
    D2Game::UNIT::SUnitMsg::PlayerSendStateDeltaToClient(u.p, &c.sClient);
    const std::vector<uint8_t> a = c.Take();
    REQUIRE(a.size() > 8);
    CHECK(a[0] == 0xa8);
    CHECK((size_t)a[6] == a.size());
    CHECK(Wire::UnpackUnitType(a[1]) == UNIT_MONSTER);
    CHECK(Wire::UnpackState(a[1], a[7]) == eState);
    CHECK((a[8] | (a[9] & 1) << 8) == STATS_VELOCITYPERCENT);
}
