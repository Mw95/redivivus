// The NPC speech-entry lookup: its own 1.14d object (004b1d70..004b1db3), between the dialog
// placement and the empty dialog draw handler. It writes nothing, so a caller that sees this body drops
// a call whose result it discards; ShowAkaraRespecConfirm and
// AkaraRespecOptionCallback discard the result and the original still calls it, which only a
// caller compiled without this body does. It reads npcmenu's speech table and its count
// (0072554c, inside npcmenu's data). The name is from the content; no __FILE__ names it.

#include "Source/D2Client/UI/npcmenu.h"
#include "Source/D2Client/D2Client.globals.h"
#include "Source/D2Headers/d2_platform.h"
#include "Source/D2Client/UI/npcmenu.data.h"
#include "Source/D2Common/DataTbls/NpcMenuTbls.h"

namespace D2Client::UI::npcmenu {

// Fills the last speech entry with the gossip of an NPC that npcmenu.txt adds, and picks a line. The
// entry is past D2NPCSpeechCount: the loops that roll a line for every NPC use the player's seed.
static bool FillAddedNpcSpeech(int32_t nNpcClassId, D2NPCSpeechStrc * pSpeech) {
    static D2SpeechBankStrc aBank[NPCMENU_GOSSIP_COUNT];
    const D2NpcMenuTxt* pNpcMenu = ::D2Common::DATATBLS::NpcMenuTbls::GetLine(nNpcClassId);
    if (!pNpcMenu || !pNpcMenu->aGossip[0]) {
      return false;
    }

    int nCount = 0;
    while (nCount < NPCMENU_GOSSIP_COUNT && pNpcMenu->aGossip[nCount]) {
      aBank[nCount].wStringId = pNpcMenu->aGossip[nCount];
      aBank[nCount].nPlayerClass = 7; // any class
      nCount++;
    }

    pSpeech->nNpcID = nNpcClassId;
    pSpeech->pBank = aBank;
    pSpeech->nCount = nCount;
    pSpeech->nGossip = GetTickCount() % nCount;
    return true;
}

BOOL __stdcall CheckSpeachVersusInteractedUnit() {
    if (FillAddedNpcSpeech(sgUIState.nCurrentInteractedNpcClassId, &D2NPCSpeech[D2NPCSpeechCount])) {
      return D2NPCSpeechCount;
    }

    int nSpeechIdx = 0;
    BOOL bFound = FALSE;
    while (nSpeechIdx < D2NPCSpeechCount) {
      if (bFound) {
        break;
      }
      if (D2NPCSpeech[nSpeechIdx].nNpcID == sgUIState.nCurrentInteractedNpcClassId) {
        bFound = TRUE;
      } else {
        nSpeechIdx++;
      }
    }

    if (bFound == TRUE) {
      return nSpeechIdx;
    }

    return 0;
}

} // namespace D2Client::UI::npcmenu
