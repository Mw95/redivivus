# NPCs in mods

An NPC is a `monstats.txt` row with `interact` set. 1.14d has room for 64 of them and halts when a
game is created with more; its own table uses 47. Here a game makes a record for every such row, so
the limit is the number of rows `monstats.txt` can have.

- Tables with 64 NPCs or fewer behave as in 1.14d.
- Every game holds a record and an inventory for each NPC, whether or not the NPC is placed.
- Packets and saves do not change. An original 1.14d server or single player game still halts on
  more than 64.

## What an added NPC does

It can be placed, clicked and talked to, but its behaviour is not in the data tables. Still fixed in
the code, by `monstats.txt` row number:

|What|Where|For an added NPC|
|-|-|-|
|Menu (talk, trade, gamble, hire, travel)|`D2NpcMenuOptions` in `Source/D2Client/UI/npcmenu.cpp`|Akara's menu|
|Speech and gossip|`D2NPCSpeech`, same file|Akara's|
|Act, and whether it has a store|`gaNpcControlInitTable` in `Source/D2Game/Unit/sunitproxy.cpp`|Act I, no store|
|Which store: 17, one per set of vendor columns in the item tables|`AllocNpcControl` and `InitAllNpcItemTables`, same file|none|
|Trade and gamble requests|`UseMenu` in `Source/D2Game/Unit/SUNITNPC.cpp`|ignored|
|Mercenaries for hire (4 NPCs)|`SendMercForHireList`, same file|none|
|The "spoken to" bit in the save (34 NPCs, 64 bits)|`gaNPCSpokenBitIndexMap` in `Source/D2Game/Player/PlayerIntro.cpp`|shares bit 0|

A new vendor needs an entry in each of the first five, and a row in `npc.txt` for its prices.
