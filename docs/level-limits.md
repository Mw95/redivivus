# Levels and level types in mods

How many areas (`levels.txt`) and tile sets (`lvltypes.txt`) a mod can have. The constants are in
[D2MaxLevels.h](../Source/D2Headers/D2MaxLevels.h).

| | 1.14d | Redivivus |
|---|---|---|
|Rows of `levels.txt`|1023, but ids past 255 break on the wire, in portals and in the automap files|1024; a build with `D2_MAX_LEVELS` set takes up to 4096|
|Act of a level past id 136|always Act V|the row's `Act` column (0 to 4, or higher for an [added act](adding-acts.md))|
|Rows of `lvltypes.txt` whose tiles load|36|every row|
|Level types with an automap|36|1024 (`D2_MAX_LEVEL_TYPES`)|
|Automap layers saved to disk (`Layer`)|100|as many as there are levels|

## Adding a level

- Add the row at the end of `levels.txt`. `Id` is the row's number.
- Set `Act`. Levels 0 to 136 belong to an act by their id, as in 1.14d.
- An outdoor level (`DrlgType` 3) also needs its size and position in the row:
  [adding-acts.md](adding-acts.md#outdoor-levels).
- Automap layers from 100 on are saved beside the character in further files, `<name>.ma0_1` and so
  on. The first hundred stay in 1.14d's `.ma0` to `.ma3`.

## Adding a level type

- Add the row at the end of `lvltypes.txt`, with its `Act`; a level names it by row number.
- For its automap, add rows to `automap.txt` with that number as the `LevelName` (`36` for the first
  new type). The original types keep their names (`1 Town` and so on). Keep the rows of one type
  together.

## Limits that stay

- 112 waypoints in all, because the save file has that many bits, and nine per act, the rows of the
  waypoint panel.
- Eight exits (`Vis0` to `Vis7`, `Warp0` to `Warp7`) and 25 entries in each monster list per level.
- 32 levels with `Portal` set.
- 32 tile files per level type: `Dt1Mask` has that many bits.

## Multiplayer

Up to level id 255 every packet is 1.14d's, byte for byte. A higher id goes into bits of the room
packets (0x07, 0x08) and the portal packet (0x60) that are always zero in 1.14d, so both ends must be
Redivivus to use such a level.

## More than 1024 levels

At 1024 the game's structures have 1.14d's memory layout, which the replay recorder reads from the
original game. To go higher, build with `-DCMAKE_CXX_FLAGS=-DD2_MAX_LEVELS=4096`, add
the line `define D2_MAX_LEVELS=4096` before the includes in `Redivivus/Replay/schema/game.schema` and
run `Redivivus/tools/replay-gen/replay-gen.ts`.
