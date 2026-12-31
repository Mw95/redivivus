#pragma once

#include <cstdint>

// Redivivus' own file: how many levels (rows of levels.txt) and level types (rows of lvltypes.txt)
// the engine takes, and how a level id past 1.14d's range travels.

// The rows of levels.txt, ids 0 to D2_MAX_LEVELS - 1. 1024 is the size of 1.14d's per-game tables by
// level id (it takes 1023 rows of them, and its packets and portals only carry ids up to 255), so at
// 1024 the game's memory layout is the original's, which the replay recorder reads. A build that
// needs more levels defines it higher and generates the replay schema again
// (Redivivus/tools/replay-gen). The packets below carry twelve bits of a level id, so 4096 is the
// most it can be.
#ifndef D2_MAX_LEVELS
#define D2_MAX_LEVELS 1024
#endif

// The level types the automap has a tile range for: 36 in 1.14d. lvltypes.txt itself has no limit;
// a type from here on draws no automap.
#ifndef D2_MAX_LEVEL_TYPES
#define D2_MAX_LEVEL_TYPES 1024
#endif

// The last level id 1.14d's own data has (LEVEL_UberTristram). The act of a level up to here is
// 1.14d's fixed id range; the act of a later one is its Act column in levels.txt.
#define D2_LAST_ORIGINAL_LEVEL 136

static_assert(D2_MAX_LEVELS >= 1024 && D2_MAX_LEVELS <= 4096, "D2_MAX_LEVELS: 1.14d's tables have 1024, the room and portal packets carry 12 bits");
static_assert(D2_MAX_LEVEL_TYPES >= 36, "D2_MAX_LEVEL_TYPES: 1.14d's data has 36");

// SCMD_NEWROOM (0x07) and SCMD_REMOVEROOM (0x08) have one byte for the level id. Bits 8 to 11 of
// the id go into the top two bits of the room's tile x and y. Those are free: a unit's position is
// a 16-bit subtile coordinate, five to a tile, so no tile coordinate reaches 0x4000. The packet of
// an id below 256 is 1.14d's, bit for bit.
inline uint16_t D2PackRoomTileX(uint16_t nTileX, uint32_t nLevelId) {
    return (uint16_t)(nTileX | (nLevelId >> 8 & 3) << 14);
}
inline uint16_t D2PackRoomTileY(uint16_t nTileY, uint32_t nLevelId) {
    return (uint16_t)(nTileY | (nLevelId >> 10 & 3) << 14);
}
inline uint16_t D2UnpackRoomTile(uint16_t nPacked) {
    return (uint16_t)(nPacked & 0x3fff);
}
inline uint32_t D2UnpackRoomLevelId(uint8_t nLevelIdLow, uint16_t nPackedX, uint16_t nPackedY) {
    return nLevelIdLow | (uint32_t)(nPackedX >> 14) << 8 | (uint32_t)(nPackedY >> 14) << 10;
}

// The portal packet (0x60) has one byte for the destination level too. Bits 8 to 11 of the id go
// into the high half of its flags byte: the portal flags are 1, 2 and 4.
inline uint8_t D2PackPortalFlags(uint8_t nPortalFlags, uint32_t nLevelId) {
    return (uint8_t)((nPortalFlags & 0xf) | (nLevelId >> 8 & 0xf) << 4);
}
inline uint32_t D2UnpackPortalLevelId(uint8_t nLevelIdLow, uint8_t nPackedFlags) {
    return nLevelIdLow | (uint32_t)(nPackedFlags >> 4) << 8;
}

// A portal object keeps its destination level in nShrineId, with the bits above the byte in
// nDestLevelIdHigh (T is D2UnitDataObjectStrc or the record of an inactive object).
template <typename T>
inline uint32_t D2GetPortalLevelId(const T * pData) {
    return pData->nShrineId | (uint32_t)pData->nDestLevelIdHigh << 8;
}
template <typename T>
inline void D2SetPortalLevelId(T * pData, uint32_t nLevelId) {
    pData->nShrineId = (uint8_t)nLevelId;
    pData->nDestLevelIdHigh = (uint8_t)(nLevelId >> 8);
}
