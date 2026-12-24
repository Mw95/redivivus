# Save size limit

One character's `.d2s` file can have up to 24 KB (24,576 bytes), items included. In 1.14d the limit is
8 KB (8,192 bytes).

The limit is `CHARACTER_SAVE_SIZE` in `Source/D2Headers/D2OriginalLimits.h`. The server library names
the same number `RD_CHARACTER_SAVE_MAX`, and the build fails if the two differ.

## What a mod can rely on

- Everything in the save counts: the header, quests, stats and skills (under 1 KB together), then the
  items of the player, one corpse, the mercenary and the iron golem. During a player trade, a copy of
  the player's items has the same limit.
- The file format is unchanged. A save of up to 8 KB still works in the original game.
- **The game stops with an internal error when a character no longer fits**, as 1.14d does at 8 KB.
  Give players less storage than could fill 24 KB. A socketed item counts as an item of its own.

## Larger saves and other programs

- The original game cannot read a save of more than 8 KB, and an original host stops when a player
  joins with one. In open and TCP/IP games, everyone who hosts needs a build with this limit.
- A realm that uses the server library must accept up to `RD_CHARACTER_SAVE_MAX` bytes in
  `save_character`. Rebuild it with the current `server.h`.
- Joining an open or TCP/IP game sends the save to the host while the loading screen runs, two seconds
  a step. A save of more than 8 KB takes no longer than an 8 KB one did, about a minute.
- `Source/D2Server`, the reconstructed 1.00 server host, still sends saves to its character server in
  packets of at most 8 KB. Nothing links it.
