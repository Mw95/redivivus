// Redivivus' own code, not recovered from any Blizzard binary.
//
// npcmenu.txt and npcstock.txt: what an NPC that a mod adds offers a player. 1.14d keeps this in
// code, by monstats.txt row, for its own NPCs; those keep it, and rows that name them are ignored.
// Both tables are optional: without them nothing here applies. docs/npc-limit.md has the columns.
#pragma once
#if defined(D2_MODULE_LIBRARIES) && defined(D2_MODULE_STRICT) && !defined(D2_GATE_FROM_ROOT) && !defined(D2_SEES_D2Common)
#error "D2Common header included by a module that may not use D2Common (original DLL import graph; see module-gates.tsv)"
#endif

#include <cstdint>
#include "Source/D2Headers/d2_platform.h"

struct D2PoolManagerStrc;

constexpr int NPCMENU_GOSSIP_COUNT = 6;

// A row of npcmenu.txt.
struct D2NpcMenuTxt {
    int32_t nNpc;                               // monstats.txt row of the NPC
    int32_t nStoreLike;                         // monstats.txt row of the vendor whose item columns and prices it uses, or -1
    uint8_t nAct;                               // 1 to 5
    uint8_t bTrade;
    uint8_t bGamble;
    uint8_t bRepair;                            // only with bTrade
    uint8_t bHeal;
    uint8_t aPad[3];
    uint16_t aGossip[NPCMENU_GOSSIP_COUNT];     // string ids; 0 for none
};
static_assert(sizeof(D2NpcMenuTxt) == 0x1c, "a npcmenu.bin row is 0x1c bytes");

// A row of npcstock.txt: one item an NPC of npcmenu.txt sells, besides its nStoreLike vendor's.
struct D2NpcStockTxt {
    int32_t nNpc;                               // monstats.txt row of the NPC
    int32_t nItem;                              // items table row
    uint8_t nMin;
    uint8_t nMax;
    uint8_t nMagicMin;
    uint8_t nMagicMax;
    uint8_t nMagicLvl;
    uint8_t bPermanent;                         // always in stock, never runs out
    uint8_t aPad[2];
};
static_assert(sizeof(D2NpcStockTxt) == 0x10, "a npcstock.bin row is 0x10 bytes");

namespace D2Common::DATATBLS::NpcMenuTbls {

// Loads both tables; they link to the monstats and items tables, which must be loaded.
void AllocTables(D2PoolManagerStrc * pMemory);
void UnloadTables();

// The NPC's npcmenu.txt row, or null: every NPC of the original game, and one without a row.
const D2NpcMenuTxt * GetLine(int32_t nNpcClassId);

const D2NpcStockTxt * GetStock(int * pnCount);

// The class whose vendor screen the NPC uses, for the code that picks one by class: Charsi for an
// added NPC that repairs, Akara for one that only trades or gambles. Any other class is its own.
int32_t GetVendorClass(int32_t nNpcClassId);

} // namespace D2Common::DATATBLS::NpcMenuTbls
