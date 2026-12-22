# Survival Machine Trainer

An unofficial trainer for the game **Survival Machine**. It opens its own window next to the game and changes inventories, items and more while the game is running. No files in the game folder are changed. The window is available in English and German.

This is a fan project without any connection to the developer or publisher of the game. Use it at your own risk and back up your save first.

![Survival Machine Trainer](docs/screenshot.png)

## Features

| Inventories and storage | |
| --- | --- |
| Inventory list | Shows all inventories and storages currently loaded in the game, with a search field |
| Marked entries | Player inventories, personal chests and the storage are marked with ★ and listed at the top |
| Set amount | Changes the amount of an item, `0` deletes it |
| Delete | Removes an item from the inventory |
| Add | Adds any item of the game, searchable by name or ID |
| Find | Shows which inventories contain an item |

| Repair | |
| --- | --- |
| Durability | Shows the current and maximum durability of tools, weapons and gear |
| Repair | Restores the durability of the selected item or of all items in the inventory |
| Repair machine | Repairs all damaged parts of the machine without using material |

| World | |
| --- | --- |
| Kill all zombies | Kills all zombies that are currently loaded and credits them to you |

| Window | |
| --- | --- |
| Names | Shows item names as in the game, in German or in English |
| Language | The window is German when the item names are German, otherwise English |
| Automatic refresh | Keeps the lists up to date while you play |
| Reload | Loads a new version of the trainer without restarting the game |
| Diagnostics | Writes a report about the relevant game classes, changes nothing in the game |

## Build

Needs [MinGW-w64](https://www.mingw-w64.org/).

```sh
cd src
sh build.sh
```

## License

[GNU General Public License v3.0](LICENSE)
