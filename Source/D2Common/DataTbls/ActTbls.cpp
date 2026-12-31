// Redivivus' own code, not recovered from any Blizzard binary.

#include "Source/D2Common/DataTbls/ActTbls.h"
#include "Source/D2Common/D2Common.h"
#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/DataTbls/DataTbls.h"
#include "Source/D2Common/DataTbls/LvlTbls.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Logging/ProfCore.data.h"
#include "Source/D2Headers/D2MaxLevels.h"
#include "Source/D2Hell/D2Hell.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace D2Common::DATATBLS::ActTbls {

static D2AddedActTxt gaAddedActs[D2_MAX_ACTS - NUM_ACTS] = {};
static int gnAddedActs = 0;

// CompileTxt halts on a missing file, and this one is missing from the original game.
static BOOL sTableExists(D2PoolManagerStrc * pMemory, const char * szExtension) {
    char szPath[260];
    snprintf(szPath, sizeof(szPath), "DATA\\GLOBAL\\EXCEL\\addedact%s", szExtension);
    FILEREC * pFile = nullptr;
    if (!D2Hell::CheckIfFileExists(pMemory, szPath, &pFile, 1)) {
        return 0;
    }
    D2Hell::D2FileCloseFile(pMemory, pFile);
    return 1;
}

// A town of an added act is a level a mod added, and names that act in levels.txt.
static bool sTownIsOfAct(int nLevelId, int nAct) {
    if (nLevelId <= D2_LAST_ORIGINAL_LEVEL || nLevelId >= ITEMS::Items::sgptDataTable->nTxtLevelsSize) {
        return false;
    }
    const D2LevelsTxt * pLevel = LvlTbls::LevelsGetLine((eD2LevelId)nLevelId);
    return pLevel && (uint8_t)pLevel->Act == nAct;
}

// Blank cells read as 0.
static void sSetDefaults(D2AddedActTxt & tRow) {
    if (tRow.nLike < 1 || tRow.nLike > NUM_ACTS) {
        tRow.nLike = NUM_ACTS;
    }
    // Act V's numbers: SUnitMsg (start level), SUNITNPC (vendors) and ObjectsMode (chests).
    if (tRow.nStartLevel < 1 || tRow.nStartLevel > 99) {
        tRow.nStartLevel = 32;
    }
    if (tRow.nItemLevel < 1 || tRow.nItemLevel > 99) {
        tRow.nItemLevel = 45;
    }
    // Without both, the chests take the levels of the act it is like.
    const int nLevels = ITEMS::Items::sgptDataTable->nTxtLevelsSize;
    if (tRow.nChestLevelMin < 1 || tRow.nChestLevelMin >= nLevels || tRow.nChestLevelMax < 1 || tRow.nChestLevelMax >= nLevels) {
        tRow.nChestLevelMin = 0;
        tRow.nChestLevelMax = 0;
    }
    const bool bPortalLevel = tRow.nPortalLevel > 0 && tRow.nPortalLevel < nLevels;
    if (!bPortalLevel) {
        tRow.nPortalLevel = 0;
    }
    if (tRow.nPortalQuest < 0 || tRow.nPortalQuest >= QUEST_Respec) {
        tRow.nPortalQuest = 0;
    }
}

void Load(D2PoolManagerStrc * pMemory, BOOL bUseTxt) {
#define ADDEDACT_NUMBER(szColumn, tMember) \
        {(char *)szColumn, FIELDTYPE_INT, 0, offsetof(D2AddedActTxt, tMember), 0}
    D2BinFieldInputStrc aFields[] = {
        {(char *)"act", FIELDTYPE_ASCII, sizeof(D2AddedActTxt::szName) - 1, offsetof(D2AddedActTxt, szName), 0},
        ADDEDACT_NUMBER("town", nTown),
        ADDEDACT_NUMBER("like", nLike),
        ADDEDACT_NUMBER("startlevel", nStartLevel),
        ADDEDACT_NUMBER("itemlevel", nItemLevel),
        ADDEDACT_NUMBER("chestlevelmin", nChestLevelMin),
        ADDEDACT_NUMBER("chestlevelmax", nChestLevelMax),
        ADDEDACT_NUMBER("portallevel", nPortalLevel),
        ADDEDACT_NUMBER("portalquest", nPortalQuest),
        {(char *)"end", FIELDTYPE_END, 0, 0, 0},
    };
#undef ADDEDACT_NUMBER

    // With -txt, CompileTxt writes the .bin into the game's folder and reads it back, which halts where
    // no archive holds one and the folder is missing or not read. So the text is read as it is, which is
    // what CompileTxt does without the count header, and the .bin is only written.
    const bool bText = bUseTxt || !gbTxtAllocCountHeader;
    const auto bOldCountHeader = gbTxtAllocCountHeader;
    const int bOldUseTxt = MonsterTbls::sgtDataTables.bUseTxt;
    gbTxtAllocCountHeader = !bText;
    MonsterTbls::sgtDataTables.bUseTxt = 0;
    int nRows = 0;
    D2AddedActTxt * pRows = nullptr;
    if (sTableExists(pMemory, bText ? ".txt" : ".bin")) {
        pRows = (D2AddedActTxt *)DataTbls::CompileTxt(pMemory, (char *)"addedact", aFields, &nRows, sizeof(D2AddedActTxt));
    }
    if (pRows && bUseTxt) {
        DataTbls::StoreDataTables((char *)"addedact.bin", pRows, nRows * sizeof(D2AddedActTxt), nRows);
    }

    memset(gaAddedActs, 0, sizeof(gaAddedActs));
    gnAddedActs = 0;
    for (int i = 0; i < nRows && i < (int)_countof(gaAddedActs); i++) {
        if (!sTownIsOfAct(pRows[i].nTown, NUM_ACTS + i)) {
            break;
        }
        gaAddedActs[i] = pRows[i];
        sSetDefaults(gaAddedActs[i]);
        gnAddedActs++;
    }
    DataTbls::UnloadBin(pRows);
    gbTxtAllocCountHeader = bOldCountHeader;
    MonsterTbls::sgtDataTables.bUseTxt = bOldUseTxt;
}

int GetActCount() {
    return NUM_ACTS + gnAddedActs;
}

const D2AddedActTxt * GetLine(int nAct) {
    if (nAct < NUM_ACTS || nAct >= GetActCount()) {
        return nullptr;
    }
    return &gaAddedActs[nAct - NUM_ACTS];
}

int GetLikeAct(int nAct) {
    const D2AddedActTxt * pRow = GetLine(nAct);
    return pRow ? pRow->nLike - 1 : nAct;
}

int GetActOfAddedTown(int nLevelId) {
    for (int i = 0; i < gnAddedActs; i++) {
        if (gaAddedActs[i].nTown == nLevelId) {
            return NUM_ACTS + i;
        }
    }
    return -1;
}

} // namespace D2Common::DATATBLS::ActTbls
