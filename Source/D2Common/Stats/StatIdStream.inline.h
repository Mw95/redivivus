#pragma once
#if defined(D2_MODULE_LIBRARIES) && defined(D2_MODULE_STRICT) && !defined(D2_GATE_FROM_ROOT) && !defined(D2_SEES_D2Common)
#error "D2Common header included by a module that may not use D2Common (original DLL import graph; see module-gates.tsv)"
#endif

#include "Source/D2Common/Items/Items.h"
#include "Source/D2Headers/D2OriginalLimits.h"
#include "Source/Fog/BitBuffer.h"

// Redivivus' own file. How a stat id is spelled in a bit stream: the stat lists of items and
// characters in a save, and of items, states and monsters on the wire.
//
// 1.14d writes every id in 9 bits and ends a list with LAST_STAT_MARKER, so it has room for
// MAX_STATS_CLASSIC stats. A table of up to that many rows is still written exactly so. With a longer
// table (a mod's) STAT_ID_ESCAPE in the 9 bits says that the id follows in STAT_ID_EXTENDED_BITS
// bits, and every id from STAT_ID_ESCAPE up is written that way. The ids below it keep their 9 bits,
// so a mod that grows past MAX_STATS_CLASSIC still reads the lists it wrote before, unless they hold
// the stat of row STAT_ID_ESCAPE itself. Format: docs/stat-limit.md.

namespace D2Common::Stats {

static inline bool StatIdsAreExtendedInline() {
    return ITEMS::Items::sgptDataTable->nNumStats > MAX_STATS_CLASSIC;
}

static inline void WriteStatIdInline(D2BitBufferStrc * pBitBuffer, int32_t nStatId) {
    if (nStatId >= STAT_ID_ESCAPE && StatIdsAreExtendedInline()) {
      Fog::BitBuffer::WriteValueToBitBuffer(pBitBuffer, STAT_ID_ESCAPE, STAT_ID_BITS);
      Fog::BitBuffer::WriteValueToBitBuffer(pBitBuffer, nStatId, STAT_ID_EXTENDED_BITS);
      return;
    }

    Fog::BitBuffer::WriteValueToBitBuffer(pBitBuffer, nStatId, STAT_ID_BITS);
}

static inline void WriteStatListEndInline(D2BitBufferStrc * pBitBuffer) {
    Fog::BitBuffer::WriteValueToBitBuffer(pBitBuffer, LAST_STAT_MARKER, STAT_ID_BITS);
}

// The next id of a list, or STATS_NONE at its end. An id is not checked against the table.
static inline int32_t ReadStatIdInline(D2BitBufferStrc * pBitBuffer) {
    const int32_t nStatId = Fog::BitBuffer::ReadUnsigned(pBitBuffer, STAT_ID_BITS);
    if (nStatId == LAST_STAT_MARKER) {
      return STATS_NONE;
    }
    if (nStatId == STAT_ID_ESCAPE && StatIdsAreExtendedInline()) {
      return Fog::BitBuffer::ReadUnsigned(pBitBuffer, STAT_ID_EXTENDED_BITS);
    }

    return nStatId;
}

}  // namespace D2Common::Stats
