# Adding a player class

A mod can add player classes after the Assassin. The first added class is number 7, the next 8, up
to 31. The example here is the Warlock, with the graphics token `WK`.

Most of a class is in the tables that 1.14d has: a row more in `charstats.txt`, `plrtype.txt` and
`playerclass.txt`, its skills in `skills.txt`. The original game cannot use such a row, because the
code counts seven classes and decides many things class by class. Redivivus takes the rows, and one
more table, `addedclass.txt`, says what the code decides for the original classes: names, screens,
sounds and which original class the new one behaves like. Without added rows nothing changes: the
rules, the packets and the save format are 1.14d's.

Added classes are expansion classes. They work in single player, open and TCP/IP games when everyone
has the same data. Realm servers of the original game do not know them.

## Steps

Start the game with `-direct -txt` while you edit tables, so that it reads the `.txt` files from
`DATA\GLOBAL\EXCEL` and compiles them. Without `-txt` it needs the compiled `.bin` files.

1. **Rows.** Add one row to each of these four tables. They must be in the same order in all of
   them, after the Assassin.

   |Table|What to add|
   |-|-|
   |`charstats.txt`|A copy of the closest class's row. Set `class`, the attributes, `StartSkill`, the start items, and the string keys `StrAllSkills`, `StrSkillTab1` to `3` and `StrClassOnly`|
   |`plrtype.txt`|`Warlock`, `WK`: the name and the token of the graphics|
   |`playerclass.txt`|`Warlock`, `war`: the code that `skills.txt` and `itemtypes.txt` use for the class. Codes have three characters and must not be in use|
   |`addedclass.txt`|New file, see [below](#addedclasstxt)|

2. **Skills.** Add the skills at the end of `skills.txt`, one after another, with the class's code in
   `charclass`, and a row each in `skilldesc.txt`. `SkillPage`, `SkillRow` and `SkillColumn` are the
   place on the tree and must fit the arrows in its picture; `IconCel` is the frame in the icon file.
   Give the class 30 skills, 10 for each page: random staff skills count on 30 in a row.
   `srvstfunc`, `srvdofunc`, `cltstfunc` and `cltdofunc` choose from the functions in the code. A
   skill that does something none of them does needs a new function in C++.

3. **Character graphics.** Put the files under `data\global\chars\WK`. For each mode and weapon
   class the class uses there is a COF in `COF` and a DCC for every layer that COF names. Then add
   the COF timings to `AnimData.D2`:

   ```sh
   python3 Redivivus/tools/merge_animdata.py AnimData.D2 WK.txt out/AnimData.D2
   ```

   and put the result in `data\global`. The game does not read the `.txt`. Without its rows attacks
   and casts have no action frame, so they do nothing.

   A class like the Barbarian or the Assassin also needs the modes and weapon classes that only those
   have: two weapons (`1js`, `1jt`, `1ss`, `1st`) or claws (`ht1`, `ht2`), and `S3` and `S4`.

4. **Screens.** The create-character portrait, skill icons, skill tree and party icon, all `.dc6`
   under `data\global\ui`. `addedclass.txt` names them.

   |Picture|Content|
   |-|-|
   |Portrait|`nu1` standing, `nu2` with the mouse over it, `fw` stepping forward, `nu3` selected, `bw` stepping back; `fws`, `nu3s` and `bws` are glows drawn over the last three and optional|
   |Skill icons|48x48 frames, two for each skill: normal and pressed|
   |Skill tree|16 frames: the empty panel in four parts, then four parts for each page|
   |Party icon|One 46x41 frame|

5. **Texts.** Add the string keys that the tables name to a `.tbl`, usually `patchstring.tbl`. A key
   of `addedclass.txt` that has no string shows as the key itself.

6. **Items.** The code in `Class` of `itemtypes.txt` makes an item type the class's own, the one in
   `StaffMods` gives it random skills of the class. For "+1 to Warlock skills" add a row to
   `properties.txt` with `func1` 21, `val1` 7 (the class number) and `stat1` `item_addclassskills`.
   For the skill pages use the property `skilltab` with parameter class * 3 + page: 21, 22 and 23.

7. **Try it.** Create the character, equip each kind of weapon, use each skill, save, leave and load.

## addedclass.txt

One row per added class, tab-separated. The first row is class 7. Paths have no extension, except
those of sounds.

|Column|Content|Blank|
|-|-|-|
|`Class`|A name for you, not used by the game||
|`Token`|The token in `plrtype.txt`, for the character screen|required|
|`Like`|The original class whose rules in the code it follows: `ama`, `sor`, `nec`, `pal`, `bar`, `dru` or `ass`|`nec`|
|`X`, `Y`|Place of the portrait on the 800x600 create-character screen. The Amazon is at 100, 337 and the Druid at 720, 370|0|
|`Close1` to `Close3`|Column of the close button on each skill page: 1 left, 2 middle, 3 right|3|
|`StrName`, `StrDesc`|String keys of the class name and of the text on the create-character screen||
|`StrTab1` to `StrTab3`|String keys of the tab captions. Page 1 is the bottom tab. The text can have several lines|no caption|
|`FrontEnd`|The portrait files below `data\global\ui\FrontEnd`, without the state: `warlock\wk` for `warlock\wknu1.dc6` and so on|the portrait of `Like`|
|`SkillIcon`, `SkillTree`, `PartyIcon`|The other pictures, below `data\global\ui`|those of `Like`|
|`SelectSound`, `DeselectSound`|Sounds of the portrait, below `data\global\sfx`, as 22,050 Hz `.wav`|those of `Like`|

The Warlock's row:

```
Class	Token	Like	X	Y	Close1	Close2	Close3	StrName	StrDesc	StrTab1	StrTab2	StrTab3	FrontEnd	SkillIcon	SkillTree	PartyIcon	SelectSound	DeselectSound
Warlock	WK	nec	165	340	2	1	2	Warlock	WarlockDesc	WarlockTab1	WarlockTab2	WarlockTab3	warlock\wk	Spells\WaSkillicon	Spells\skltree_w_back	Hireables\WarlockIcon		
```

### What `Like` decides

The Necromancer has the fewest rules of its own, so it is the default. `Like` decides:

- the voice, the sounds of steps and hits, and the texts shown with them
- the inventory picture and its slots (`inventory.txt`)
- whether the class can hold two weapons (Barbarian, Assassin) or a two-handed sword in one hand (Barbarian), and claws in both (Assassin)
- life and mana from potions, attack frames for each weapon class, and the reach of Telekinesis
- small things: the Assassin opens locks without keys, titles (Matriarch or Patriarch), Anya's reward, which player some monsters prefer

The skills, attributes and items of the class do not come from `Like`.

## Limits

|What|Limit|
|-|-|
|Classes|32 with the original seven|
|Skill pages|3 for each class|
|`experience.txt`|Seven columns. An added class uses the Amazon's, which is the same as the others in the original|
|"+ to class skills" on items|`item_addclassskills` in `itemstatcost.txt` has 3 bits for the class, enough for 7. For class 8 and up raise `Send Param Bits` and `Save Param Bits` to 5, which old saves with such items do not survive|
|"+ to skill page" on items|`item_addskill_tab` has 6 `Send Param Bits`, enough for class 7. Raise it to 8 for more|
|Player ears|An ear holds 3 bits for the class, so classes from 8 show a wrong one|
|Town speech|The original lines for one class are not used; added classes hear the common ones|

An added class must stay at its number once characters exist, because a save holds the number. A save
whose class is not in `charstats.txt` does not load.

## The Warlock

What the Warlock graphics pack that this was written for has, and what it needs besides, as an example:

- Complete: all layers of its 94 COFs, the portrait, skill icons, tree and party icon.
- `WK.txt` has to be merged into `AnimData.D2` (step 3). It replaces one row, `WKNUHTH`, which the
  original has for an Act 3 health shrine with the same token. The shrine takes its frame counts from
  `objects.txt`.
- The COFs cover one-handed and two-handed weapons, bows and crossbows, but not two weapons or claws,
  so `Like` cannot be `bar` or `ass`.
- The grimoires are shields: an item type equivalent to `shld`, rows in `armor.txt` with `component` 7
  and `alternategfx` `wa1` to `wa5`. The files in `S3` with the same codes are in no COF and do nothing.
- There is no class layer art for katars, orbs, Amazon weapons, pelts, Barbarian helms, Necromancer
  heads or Paladin shields. None of them can be held by another class in the original tables.
- For the demons there are only pet icons, no monster graphics, so they need those of other monsters.
- It has pictures only: no tables, texts, sounds or skill functions. That leaves rows in
  `charstats`, `plrtype`, `playerclass`, `addedclass`, `skills`, `skilldesc`, `missiles`, `overlay`,
  `states`, `itemtypes`, `armor`, `uniqueitems`, `properties` and, for the demons, `monstats`,
  `monstats2` and `pettype` to write.
