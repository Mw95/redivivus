// Redivivus' own code, not recovered from any Blizzard binary.
#pragma once

// Acts that a mod adds after Act V: addedact.txt.
//
// levels.txt, lvltypes.txt, monpreset.txt and treasureclassex.txt already name an act per row and
// take more of them. What 1.14d decides in the code instead, act by act, comes from this table for
// the added ones. docs/adding-acts.md describes the columns.

#include "Source/D2Headers/d2_platform.h"
#include "Source/D2Headers/d2_enums.h"
#include "Source/D2Headers/D2MaxActs.h"
#include "Source/D2Headers/D2OriginalLimits.h"

struct D2PoolManagerStrc;

// One row of addedact.bin. The first row is Act VI, the second Act VII, and so on.
struct D2AddedActTxt {
    char szName[32];         // for the reader of the table
    int32_t nTown;           // the level id of its town; a row without one ends the table
    int32_t nLike;           // 1 to 5: the original act whose rules in the code it follows
    int32_t nStartLevel;     // the level a character created in this act starts with
    int32_t nItemLevel;      // the highest item level its vendors sell
    int32_t nChestLevelMin;  // its first and last level: a chest's place between them picks class A, B or C
    int32_t nChestLevelMax;
    int32_t nPortalLevel;    // the level where the red portal to its town stands, 0 for none
    int32_t nPortalQuest;    // the quest that opens it (eQuestId), 0 for always open
};
static_assert(sizeof(D2AddedActTxt) == 64, "addedact.bin holds these rows");

namespace D2Common::DATATBLS::ActTbls {

// Reads the table, which may be missing. bUseTxt compiles addedact.txt first, as -txt does for
// every other table. Call it once levels.txt is loaded: a row whose town is not a level of its act
// is dropped, with those after it. The rows are copied out, so they outlive the pool.
void Load(D2PoolManagerStrc * pMemory, BOOL bUseTxt);

// The acts of the game: the original five and one per row.
int GetActCount();

// The row of an added act (5 is Act VI), or null: for the original five, and without the table.
const D2AddedActTxt * GetLine(int nAct);

// Gives an added act the original act it behaves like. Every other value comes back as it is.
int GetLikeAct(int nAct);

// The added act this level is the town of, or -1.
int GetActOfAddedTown(int nLevelId);

} // namespace D2Common::DATATBLS::ActTbls

// How many acts there are, and the act whose hard-coded rules an act (0 is Act I) follows.
inline int D2ActCount() {
    return D2Common::DATATBLS::ActTbls::GetActCount();
}
inline eAct LikeAct(int nAct) {
    return (eAct)D2Common::DATATBLS::ActTbls::GetLikeAct(nAct);
}
