# Acts in mods

A mod can add acts after Act V, up to ten in all (`D2_MAX_ACTS` in
[D2MaxActs.h](../Source/D2Headers/D2MaxActs.h)). Everything about them comes from data tables. Without
the table below the game has its five acts and nothing changes.

An added act has a town, levels, monsters, chest drops, waypoints, day and night, and a way in. It has
no quests: those are code in this game, act by act.

## What an act needs

1. **Levels.** Rows at the end of `levels.txt`, with `Act` set to `5` for Act VI, `6` for Act VII and so
   on: this column counts from 0. One of them is the town. See [level-limits.md](level-limits.md).
2. **Maps.** Rows in `lvlprest.txt` (`LevelId` is the new level) or `lvlmaze.txt`, and the DS1 files. The
   act number inside a DS1 file decides how its objects and monsters are read.
3. **Tiles.** Rows in `lvltypes.txt` for new tile sets, or the number of an original one. The `Act`
   column here counts from 1.
4. **A row in `addedact.txt`.** The table is new and described below.
5. Optional: `monpreset.txt` rows with `Act` `6` for monsters and NPCs placed in the DS1 files; treasure
   classes `Act 6 Chest A`, `B` and `C`, with ` (N)` and ` (H)` after the number (`Act 6 (N) Chest A`); a
   palette in `data\global\palette\act6`. Without them the act uses those of its `Like` act.

## addedact.txt

`data\global\excel\addedact.txt`, or its compiled `addedact.bin`. The first row is Act VI, the second Act
VII.

|Column|Meaning|If empty|
|---|---|---|
|`Act`|A name for whoever reads the table||
|`Town`|Level id of the town. It must be a new level (137 or later) whose `Act` is this act|the table ends here|
|`Like`|1 to 5: the original act whose built-in rules this one follows, such as how outdoor levels are laid out, the length of the day, rain or snow|5|
|`StartLevel`|Character level of a character that starts in this act, as with `-act`|32|
|`ItemLevel`|Highest item level the vendors sell in Normal|45|
|`ChestLevelMin`, `ChestLevelMax`|Level ids of the act's easiest and hardest level. The monster level of a chest's own level, compared with these two, picks treasure class A, B or C. Set both or neither|the `Like` act's|
|`PortalLevel`|Level id where the red portal to this town opens|no portal|
|`PortalQuest`|Quest that a player must have done to open and use that portal; `40` is Eve of Destruction (Baal)|always open|

```
Act	Town	Like	StartLevel	ItemLevel	ChestLevelMin	ChestLevelMax	PortalLevel	PortalQuest
The Isles	137	3	60	70	138	140	109	40
```

A row whose `Town` does not fit ends the table, and the rows after it are not read either.

## Getting there

- The portal opens beside the first player who stands in `PortalLevel` and has done `PortalQuest`, once
  per game. Going through it also gives the player the town's waypoint, if the town has one.
- The waypoint panel shows a button with the act's numeral, `VI` to `X`, at the bottom left. It appears
  for a player who is in that act or has a waypoint there.
- A character that leaves the game in an added act comes back to its town.

## Outdoor levels

The five acts place their own outdoor levels in code. A new one, in any act, is placed by its row:

- `SizeX` and `SizeY` (and the `(N)` and `(H)` columns) must be real sizes in tiles, multiples of 8. Rows
  copied from an original outdoor level often have `-1`, which does not work.
- `OffsetX` and `OffsetY` are the level's position, counted from the level in `Depend`, or from the
  map's corner if `Depend` is 0.
- To walk from one level to the next, put them edge to edge and name each in the other's `Vis` with
  `Warp` `-1`. A `Vis` with `Warp` `-1` to a level that does not touch it stops the game.
- An outdoor level that is `Like` 5 has cliffs along its north and west edges. If a neighbour lies there,
  the rest of that cliff is missing.

## Limits that stay

- 112 waypoints in all, and nine per act.
- No quests and no page in the quest log for an added act.
- NPCs need their own code or tables for dialogue and stores.
- The replay recorder does not cover games with added acts.

## Multiplayer and saves

Both ends must be Redivivus with the same tables. The packets and the save file keep 1.14d's format: the
act was already a number there. A character saved in an added act that is loaded without the table, or in
the original game, starts in Act I.
