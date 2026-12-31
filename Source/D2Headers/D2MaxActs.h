#pragma once

// Redivivus' own file: how many acts the engine takes. The original five are NUM_ACTS; a mod adds
// the rest with addedact.txt (Source/D2Common/DataTbls/ActTbls.h, docs/adding-acts.md).
//
// Room for the added ones exists whether or not a mod uses it. The act travels as a byte and a
// character's save keeps it in seven bits, so the limit is only the size of a few small tables.
#ifndef D2_MAX_ACTS
#define D2_MAX_ACTS 10
#endif

static_assert(D2_MAX_ACTS > 5 && D2_MAX_ACTS <= 127, "D2_MAX_ACTS: 1.14d has five acts, the save has seven bits for one");
