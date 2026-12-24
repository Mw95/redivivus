# Life and damage limits

1.14d keeps life and damage in a signed 32-bit integer with 8 fraction bits, so both end at
8,388,607 points and wrap to negative numbers after that. Redivivus carries them in 64 bits. A unit's
life and the damage of one hit can both reach 2,147,483,647 points, and a value past that stays at
the limit instead of wrapping.

Anything that fits 1.14d's limit gives the same number as before, with the same rolls from the seed.

## What a mod can reach

| |1.14d|here|
|-|-|-|
|Monster and pet life on the server|8,388,607|2,147,483,647|
|Damage of one hit, each element and the total|8,388,607|2,147,483,647|
|Player life on the server|8,388,607|2,147,483,647|
|Player life shown on that player's screen|32,767|8,388,607|

A monster's life bar needs nothing more: the server sends it as a share of the maximum.

## What the data files and the save still limit

- `MinHP` and `MaxHP` in `monstats.txt` are 16-bit. They are percentages of the life in
  `monlvl.txt`, which is 32-bit, so large monster life comes from raising the `monlvl.txt` columns.
- The base damage columns of weapons in `items.txt` are one byte. Larger weapon damage comes from
  properties, skills and percentages.
- A character's life, and an item's bonuses, are saved with the number of bits given in
  `itemstatcost.txt` (`CSvBits` and `Save Bits`). Raise those for larger values; this changes the
  save format for that mod.

## The network

The packets are 1.14d's. The two that carry a player's life have 15 bits for it. When a player has
more than 32,767 life, the server fills them with 32,767 and sends the full value after them in the
packet that sets one attribute (0x1F), which every 1.14d client reads. That one ends at 8,388,607
points, which is why the player's own screen does.

## For code

- `Source/D2Headers/D2LifeDamage.h` has the limits, the list of stats stored in full, and the
  percentage and roll helpers.
- The stat functions with `64` at the end of the name return and take the whole value. The ones
  without it still work with an `int`, and limit life and damage to what an `int` holds. Use the `64`
  ones for life and damage in new code.
- Other stats are still 32-bit and wrap as in 1.14d. Experience and charges depend on that.
- A structure field that holds life or damage has the type `D2LifeField`. With `D2_ORIGINAL_LAYOUT`
  it has 1.14d's width. Only `redivivus_recorder.dll` is built that way, because it reads the memory
  of the original `Game.exe`. After changing such a structure, run
  `Redivivus/tools/replay-gen/replay-gen.ts` twice, once plain and once with `--original`.
