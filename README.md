# Karma Control (ViceHook)

Take charge of your karma in GTA VI story mode. Check your standing, push it up or down, freeze it, or change the rules for how it moves, all from a small overlay menu.

---

## Quick start

1. Make sure ViceHook is installed.
2. Drop `karma_control.asi` into `<your-build>\mods` folder, beside `ViceHook.dll`.
3. Launch, load your save, press **F7**. On a pad: hold **RB** and press **D-pad down**.

Close ViceMenu first if it is open. Both menus listen to the same navigation keys.

## What it does

| Menu row | Purpose |
|---|---|
| Status and meter | Your tier, your exact score, and a colour bar showing where you sit between tier borders |
| Mode | Decides how the game's karma events are counted (see below) |
| Step size | How much each Raise / Lower press moves you: 1, 5, 10 or 25 |
| Raise / Lower | Move the score by one step |
| Jump to / Go to | Choose a target (a tier, the best or worst score, or the score you started with) and go there |
| Lock | Holds your score where it is until you switch it off |
| Irredeemable | Steps the hidden warning counter: none, 1st warning, 2nd warning, IRREDEEMABLE |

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

Hitting the bottom and continuing to commit crimes moves the hidden warning counter along. Once it reaches IRREDEEMABLE the game stops changing karma altogether, so Raise and Lower will appear to do nothing until you set the counter back to none.

## Controls

| | Keyboard | Pad |
|---|---|---|
| Open / close | F7 | RB + D-pad down |
| Move selection | Up / Down, Numpad 8 / 2 | D-pad up / down |
| Press a row | Enter, Numpad 5 | A |
| Change a value | Left / Right, Numpad 4 / 6 | D-pad left / right |
| Close | Backspace, Numpad 0 | B |

The open key can be changed in `karma.ini` (`toggle_key`, a decimal virtual-key code; 118 is F7).

## Configuration

`karma.ini` is created next to `ViceHook.dll` the first time the plugin runs. It is re-read whenever you save it. Sections:

- `[karma]` holds the two multipliers the Mode row writes. 0 means no change, 1 is vanilla, -1 reverses the direction.
- `[events]` lets you override one karma event by its id. Ids are listed in `karma_control.log`. For example, `483D975D=0` makes that event do nothing.
- `[menu]` stores the open key, step size and lock switch.
- `[debug]` with `debug=1` writes the game's full karma event table to the log each time a save loads.

## Showcase (1.0.1)

<img width="1919" height="1079" alt="showcase" src="https://github.com/user-attachments/assets/f6733b67-9b6c-4e57-a234-89cabd074497" />

## Troubleshooting

All messages go to `karma_control.log` (next to `ViceHook.dll`). `ViceHook.log` shows whether the plugin loaded.

- **Nothing opens on F7:** check `ViceHook.log` for the plugin loading, and make sure the console or ViceMenu is not capturing input.
- **"Karma code not found in this game build":** the plugin compares exact game code before enabling itself. On a different build it stays off by design.
- **"Karma: load into the game":** no character is active yet. Load a save and try again.
- **Raise and Lower do nothing:** your Irredeemable row probably reads IRREDEEMABLE. Cycle it back to none.

## Good to know

- Back up your save before experimenting. Irredeemable is meant to be permanent and the plugin can undo it, but story content that reacts to it has not been tested.
- Partner reactions to crimes are not affected by this plugin.
- The game names karma events by id only, which is why per-event overrides use ids.
- The plugin changes one small game function in memory, and only after matching its exact bytes. Nothing on disk is touched, and the original bytes are restored when the plugin unloads (hot reload is supported).

## Uninstall

Delete `karma_control.asi`, `karma.ini` and `karma_control.log`.

## Building from source

Source is `karma_control.cpp`. With Visual Studio 2022 (x64) and the ViceHook SDK available, run `build.cmd` from the same folder. It finds the SDK on its own, and you can edit the `vcvars64.bat` line if your Visual Studio is not the Community edition.

## Credits and license

- ViceHook: **0x000NULL**.
- Written with Claude (Anthropic).

Released under the MIT license, the same as the original. Keep the license and copyright notice in any copies; include the original `LICENSE` file with your download.
