// Redivivus' own code, not recovered from any Blizzard binary.
#pragma once

// Player classes that a mod adds after the Assassin: addedclass.txt.
//
// The original tables (charstats, plrtype, playerclass, skills, ...) already hold a class each and
// take more rows. What 1.14d decides in the code instead, class by class, comes from this table for
// the added ones. docs/adding-classes.md describes the columns.

#include "Source/D2Headers/d2_platform.h"
#include "Source/D2Headers/d2_enums.h"
#include "Source/D2Common/D2UnitStrc.h"
#include "Source/D2Headers/D2UnitAccess.h"

struct D2PoolManagerStrc;

constexpr int ADDEDCLASS_TABS = 3;

// One row of addedclass.bin. The first row is class 7, the second class 8, and so on.
struct D2AddedClassTxt {
    char szName[32];
    char szToken[4];                      // the graphics token of plrtype.txt: "WK"
    char szLike[4];                       // the original class whose hard-coded rules it follows: "nec"
    int32_t nPosX;                        // on the create-character screen
    int32_t nPosY;
    uint8_t aCloseColumn[ADDEDCLASS_TABS]; // the skill tree's close button on each page: 1 left, 2 middle, 3 right
    uint8_t nLikeClass;                   // szLike as a class id, set when the table is loaded
    char szStrName[32];                   // string keys
    char szStrDesc[128];
    char aszStrTab[ADDEDCLASS_TABS][64];
    char szFrontEnd[64];                  // below data\global\ui\FrontEnd
    char szSkillIcon[64];                 // below data\global\ui
    char szSkillTree[64];
    char szPartyIcon[64];
    char szSelectSound[64];               // below data\global\sfx
    char szDeselectSound[64];
};
static_assert(sizeof(D2AddedClassTxt) == 788, "addedclass.bin holds these rows");

namespace D2Common::DATATBLS::ClassTbls {

// Reads the table, which may be missing. bUseTxt compiles addedclass.txt first, as -txt does for
// every other table. The rows are copied out, so they outlive the pool and stay for the front end.
void Load(D2PoolManagerStrc * pMemory, BOOL bUseTxt);

// The row of an added class, or null: for the original seven, and without the table.
const D2AddedClassTxt * GetLine(int nClass);

// The classes the front end offers: the original seven and one per row.
int GetClassCount();

// Whether the game can create a player of this class: charstats.txt has its row.
BOOL IsPlayable(uint32_t nClass);

// Gives an added class the original class it behaves like, the Necromancer if it names none.
// Every other value comes back as it is.
int GetLikeClass(int nClass);

// The text of a string key, or the key itself when no string table has it, so that a missing
// string shows on the screen. The result is good for the next few calls.
uint16_t * GetText(const char * szKey);

} // namespace D2Common::DATATBLS::ClassTbls

// The class whose hard-coded rules a player class follows. For class ids of players only: 7 is also a monster.
inline int PlayerLikeClass(int nClass) {
    return D2Common::DATATBLS::ClassTbls::GetLikeClass(nClass);
}

// The same for a unit of any type: other units keep their class id, no unit gives -1.
inline int UnitLikeClass(const ::UNIT * pUnit) {
    if (!pUnit) {
        return -1;
    }
    return UnitGetType(pUnit) == UNIT_PLAYER ? PlayerLikeClass(UnitGetClass(pUnit)) : UnitGetClass(pUnit);
}
