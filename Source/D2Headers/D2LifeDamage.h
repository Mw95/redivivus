#pragma once

#include <climits>
#include <cstdint>
#include "Source/D2Headers/D2OriginalLimits.h"
#include "Source/D2Headers/d2_enums.h"
#include "Source/D2Headers/d2_platform.h"

// Redivivus' own file. Life and damage are fixed point: HITPOINT_SHIFT (8) fraction bits, so 1.14d's
// int32 ends at 8,388,607 points. They are carried here in an int64_t, up to 2,147,483,647 points.
// Every other stat keeps the int32 it has in 1.14d, wrap-around included: experience runs past
// 2^31 on purpose, and charges and by-time bonuses are bits packed into the value.

// The most life a unit can have, and the most damage one hit can do, in points and in fixed point.
constexpr int64_t D2_LIFE_MAX_POINTS = INT32_MAX;
constexpr int64_t D2_LIFE_MAX = D2_LIFE_MAX_POINTS << HITPOINT_SHIFT;

// A field that holds life or damage in one of the game's own structures. D2_ORIGINAL_LAYOUT gives
// 1.14d's width back: the replay recorder reads the original Game.exe's memory through these
// structures (cmake/server-library.cmake), and nothing else is built with it.
#if defined(D2_ORIGINAL_LAYOUT)
typedef int32_t D2LifeField;
#else
typedef int64_t D2LifeField;
#endif

constexpr int32_t D2ClampToInt32(int64_t nValue) {
    return nValue > INT32_MAX ? INT32_MAX : nValue < INT32_MIN ? INT32_MIN : (int32_t)nValue;
}

// Limits a life or damage amount to what the engine carries, so that sums of them cannot overflow.
constexpr int64_t D2ClampLife(int64_t nValue) {
    return nValue > D2_LIFE_MAX ? D2_LIFE_MAX : nValue < -D2_LIFE_MAX ? -D2_LIFE_MAX : nValue;
}

// Whether a stat holds life or damage, and is therefore stored in full rather than as an int32.
constexpr bool D2StatIsLifeOrDamage(int nStatId) {
    switch (nStatId) {
      case STATS_HITPOINTS:
      case STATS_MAXHP:
      case STATS_HPREGEN:
      case STATS_MINDAMAGE:
      case STATS_MAXDAMAGE:
      case STATS_SECONDARY_MINDAMAGE:
      case STATS_SECONDARY_MAXDAMAGE:
      case STATS_FIREMINDAM:
      case STATS_FIREMAXDAM:
      case STATS_LIGHTMINDAM:
      case STATS_LIGHTMAXDAM:
      case STATS_MAGICMINDAM:
      case STATS_MAGICMAXDAM:
      case STATS_COLDMINDAM:
      case STATS_COLDMAXDAM:
      case STATS_POISONMINDAM:
      case STATS_POISONMAXDAM:
      case STATS_BURNINGMIN:
      case STATS_BURNINGMAX:
        return true;
      default:
        return false;
    }
}

// What the stat list stores for a computed value of this stat.
constexpr int64_t D2NormalizeStatValue(int nStatId, int64_t nValue) {
    return D2StatIsLifeOrDamage(nStatId) ? D2ClampLife(nValue) : (int64_t)(int32_t)(uint32_t)(uint64_t)nValue;
}

// D2ApplyPercent for life and damage. It rounds exactly as D2ApplyPercent does (including the coarse
// divide-first path), so any result that fits an int32 is the one 1.14d computes.
inline int64_t D2ApplyPercent64(int64_t nValue, int64_t nPercent, int64_t n100Percent) {
    if (!n100Percent) {
      return 0;
    }

    int64_t nFactor = nPercent;
    int64_t nOther = nValue;
    bool bDivideFirst = false;
    if (nValue > 0x100000) {
      bDivideFirst = n100Percent <= nValue >> 4;
      nFactor = nValue;
      nOther = nPercent;
    } else if (nPercent > 0x10000) {
      bDivideFirst = n100Percent <= nPercent >> 4;
    }
    if (bDivideFirst) {
      nFactor /= n100Percent;
      n100Percent = 1;
    }

    // Scaling a life by a ratio of two lives can pass 64 bits: drop low bits of the ratio's two sides.
    const auto Magnitude = [](int64_t n) { return n < 0 ? 0 - (uint64_t)n : (uint64_t)n; };
    while (nOther && Magnitude(nFactor) > (uint64_t)INT64_MAX / Magnitude(nOther)) {
      if (n100Percent / 2 == 0) {
        return (nFactor < 0) != (nOther < 0) ? -D2_LIFE_MAX : D2_LIFE_MAX;
      }
      (Magnitude(nFactor) > Magnitude(nOther) ? nFactor : nOther) /= 2;
      n100Percent /= 2;
    }

    return D2ClampLife(nFactor * nOther / n100Percent);
}

// Rolls 0 up to but not including nRange. It draws from the seed exactly as RandomRandomNumberSelector
// does; a range past an int32 is rolled in whole points.
template <class TSeed> inline int64_t D2RollLife(TSeed* pSeed, int64_t nRange) {
    if (nRange <= INT32_MAX) {
      return nRange <= 0 ? 0 : D2_SeedRollLimited(pSeed, (int)nRange);
    }

    return (int64_t)D2_SeedRollLimited(pSeed, (int)(D2ClampLife(nRange) >> HITPOINT_SHIFT)) << HITPOINT_SHIFT;
}
