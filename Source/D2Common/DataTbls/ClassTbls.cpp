// Redivivus' own code, not recovered from any Blizzard binary.

#include "Source/D2Common/DataTbls/ClassTbls.h"
#include "Source/D2Common/D2Common.h"
#include "Source/D2Common/D2Common.globals.h"
#include "Source/D2Common/DataTbls/DataTbls.h"
#include "Source/D2Common/DataTbls/MonsterTbls.h"
#include "Source/D2Common/Items/Items.h"
#include "Source/D2Common/Logging/ProfCore.data.h"
#include "Source/D2Hell/D2Hell.h"
#include "Source/D2Lang/D2Lang.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

namespace D2Common::DATATBLS::ClassTbls {

static D2AddedClassTxt gaAddedClasses[CLASS_COUNT - NUM_PLAYERCLASS] = {};
static int gnAddedClasses = 0;

// The class whose rules in the code differ least from the common case.
constexpr uint8_t kDefaultLikeClass = PLAYERCLASS_NECROMANCER;

// CompileTxt halts on a missing file, and this one is missing from the original game.
static BOOL sTableExists(D2PoolManagerStrc * pMemory, const char * szExtension) {
    char szPath[260];
    snprintf(szPath, sizeof(szPath), "DATA\\GLOBAL\\EXCEL\\addedclass%s", szExtension);
    FILEREC * pFile = nullptr;
    if (!D2Hell::CheckIfFileExists(pMemory, szPath, &pFile, 1)) {
        return 0;
    }
    D2Hell::D2FileCloseFile(pMemory, pFile);
    return 1;
}

static uint8_t sFindLikeClass(const char (&szCode)[4]) {
    static const char aCodes[NUM_PLAYERCLASS][4] = { "ama", "sor", "nec", "pal", "bar", "dru", "ass" };
    for (int i = 0; i < NUM_PLAYERCLASS; i++) {
        if (!_strnicmp(szCode, aCodes[i], sizeof(szCode) - 1)) {
            return (uint8_t)i;
        }
    }
    return kDefaultLikeClass;
}

void Load(D2PoolManagerStrc * pMemory, BOOL bUseTxt) {
#define ADDEDCLASS_STRING(szColumn, tMember) \
        {(char *)szColumn, FIELDTYPE_ASCII, sizeof(D2AddedClassTxt::tMember) - 1, offsetof(D2AddedClassTxt, tMember), 0}
#define ADDEDCLASS_TAB_STRING(szColumn, i) \
        {(char *)szColumn, FIELDTYPE_ASCII, sizeof(D2AddedClassTxt::aszStrTab[0]) - 1, offsetof(D2AddedClassTxt, aszStrTab) + (i) * sizeof(D2AddedClassTxt::aszStrTab[0]), 0}
    D2BinFieldInputStrc aFields[] = {
        ADDEDCLASS_STRING("class", szName),
        {(char *)"token", FIELDTYPE_RAW4, 0, offsetof(D2AddedClassTxt, szToken), 0},
        {(char *)"like", FIELDTYPE_RAW4, 0, offsetof(D2AddedClassTxt, szLike), 0},
        {(char *)"x", FIELDTYPE_INT, 0, offsetof(D2AddedClassTxt, nPosX), 0},
        {(char *)"y", FIELDTYPE_INT, 0, offsetof(D2AddedClassTxt, nPosY), 0},
        {(char *)"close1", FIELDTYPE_BYTE, 0, offsetof(D2AddedClassTxt, aCloseColumn) + 0, 0},
        {(char *)"close2", FIELDTYPE_BYTE, 0, offsetof(D2AddedClassTxt, aCloseColumn) + 1, 0},
        {(char *)"close3", FIELDTYPE_BYTE, 0, offsetof(D2AddedClassTxt, aCloseColumn) + 2, 0},
        ADDEDCLASS_STRING("strname", szStrName),
        ADDEDCLASS_STRING("strdesc", szStrDesc),
        ADDEDCLASS_TAB_STRING("strtab1", 0),
        ADDEDCLASS_TAB_STRING("strtab2", 1),
        ADDEDCLASS_TAB_STRING("strtab3", 2),
        ADDEDCLASS_STRING("frontend", szFrontEnd),
        ADDEDCLASS_STRING("skillicon", szSkillIcon),
        ADDEDCLASS_STRING("skilltree", szSkillTree),
        ADDEDCLASS_STRING("partyicon", szPartyIcon),
        ADDEDCLASS_STRING("selectsound", szSelectSound),
        ADDEDCLASS_STRING("deselectsound", szDeselectSound),
        {(char *)"end", FIELDTYPE_END, 0, 0, 0},
    };
#undef ADDEDCLASS_STRING
#undef ADDEDCLASS_TAB_STRING

    // With -txt, CompileTxt writes the .bin into the game's folder and reads it back, which halts where
    // no archive holds one and the folder is missing or not read. So the text is read as it is, which is
    // what CompileTxt does without the count header, and the .bin is only written.
    const bool bText = bUseTxt || !gbTxtAllocCountHeader;
    const auto bOldCountHeader = gbTxtAllocCountHeader;
    const int bOldUseTxt = MonsterTbls::sgtDataTables.bUseTxt;
    gbTxtAllocCountHeader = !bText;
    MonsterTbls::sgtDataTables.bUseTxt = 0;
    int nRows = 0;
    D2AddedClassTxt * pRows = nullptr;
    if (sTableExists(pMemory, bText ? ".txt" : ".bin")) {
        pRows = (D2AddedClassTxt *)DataTbls::CompileTxt(pMemory, (char *)"addedclass", aFields, &nRows, sizeof(D2AddedClassTxt));
    }
    if (pRows && bUseTxt) {
        DataTbls::StoreDataTables((char *)"addedclass.bin", pRows, nRows * sizeof(D2AddedClassTxt), nRows);
    }

    memset(gaAddedClasses, 0, sizeof(gaAddedClasses));
    gnAddedClasses = nRows < (int)_countof(gaAddedClasses) ? nRows : (int)_countof(gaAddedClasses);
    for (int i = 0; i < gnAddedClasses; i++) {
        D2AddedClassTxt & tRow = gaAddedClasses[i];
        tRow = pRows[i];
        tRow.nLikeClass = sFindLikeClass(tRow.szLike);
        // The engine compares tokens as four characters, padded with spaces.
        for (char & c : tRow.szToken) {
            c = !c ? ' ' : c >= 'a' && c <= 'z' ? (char)(c - 'a' + 'A') : c;
        }
        for (uint8_t & nColumn : tRow.aCloseColumn) {
            if (nColumn < 1 || nColumn > 3) {
                nColumn = 3;
            }
        }
    }
    DataTbls::UnloadBin(pRows);
    gbTxtAllocCountHeader = bOldCountHeader;
    MonsterTbls::sgtDataTables.bUseTxt = bOldUseTxt;
}

const D2AddedClassTxt * GetLine(int nClass) {
    if (nClass < NUM_PLAYERCLASS || nClass >= GetClassCount()) {
        return nullptr;
    }
    return &gaAddedClasses[nClass - NUM_PLAYERCLASS];
}

int GetClassCount() {
    return NUM_PLAYERCLASS + gnAddedClasses;
}

BOOL IsPlayable(uint32_t nClass) {
    if (nClass < NUM_PLAYERCLASS) {
        return 1;
    }
    return nClass < CLASS_COUNT && ITEMS::Items::sgptDataTable && (int)nClass < ITEMS::Items::sgptDataTable->nTxtCharStatsSize;
}

int GetLikeClass(int nClass) {
    if (nClass < NUM_PLAYERCLASS || nClass >= CLASS_COUNT) {
        return nClass;
    }
    const D2AddedClassTxt * pRow = GetLine(nClass);
    return pRow ? pRow->nLikeClass : kDefaultLikeClass;
}

uint16_t * GetText(const char * szKey) {
    static uint16_t awszText[4][256];
    static int nNext = 0;
    if (*szKey) {
        if (uint16_t * pwszText = D2Lang::StrTable::strtable::GetStringByKey((uint8_t *)szKey)) {
            return pwszText;
        }
    }
    nNext = (nNext + 1) % (int)_countof(awszText);
    D2Lang::toUnicode(awszText[nNext], (char *)szKey, _countof(awszText[nNext]));
    return awszText[nNext];
}

} // namespace D2Common::DATATBLS::ClassTbls
