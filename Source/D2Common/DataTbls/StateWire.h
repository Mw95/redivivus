#pragma once

#include "Source/D2Common/D2Common.h"
#include "Source/D2Headers/d2_platform.h"

// Redivivus' own file. How a States.txt row id travels in the unit state packets (0xA7, 0xA8, 0xA9, 0xAA).
//
// 1.14d sends the id as one byte and ends the 0xAA list with 0xff, so it stops at 255 rows. With 255
// rows or fewer the packets are 1.14d's, byte for byte. A mod with more rows uses the wide form:
//   0xA7, 0xA8, 0xA9: the id's low 8 bits stay in the state byte, bits 8..11 go in bits 3..6 of the
//                     unit type byte (a unit type is 0..5), so no packet changes its size;
//   0xAA:             each id, and the marker that ends the list, takes 12 bits instead of 8.
// Client and server load the same States.txt, so both sides pick the same form.

namespace D2Common::DATATBLS::StateWire {

enum : int {
    UNIT_TYPE_BITS = 3,
    NARROW_ID_BITS = 8,
    WIDE_ID_BITS = 12,
};

static_assert(LAST_STATE_MARKER == (1 << NARROW_ID_BITS) - 1, "the narrow marker is the highest 8-bit id");
static_assert(LAST_WIDE_STATE_MARKER == (1 << WIDE_ID_BITS) - 1, "the wide marker is the highest 12-bit id");
static_assert(MAX_STATES == LAST_WIDE_STATE_MARKER, "every row id is below the wide marker");
static_assert(MAX_STATE_BLOCKS * 32 >= MAX_STATES, "a state flag copy holds one bit per row");

static inline bool IsWide() {
    return ITEMS::Items::sgptDataTable->nStates > LAST_STATE_MARKER;
}

// The unit type byte of 0xA7, 0xA8 and 0xA9.
static inline uint8_t PackUnitType(uint32_t eUnitType, eD2States eState) {
    if (!IsWide()) {
      return (uint8_t)eUnitType;
    }
    return (uint8_t)(eUnitType | (eState >> NARROW_ID_BITS) << UNIT_TYPE_BITS);
}

static inline UNIT_TYPE UnpackUnitType(uint8_t nUnitTypeByte) {
    return (UNIT_TYPE)(IsWide() ? nUnitTypeByte & ((1 << UNIT_TYPE_BITS) - 1) : nUnitTypeByte);
}

static inline eD2States UnpackState(uint8_t nUnitTypeByte, uint8_t nStateByte) {
    if (!IsWide()) {
      return nStateByte;
    }
    return (eD2States)(nUnitTypeByte >> UNIT_TYPE_BITS) << NARROW_ID_BITS | nStateByte;
}

// 0xAA: the bits an id takes in the list, and the id that ends it.
static inline int ListIdBits() {
    return IsWide() ? WIDE_ID_BITS : NARROW_ID_BITS;
}

static inline int ListEndMarker() {
    return IsWide() ? LAST_WIDE_STATE_MARKER : LAST_STATE_MARKER;
}

} // namespace D2Common::DATATBLS::StateWire
