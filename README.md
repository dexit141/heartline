# Heartline (ViceHook)

Take charge of your karma and relationship status. Check your standing, push it up or down, freeze it, or change the rules for how karma works, all from a small overlay menu with two tabs: **KARMA** and **RELATIONSHIP**.

Requires ViceHook.

---

## Quick start

1. Make sure ViceHook is installed.
2. Drop `heartline.asi` into `<your-build>\mods` folder, beside `ViceHook.dll`.
3. Launch, load your save, press **F7**. On a pad: hold **RB** and press **D-pad down**.
4. Switch between the two tabs with **Tab** (or **Q** / **E**). On a pad: **LB** / **RB**.

Close ViceMenu first if it is open. Both menus listen to the same navigation keys.

Coming from Karma Control? Delete the old `karma_control.asi` before using this one, because two copies would fight over the same game code. The first run copies your old `karma.ini` to `heartline.ini`, so your settings carry over.

## What it does

### KARMA tab

| Menu row | Purpose |
|---|---|
| Header | Your character, tier and exact score, with a thin colour bar showing where you sit between tier borders |
| Karma | Left lowers and Right raises your score by one step |
| Step | How much each press moves you: 1, 5, 10 or 25 |
| Jump to | Left / Right choose a target (a tier, the best or worst score, or the score you started with), Enter goes there |
| Mode | Decides how the game's karma events are counted (see below) |
| Lock | Holds your score where it is until you switch it off |
| Irredeemable | Steps the hidden warning counter: none, 1st warning, 2nd warning, IRREDEEMABLE |

### RELATIONSHIP tab

| Menu row | Purpose |
|---|---|
| Header | Jason and Lucia's relationship level and exact value (0 to 100), with a thin colour bar showing the four levels and the range the story allows right now |
| Relationship | Left lowers and Right raises the value by one step |
| Step | How much each press moves it: 1, 5, 10 or 25 (shared with the Karma tab) |
| Jump to | Left / Right choose a target (a level, the lowest or highest value, or the value you started with), Enter goes there |
| Lock | Keeps the relationship at the value you last set until you switch it off |

### Modes

| Mode | Result |
|---|---|
| Normal | The game behaves as usual |
| Halted | No karma event changes anything |
| Psycho | Bad acts add karma instead of removing it |
| Inverted | Bad acts add karma, good acts remove it |

A fresh install starts in Normal, so nothing changes until you pick something.

### Tiers

The scale goes from -100 to +10 and every playable character keeps a separate score.

| Score | Tier |
|---|---|
| above -11 | Professional |
| -41 to -11 | Hardened |
| -71 to -41 | Ruthless |
| -100 to -71 | Psychopathic |

Hitting the bottom and continuing to commit crimes moves the hidden warning counter along. Once it reaches IRREDEEMABLE the game stops changing karma altogether, so the Karma row will appear to do nothing until you set the counter back to none.

### Relationship levels

The relationship is one value from 0 to 100, shared by Jason and Lucia. The game groups it into four levels. Normally the story only lets it move inside a range that depends on where you are in the game, and this tab can set any value from 0 to 100.

| Value | Level |
|---|---|
| 0 to 20 | Running on Empty (1/4) |
| 21 to 60 | Partners in Crime (2/4) |
| 61 to 85 | Crazy in Love (3/4) |
| 86 to 100 | Hot Together (4/4) |

The relationship tab only works on game build 1.0.2.1. On any other build it says so and changes nothing.

## Controls

| | Keyboard | Pad |
|---|---|---|
| Open / close | F7 | RB + D-pad down |
| Switch tab | Tab, Q / E, Numpad 7 / 9 | LB / RB |
| Move selection | Up / Down, Numpad 8 / 2 | D-pad up / down |
| Press a row | Enter, Numpad 5 | A |
| Change a value | Left / Right, Numpad 4 / 6 | D-pad left / right |
| Close | Backspace, Numpad 0 | B |

The open key can be changed in `heartline.ini` (`toggle_key`, a decimal virtual-key code; 118 is F7).

## Configuration

`heartline.ini` is created next to `ViceHook.dll` the first time the plugin runs. It is re-read whenever you save it. Sections:

- `[karma]` holds the two multipliers the Mode row writes. 0 means no change, 1 is vanilla, -1 reverses the direction.
- `[events]` lets you override one karma event by its id. Ids are listed in `heartline.log`. For example, `483D975D=0` makes that event do nothing.
- `[menu]` stores the open key, step size and the two lock switches (`lock` for karma, `rel_lock` for the relationship).
- `[lock]` stores the values the locks keep.
- `[debug]` with `debug=1` writes the game's full karma event table to the log each time a save loads.

## Showcase (1.1.0)
| Karma | Relationship |
|:------------:|:------------:|
| ![Karma](https://github.com/user-attachments/assets/3ae8351c-ce1f-4a3d-8c87-41cac9ef0346) | ![Relationship](https://github.com/user-attachments/assets/03145ef1-1e84-49f9-ba00-fea81edd3f88) |

## Troubleshooting

All messages go to `heartline.log` (next to `ViceHook.dll`). `ViceHook.log` shows whether the plugin loaded.

- **Nothing opens on F7:** check `ViceHook.log` for the plugin loading, and make sure the console or ViceMenu is not capturing input.
- **"Game code not found in this build" (Karma tab):** the plugin compares exact game code before enabling itself. On a different build it stays off by design.
- **"Not available on this game build" (Relationship tab):** that tab needs game build 1.0.2.1.
- **"load into the game":** no character or relationship data yet. Load a save and try again.
- **The Karma row does nothing:** your Irredeemable row probably reads IRREDEEMABLE. Cycle it back to none.
- **The relationship didn't change:** `heartline.log` shows what the game read back after the change (the `relationship:` lines). Include it, with `ViceHook.log`, if you report a problem.

## Good to know

- Back up your save before experimenting. Irredeemable is meant to be permanent and the plugin can undo it, but story content that reacts to it has not been tested. The same goes for setting the relationship outside the range the story allows.
- Partner reactions to crimes are not affected by the karma tab.
- The game names karma events by id only, which is why per-event overrides use ids.
- The plugin changes one small game function in memory for karma, and for the relationship it briefly widens the range the game allows, sets the value and puts the range back. It only does this after matching exact game bytes and checking the data looks right. Nothing on disk is touched, and the original bytes are restored when the plugin unloads (hot reload is supported).

## Uninstall

Delete `heartline.asi`, `heartline.ini` and `heartline.log`.

## Building from source

Source is `heartline.cpp`. With Visual Studio 2022 (x64) and the ViceHook SDK available, run `build.cmd` from the same folder. It finds the SDK on its own, and you can edit the `vcvars64.bat` line if your Visual Studio is not the Community edition.

## Credits and license

- ViceHook: **0x000NULL**.
- Written with Claude (Anthropic).

Released under the MIT license, the same as the original. Keep the license and copyright notice in any copies; include the original `LICENSE` file with your download.
