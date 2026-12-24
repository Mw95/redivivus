# The stat limit

1.14d stops at start-up when `itemstatcost.txt` has more than 511 rows. Redivivus accepts up to
4096 (`MAX_STATS` in `Source/D2Headers/D2OriginalLimits.h`), so a mod can add stats after the
359 of the game.

## What stays 1.14d's

With 511 rows or fewer nothing changes: saves and item, state and monster packets are bit for bit
those of 1.14d.

## What a longer table writes

1.14d spells a stat id in 9 bits and ends a stat list with `0x1ff`. Once the table has more than 511
rows (`Source/D2Common/Stats/StatIdStream.inline.h`):

|Id|Bits|
|-|-|
|0 to 509|the id, 9 bits, as before|
|510 and up|`0x1fe` in 9 bits, then the id in 16|
|end of the list|`0x1ff`, 9 bits, as before|

- A mod that grows past 511 rows still loads its older saves, unless something in them uses the stat
  of row 510.
- A save or a server with such a table needs the same table on the other side, and Redivivus on both:
  1.14d cannot read the longer ids. Do not go back below 512 rows with those saves.

## Stats of the character

A changed character stat with the `Saved` flag is sent to its player with the stat id in one byte, and
1.14d halts on ids of 255 and up. Redivivus sends those as two packets 1.14d never sends: `0x1E` on
attribute `0xff` with the stat id as its value, then `0x1F` on attribute `0xff` with the stat's value.

## What is still limited

- An item packet holds 244 bytes of item and a state or monster packet 244 of stats, whatever the
  number of rows. An escaped id costs 16 bits more, so put stats that many items carry in free rows
  below 510 first.
- A state sends at most 16 of its stats.
