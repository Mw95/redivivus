# NPCs in mods

An NPC is a `monstats.txt` row with `interact` set. 1.14d has room for 64 of them and halts when a
game is created with more; its own table uses 47. Here a game makes a record for every such row, so
the limit is the number of rows `monstats.txt` can have.

- Tables with 64 NPCs or fewer behave as in 1.14d.
- Every game holds a record and an inventory for each NPC, whether or not the NPC is placed.
- Packets and saves do not change. An original 1.14d server or single player game still halts on
  more than 64.

## What an added NPC does

Two tables of our own say what an added NPC offers: `npcmenu.txt` (its menu and services) and
`npcstock.txt` (its items). Put them in `data\global\excel` with the others; like those they are read
as `.bin`, and compiled from `.txt` with `-txt`. Both are optional. The columns can stand in any order.

### npcmenu.txt

One row for each NPC. The original game's NPCs keep their own menus: rows that name them are ignored,
and so is a second row for the same NPC.

|Column|What it holds|
|-|-|
|`npc`|The NPC's `Id` in `monstats.txt`|
|`store like`|`Id` of an original vendor. The NPC sells what that vendor's columns in the item tables say, at that vendor's prices. Empty: only its `npcstock.txt` rows, at Akara's prices|
|`act`|1 to 5. Caps the level of its items in Normal, as for the original vendors|
|`trade`, `gamble`|1 to offer it|
|`repair`|1 for a trade screen with repair. Needs `trade`|
|`heal`|1 to heal the player on talking, as Akara does|
|`gossip1` to `gossip6`|String keys. One is picked at random for each talk. Without any the NPC has no "talk" line|

The text of a gossip string starts with a line that holds its scroll rate, as the game's own do.

An NPC with its own row in `npc.txt` uses those prices instead.

### npcstock.txt

One row for each item an NPC of `npcmenu.txt` sells besides those of its `store like` vendor.

|Column|What it holds|
|-|-|
|`npc`|As in `npcmenu.txt`|
|`code`|The item's code|
|`min`, `max`|How many plain ones the store holds|
|`magicmin`, `magicmax`, `magiclvl`|How many magic ones, and from which store level|
|`permanent`|1 for an item that is always in stock and never runs out, such as a potion. The counts are then unused|

These are the vendor columns of the item tables, and the store fills as the original ones do. The store
level is the player's level plus 5, capped by act in Normal (12, 20, 28, 36, 45): an item above it is
left out, and from 25 up a store holds magic items only.

### Example

A smith who sells what Charsi does and wands, and a potion seller:

```
npc	store like	act	trade	gamble	repair	heal	gossip1
mysmith	charsi	1	1	0	1	0	MySmithGossip1
mypotions		2	1	0	0	1	
```

```
npc	code	min	max	magicmin	magicmax	magiclvl	permanent
mysmith	wnd	1	2	0	1	5	0
mypotions	hp1	0	0	0	0	0	1
```

Servers and clients need the same tables. An original 1.14d client or server does not read them.

## Still in the code

By `monstats.txt` row number, so an added NPC cannot have them from the tables:

|What|Where|For an added NPC|
|-|-|-|
|Menu and speech without a `npcmenu.txt` row|`D2NpcMenuOptions` and `D2NPCSpeech` in `Source/D2Client/UI/npcmenu.cpp`|Akara's, with no store behind it|
|Mercenaries for hire (4 NPCs)|`SendMercForHireList` in `Source/D2Game/Unit/SUNITNPC.cpp`|none|
|Travel, identify, imbue, socket and personalize|`npcmenu.cpp` and `UseMenu` in `SUNITNPC.cpp`|none|
|Quest dialogue|`Source/D2Game/Quests`|none|
|Greeting sounds|`sGetNpcGreetingSounds` in `Source/D2Client/Game/Sound.cpp`|none|
|The "spoken to" bit in the save (34 NPCs, 64 bits)|`gaNPCSpokenBitIndexMap` in `Source/D2Game/Player/PlayerIntro.cpp`|shares bit 0|
