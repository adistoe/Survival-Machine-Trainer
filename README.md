# Survival Machine Trainer

An unofficial trainer for the game **Survival Machine**. It opens its own window next to the game and changes inventories, items and more while the game is running. No files in the game folder are changed. The window is available in English and German.

This is a fan project without any connection to the developer or publisher of the game. Use it at your own risk and back up your save first.

![The trainer window with the sidebar, the inventories and two more pages](docs/screenshot.png)

## Features

| Inventories and storage | |
| --- | --- |
| Inventory list | Shows all inventories and storages currently loaded in the game, with a search field |
| Marked entries | Player inventories, personal chests and the storage are marked with ★ and listed at the top |
| Set amount | Changes the amount of an item, `0` deletes it |
| Delete | Removes an item from the inventory |
| Add | Adds any item of the game, searchable by name or ID |
| Find | Shows which inventories contain an item |
| Search fields | Filter the inventories by name, the items together with the inventories that contain them, and all item types, the cross or Esc clears them |

| Repair | |
| --- | --- |
| Durability | Shows the current and maximum durability of tools, weapons and gear |
| Repair | Restores the durability of the selected item or of all items in the inventory |
| Repair machine | Repairs all damaged parts of the machine without using material |

| Player and weapons | |
| --- | --- |
| God mode | You take no damage |
| Invisible to enemies | Enemies ignore you, like with the potion |
| Tools and weapons do not wear out | Their durability stays the same |
| Unlimited stamina | Sprinting and fighting do not tire you |
| Kills count as headshots | Every zombie you kill counts as a headshot, no matter where you hit it |
| Jump height, jumps in a row | Multiplies the jump height and allows further jumps in the air |
| Movement speed | Multiplies the walking and running speed |
| Glider speed | Multiplies the flying speed of the glider |
| Damage dealt, damage taken | Multiplies the damage of your weapons and reduces the damage you take |
| Reload | Reloads firearms faster or instantly |
| Teleport to the machine | Brings you back to the machine after 5 seconds |
| Unlock all blueprints | Permanently unlocks every blueprint for all players, only as host |

| World | |
| --- | --- |
| No damage from attacks | Protects all parts of the machine from attacks and repairs damaged ones |
| Core components do not wear out | Keeps the core components of the machine from losing health over time, for all players |
| Gear speeds | Multiplies the speed of the machine, separately for its three gears |
| Fuel consumption | Lowers the fuel consumption of the machine and of heaters, down to 0 % |
| Heater radius | Multiplies the range in which heaters keep you warm |
| Kill all zombies | Kills all zombies that are currently loaded and credits them to you |
| Spawn zombies | Lets a chosen number of zombies appear around you, of random or of certain types |
| No new zombies | Places stay empty and zombie nights are quiet, zombies you spawn yourself still appear |
| Time of day | Switches to day, dusk or night at once, to the beginning or the middle, and can freeze the time |
| Weather | Changes it at once and keeps it clear, raining or in a blizzard |

| Window | |
| --- | --- |
| Pages | A sidebar leads to one page per topic, and pages you use often can be pinned to stay open together |
| Language | Shows the window and the item names in the language of the game, in German or in English |
| Sorting | A click on a column title sorts the table, a second click reverses the order, a third one restores the usual order |
| Size | The window can be resized, on small screens the content scrolls |
| Settings | Window, columns, sorting, language and all options are saved at once and kept for the next start |
| Reset all options | Sets all options and the choice of zombies back to their default values |
| Activity | Lists what the trainer has done, newest first |
| Automatic refresh | Keeps the tables and the language up to date while you play |
| Reload | Loads a new version of the trainer without restarting the game |
| Diagnostics | Writes a report about the relevant game classes, changes nothing in the game |

## Installation

1. Put `SMTrainer.exe`, `SMTrainerLoader.dll` and `SMTrainerCore.dll` in the same folder. It does not have to be the game folder.
2. Start Survival Machine and load a save.
3. Start `SMTrainer.exe`. The trainer window appears.

If the game runs in exclusive fullscreen, switch it to borderless window or use Alt+Tab to see the trainer.

**Starting the trainer first:** You can also open `SMTrainer.exe` before the game. The window then waits, and you can already choose options; the buttons that need the game are greyed out. When the game starts, the window closes for a moment and opens again in the same place. A few seconds after you have loaded a save, everything is available. In the main menu the trainer waits for a save again, and after you quit the game it waits for the next start.

**Update without restarting the game:** Replace `SMTrainerCore.dll` with the new version, then click "Reload" on the page "Settings" or start `SMTrainer.exe` again. Only a new `SMTrainerLoader.dll` needs a game restart. To replace `SMTrainer.exe`, close the trainer window first, because the program keeps running in the background.

**Closing the window** ends the trainer. Start `SMTrainer.exe` to open it again, the game can keep running.

**Settings** are stored in `%APPDATA%\Survival Machine Trainer\SMTrainer.ini`, so you can replace or move the folder of the trainer. Settings from the folder of an older version are taken over at the first start.

## Antivirus warnings

Your antivirus program may report the trainer, even if nothing is wrong with it (a false positive). The reason is how it works: `SMTrainer.exe` loads a DLL into the running game, and malware uses the same technique. The files are also not signed and hardly known.

- The trainer attaches only to `SurvivalMachine.exe` and contains no network code.
- The complete source code is in this repository. You can check it and [build the trainer yourself](#build).
- Download the trainer only from the releases of this repository.
- If your antivirus program blocks it, allow only the folder of the trainer. Do not switch the antivirus program off.

## Manual

**Back up your save** before you use the trainer. Saves are usually located in `%USERPROFILE%\AppData\LocalLow\<Studio>\SurvivalMachine`. Changes become permanent the next time the game saves.

**Pages:** The sidebar on the left leads to the pages:

| Page | Content |
| --- | --- |
| Inventories | Inventories and storage, their items, and all items you can add |
| Player | Health, movement, weapons and tools, blueprints |
| Machine | Condition, speed, fuel and heaters |
| Zombies | Kill, keep away or spawn zombies |
| World | Time of day and weather |
| Activity | What the trainer has done, a click on the status bar opens it too |
| Settings | Language, "Reset all options", "Reload" and "Diagnostics" |

- Click a page to open it instead of the last one.
- Pin a page to keep it open next to others: Shift+click it, or click the pin at its right end. Do the same again to unpin it. The trainer remembers the pins.
- A dot in the sidebar means that options on the page are active. The title of the page shows how many.
- Rest the mouse on an ⓘ to read an explanation.

**Change items:** Select an inventory on the left and an item in the middle, then use "Set amount" or "Delete". Enter in the amount field works as well.

**Add items:** Select an inventory on the left, search for an item on the right, enter an amount and click "Add".

**Find items:** Select an item on the right, or just enter a name in the search there, and click "Find". This fills in the search above the items. While there is a text in it, you see only matching items and only the inventories that contain one. You can also type there yourself. The cross clears the search and brings everything back.

**Equipped items** (marked with "E" in the game) are in "Equippable Slots" and "GearCollection". Do not change their amounts there. Add items to "Default" and equip them in the game. Repairing them is fine.

**Options** work only while the trainer is open. Closing it restores the values of the game, nothing of it is stored in the save. The next start switches the same options on again. Type a number or change it with minus and plus.

**Damage dealt** applies to weapons and tools. Effects like fire or poison keep their usual damage.

**Kills count as headshots** applies to firearms, arrows and melee weapons, and to "Kill all zombies". Explosions, fire, poison and traps keep their usual type. While it is on, your weapons deal no random critical hits, because the game would count those kills as critical instead. The damage of a hit does not become higher.

**Unlock all blueprints** stays in the save and cannot be undone, so make a copy of the save first. If a later quest asks for a new blueprint and does not finish, click the button again while the quest is active.

**Core components do not wear out** keeps the current health. To restore what is already worn, use "Repair machine", or switch on "No damage from attacks" as well.

**Fuel consumption** is not shown in the fuel menu of the game, which still displays the usual time left.

**Repair machine** does not repair objects that belong to a repair quest.

**Kill all zombies** affects only zombies near you that are loaded. As the kills count as yours, they can also trigger loot, statistics and achievements.

**Spawn zombies:** Switch on the types you want, enter a number from 1 to 100 and click "Spawn zombies". Each zombie gets one of these types at random, so switch on only one for a certain type. They appear 7 to 14 meters around you and are normal enemies of the game. Types that the game has not loaded are left out.

**Time and weather:** Time only moves forward, so every switch to a new day counts as a day for the game. "Start in the middle" jumps to the middle of the day, dusk or night instead of its beginning. While the time is frozen, the other timers of the game go on. A blizzard is the real one of the game: it makes you freeze and covers parts of the machine with ice. Rain is only visible to you, not to other players.

**No new zombies:** Zombies that are already there disappear once they are no longer fighting. Zombies of quests still appear. Quests that need you to clear a place cannot be finished while this is on.

**Item names:** The game loads only the texts of its active language. For other languages, the trainer may show names derived from the ID.

**Multiplayer:** Use the trainer only in single player or in your own sessions with friends who agree, preferably as the host. Your own inventory is changed locally, the storage and the inventories of other players through the network functions of the game. Damage taken and the options for the machine, fuel and heaters need you to be the host, and so do spawning zombies, keeping them away, the gear speeds, the time and the blizzard. If you are not the host, they are greyed out and off, and a hint in the sidebar tells why. Your settings are kept for when you host again. God mode and invisibility also work as a guest: the trainer then gives you the effects of the game's potions and keeps renewing them, and switching the option off also ends such a potion you drank yourself. If the game does not offer the effect, the option is greyed out as well.

### Something does not work?

- Load a save first and wait a few seconds until the buttons are available.
- Restart the game and the trainer.
- The trainer writes `SMTrainer.log` to its folder, including everything listed under "Activity". "Diagnostics" on the page "Settings" also creates `SMTrainer-Diagnostics.txt` there. Attach both files to an issue. They can contain player names, so check them first.

## Build

Needs [Rust](https://rustup.rs) on Windows with the MSVC toolchain and the C++ build tools of Visual Studio:

```powershell
cargo build --release
```

The EXE and both DLLs are in `target/release`.

An example draws the window with invented inventories for the screenshot:

```powershell
$env:PINNED = "13"; cargo run --example demo -- <existing folder> 1360 1085 en
```

`PAGE` and `PINNED` choose the pages by their numbers, starting at 0.

### Tests and static analysis

The unit tests cover the parts that work without the game:

```powershell
cargo test --workspace
```

Clippy checks the code for typical mistakes, and `rustfmt` formats it:

```powershell
cargo clippy --workspace --all-targets
```

```powershell
cargo fmt --all
```

### Source code

| Folder | |
| --- | --- |
| `crates/injector` | `SMTrainer.exe`: finds the game and loads the mod into it |
| `crates/loader` | `SMTrainerLoader.dll`: stays in the game and loads or replaces the core |
| `crates/core` | `SMTrainerCore.dll`: the mod itself |
| `crates/common` | What the others share, such as the interface between loader and core |

| Module of the core | |
| --- | --- |
| `unity` | Access to the classes and objects of the game through IL2CPP |
| `game` | Everything that reads or changes the game, one module per topic |
| `ui` | The window: pages, controls, tables, options, layout and drawing |
| `lang` | Translations |
| `win` | Wrappers for windows, controls and drawing |

The code follows the [Rust Style Guide](https://doc.rust-lang.org/style-guide/) and the
[Rust API Guidelines](https://rust-lang.github.io/api-guidelines/). Every `unsafe` block says why it is sound.

## License

[GNU General Public License v3.0](LICENSE)
