# Limits for mods

What a mod can add to the data tables, and where a hard-coded 1.14d limit still stands.

## Objects

|What|1.14d|Here|
|-|-|-|
|`objects.txt` rows|573; a higher class halts the game|as many as the file has, up to 65,535 (the class id is 16 bits in the new-object packet)|
|Objects placed by a map (DS1)|rows 0 to 572|every row except 573 to 582|
|The class a guaranteed health shrine turns into (`Parm1`)|rows 1 to 572|every row but 0|

- Add a row with the same number to `objtype.txt` for each row added to `objects.txt`: the token
  that names the object's graphics is read from there by row number.
- **Rows 573 to 582 cannot be placed from a map.** 1.14d's maps use those numbers for "no object"
  (573) and for the random shrine, chest and tomb portal makers (574 to 582). They work from
  `objgroup.txt`. The simplest course is to leave those ten rows as fillers and start at 583.
- A DS1 file (version 6 or later) names row `n` as object id `n + 150`.
- Objects past row 572 make no sounds: 1.14d's object sounds are a table in the code
  (`gaUnitSoundTableByClassIdExtra`), not a column of `objects.txt`.
- An original 1.14d client halts on an object past row 572, so a server with added rows needs
  clients built from this tree and the same tables.

Still as in 1.14d:

- `levels.txt` `ObjGrp0` to `ObjGrp7` are one byte each: object groups 1 to 255 of `objgroup.txt`.
- `InitFn` (0 to 79), `OperateFn` (0 to 100), `PopulateFn` (0 to 9) and `ClientFn` (0 to 18) pick a
  function in the code. A new behaviour needs a new function and a longer table.
