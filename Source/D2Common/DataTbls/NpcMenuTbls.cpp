// Redivivus' own code, not recovered from any Blizzard binary.

#include "Source/D2Common/DataTbls/NpcMenuTbls.h"
#include "Source/D2Common/D2Common.h"
#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/DataTbls/DataTbls.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Logging/ProfCore.data.h"
#include "Source/D2Hell/D2Hell.h"

#include <stddef.h>
#include <stdio.h>

namespace D2Common::DATATBLS::NpcMenuTbls {

static D2NpcMenuTxt * gpNpcMenu = nullptr;
static int gnNpcMenu = 0;
static D2NpcStockTxt * gpNpcStock = nullptr;
static int gnNpcStock = 0;

// What DataTbls::FindStringId returns for a key no string table has.
constexpr uint16_t kUnknownStringId = 0x1506;

// The NPCs of the original game: every class of the client's menu table (npcmenu.cpp D2NpcMenuOptions).
static bool sIsOriginalNpc(int32_t nClassId) {
    static const uint16_t aOriginalNpcs[] = {
        0x92, 0x93, 0x94, 0x96, 0x9a, 0x9b, 0xaf, 0xb0, 0xb1, 0xb2, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2,
        0xf4, 0xf5, 0xf6, 0xfb, 0xfc, 0xfd, 0xfe, 0xff, 0x101, 0x108, 0x109, 0x10a, 0x129, 0x14b, 0x16f, 0x179,
        0x17a, 0x195, 0x196, 0x198, 0x1ff, 0x200, 0x201, 0x202, 0x203, 0x208, 0x209, 0x20f, 0x219, 0x21a, 0x21b,
    };
    for (uint16_t nOriginal : aOriginalNpcs) {
        if (nOriginal == nClassId) {
            return true;
        }
    }
    return false;
}

// CompileTxt halts on a missing file, and these two are missing from the original game.
static void * sCompileOptionalTxt(D2PoolManagerStrc * pMemory, const char * szTable, D2BinFieldInputStrc * pFields, int * pnRows, int32_t nRowSize) {
    *pnRows = 0;
    const bool bText = MonsterTbls::sgtDataTables.bUseTxt || !gbTxtAllocCountHeader;
    char szPath[260];
    snprintf(szPath, sizeof(szPath), "DATA\\GLOBAL\\EXCEL\\%s%s", szTable, bText ? ".txt" : ".bin");
    FILEREC * pFile = nullptr;
    if (!D2Hell::CheckIfFileExists(pMemory, szPath, &pFile, 1)) {
        return nullptr;
    }
    D2Hell::D2FileCloseFile(pMemory, pFile);
    return DataTbls::CompileTxt(pMemory, (char *)szTable, pFields, pnRows, nRowSize);
}

void AllocTables(D2PoolManagerStrc * pMemory) {
    D2BinFieldInputStrc aMenuFields[] = {
        {"npc", FIELDTYPE_NAME_INT, 0, offsetof(D2NpcMenuTxt, nNpc), &MonsterTbls::sgtDataTables.pTxtMonStatsLink},
        {"store like", FIELDTYPE_NAME_INT, 0, offsetof(D2NpcMenuTxt, nStoreLike), &MonsterTbls::sgtDataTables.pTxtMonStatsLink},
        {"act", FIELDTYPE_BYTE, 0, offsetof(D2NpcMenuTxt, nAct), 0},
        {"trade", FIELDTYPE_BYTE, 0, offsetof(D2NpcMenuTxt, bTrade), 0},
        {"gamble", FIELDTYPE_BYTE, 0, offsetof(D2NpcMenuTxt, bGamble), 0},
        {"repair", FIELDTYPE_BYTE, 0, offsetof(D2NpcMenuTxt, bRepair), 0},
        {"heal", FIELDTYPE_BYTE, 0, offsetof(D2NpcMenuTxt, bHeal), 0},
        {"gossip1", FIELDTYPE_KEY_WORD, 0, offsetof(D2NpcMenuTxt, aGossip[0]), (void *)DataTbls::FindStringId},
        {"gossip2", FIELDTYPE_KEY_WORD, 0, offsetof(D2NpcMenuTxt, aGossip[1]), (void *)DataTbls::FindStringId},
        {"gossip3", FIELDTYPE_KEY_WORD, 0, offsetof(D2NpcMenuTxt, aGossip[2]), (void *)DataTbls::FindStringId},
        {"gossip4", FIELDTYPE_KEY_WORD, 0, offsetof(D2NpcMenuTxt, aGossip[3]), (void *)DataTbls::FindStringId},
        {"gossip5", FIELDTYPE_KEY_WORD, 0, offsetof(D2NpcMenuTxt, aGossip[4]), (void *)DataTbls::FindStringId},
        {"gossip6", FIELDTYPE_KEY_WORD, 0, offsetof(D2NpcMenuTxt, aGossip[5]), (void *)DataTbls::FindStringId},
        {"end", FIELDTYPE_END, 0, 0, 0},
    };
    D2BinFieldInputStrc aStockFields[] = {
        {"npc", FIELDTYPE_NAME_INT, 0, offsetof(D2NpcStockTxt, nNpc), &MonsterTbls::sgtDataTables.pTxtMonStatsLink},
        {"code", FIELDTYPE_CODE_INT, 0, offsetof(D2NpcStockTxt, nItem), &MonsterTbls::sgtDataTables.sTxtItemsLink},
        {"min", FIELDTYPE_BYTE, 0, offsetof(D2NpcStockTxt, nMin), 0},
        {"max", FIELDTYPE_BYTE, 0, offsetof(D2NpcStockTxt, nMax), 0},
        {"magicmin", FIELDTYPE_BYTE, 0, offsetof(D2NpcStockTxt, nMagicMin), 0},
        {"magicmax", FIELDTYPE_BYTE, 0, offsetof(D2NpcStockTxt, nMagicMax), 0},
        {"magiclvl", FIELDTYPE_BYTE, 0, offsetof(D2NpcStockTxt, nMagicLvl), 0},
        {"permanent", FIELDTYPE_BYTE, 0, offsetof(D2NpcStockTxt, bPermanent), 0},
        {"end", FIELDTYPE_END, 0, 0, 0},
    };
    UnloadTables();
    gpNpcMenu = (D2NpcMenuTxt *)sCompileOptionalTxt(pMemory, "npcmenu", aMenuFields, &gnNpcMenu, sizeof(D2NpcMenuTxt));
    gpNpcStock = (D2NpcStockTxt *)sCompileOptionalTxt(pMemory, "npcstock", aStockFields, &gnNpcStock, sizeof(D2NpcStockTxt));

    for (int i = 0; i < gnNpcMenu; i++) {
        D2NpcMenuTxt & tRow = gpNpcMenu[i];
        if (sIsOriginalNpc(tRow.nNpc)) {
            tRow.nNpc = -1;
        }
        if (tRow.nAct < 1 || tRow.nAct > 5) {
            tRow.nAct = 1;
        }
        tRow.bRepair = tRow.bRepair && tRow.bTrade;
        // The strings that exist, first.
        int nGossip = 0;
        for (int j = 0; j < NPCMENU_GOSSIP_COUNT; j++) {
            const uint16_t nString = tRow.aGossip[j];
            tRow.aGossip[j] = 0;
            if (nString && nString != kUnknownStringId) {
                tRow.aGossip[nGossip++] = nString;
            }
        }
    }
    // The store rolls from min to max, so a max below its min is raised to it.
    for (int i = 0; i < gnNpcStock; i++) {
        D2NpcStockTxt & tRow = gpNpcStock[i];
        if (tRow.nMax < tRow.nMin) {
            tRow.nMax = tRow.nMin;
        }
        if (tRow.nMagicMax < tRow.nMagicMin) {
            tRow.nMagicMax = tRow.nMagicMin;
        }
    }
}

void UnloadTables() {
    DataTbls::UnloadBin(gpNpcMenu);
    DataTbls::UnloadBin(gpNpcStock);
    gpNpcMenu = nullptr;
    gnNpcMenu = 0;
    gpNpcStock = nullptr;
    gnNpcStock = 0;
}

const D2NpcMenuTxt * GetLine(int32_t nNpcClassId) {
    if (nNpcClassId < 0) {
        return nullptr;
    }
    for (int i = 0; i < gnNpcMenu; i++) {
        if (gpNpcMenu[i].nNpc == nNpcClassId) {
            return &gpNpcMenu[i];
        }
    }
    return nullptr;
}

const D2NpcStockTxt * GetStock(int * pnCount) {
    *pnCount = gnNpcStock;
    return gpNpcStock;
}

int32_t GetVendorClass(int32_t nNpcClassId) {
    const D2NpcMenuTxt * pRow = GetLine(nNpcClassId);
    if (pRow && pRow->bRepair) {
        return MONSTERCLASS_CHARSI;
    }
    if (pRow && (pRow->bTrade || pRow->bGamble)) {
        return MONSTERCLASS_AKARA;
    }
    return nNpcClassId;
}

} // namespace D2Common::DATATBLS::NpcMenuTbls
