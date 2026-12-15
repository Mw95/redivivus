# Gamepads

The macOS, Linux, iOS/iPadOS and Android builds play with a gamepad. Any pad SDL3 knows works:
Xbox, PlayStation, Switch Pro, MFi and many more, over USB or Bluetooth. Plug it in or pair it,
even while the game runs. Several pads act as one. The Windows build has no gamepad support.

The pad drives the same mouse and keys as a desktop player uses. The game sees a cursor that
moves and clicks, so it behaves exactly as with a mouse.

## Controls

| Pad (Xbox names) | Does |
|-|-|
| Left stick | In a game: walk in that direction. In the menus, or under the game menu or skill list: move the cursor |
| Right stick | Move the cursor (the further you push, the faster) |
| A | Left click: walk to, attack, pick up, talk, click buttons. Hold it to keep attacking |
| X | Right click: cast the right skill, use or equip an item |
| RT | Right click, held while pulled |
| B | Esc: close a panel, or open the game menu |
| Y | Inventory (I) |
| LB | The right-skill list (S); pick with the cursor and A |
| RB | Show the item labels (Alt), while held |
| LT | Stand still (Shift), while pulled: attack without moving |
| D-pad up, right, down, left | Belt 1, 2, 3, 4 |
| Back | Map (Tab) |
| Start | Esc |
| L3, R3 (press the sticks) | Character (C), skill tree (T) |
| Misc (Share, Capture) | Swap weapons (W) |

On a PlayStation pad, Cross is A, Circle is B, Square is X and Triangle is Y. On a Switch pad
the buttons go by position, so the bottom button is A.

Walking holds the left button at a point beside your character, as a held mouse button walks toward the
cursor. Let go of the stick and the cursor goes back where it was, so you can aim with the right
stick while you walk. Using the pad hides the touch buttons; the next touch brings them back.

## Settings

The `[Gamepad]` section of `Win32Posix.ini` holds the mapping. It is written with the defaults
the first time a pad connects:
- macOS: `~/Library/Application Support/Diablo II/`;
- Linux: `$XDG_DATA_HOME/Diablo II/` (`~/.local/share/Diablo II/`);
- iOS and iPadOS: the app's folder, in the Files app;
- Android: the game's folder (see [building-android.md](building-android.md#settings)).

`D2_INSTALL_DIR` moves it anywhere, on every platform.

Each button's name (`A`, `B`, `X`, `Y`, `LB`, `RB`, `LT`, `RT`, `Back`, `Start`, `Guide`,
`LeftStick`, `RightStick`, `Up`, `Right`, `Down`, `Left`, `Misc`) takes one of:
- `LeftClick` or `RightClick`;
- a key, by its SDL name: `Escape`, `Tab`, `Return`, `Space`, `Left Shift`, `Left Alt`,
  `F1`…`F12`, `A`…`Z`, `0`…`9`. `Esc`, `Shift`, `Alt`, `Ctrl` and `Enter` work too;
- `None`.

For example, the F1 to F4 skill hotkeys on the d-pad instead of the belt:

```
[Gamepad]
Up=F1
Right=F2
Down=F3
Left=F4
```

Also in the section:
- `CursorSpeed=100`: the cursor's speed in percent, 10 to 500;
- `Deadzone=20`: how far a stick must move before it counts, in percent of its travel;
- `Enabled=0`: turns gamepads off.

`D2_POSIX_GAMEPAD=0` in the environment also turns them off, for one run.

## Tests

`d2_user_test --gamepad` (CTest: `d2_user_test_gamepad`) drives an SDL virtual gamepad
on SDL's dummy video driver. It covers the buttons, triggers, cursor speed and dead zone,
walking, unplugging, and the settings file.
