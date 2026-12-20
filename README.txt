Survival Machine - Inventory Editor
===================================

Features
--------
- Shows all inventories and storages currently loaded in the game
  (player inventory, hotbar, chests, machine storage, ...)
- Change the amount of an item (0 = delete)
- Delete items
- Add any item (search by name or ID)
- "Find": shows which inventories contain an item
- Durability column and repair for tools, weapons and gear
- Item names "As in game", German or English
- Player inventories, personal chests and the storage are marked with a star
  and listed at the top
- "Diagnostics" button: writes SMTrainer-Diagnostics.txt with the internal
  structure of relevant game classes. Read-only, changes nothing.

No files in the game folder are modified. The editor is loaded into the running
game at runtime, just like Wand. It is gone once the game is closed. Changes to
inventories are stored in the save the next time the game saves.

How to start
------------
1. Put all three files (SMTrainer.exe, SMTrainerLoader.dll, SMTrainerCore.dll)
   in the same folder.
2. Start Survival Machine and load a save.
3. Double-click SMTrainer.exe. The editor window appears.
   If you play in exclusive fullscreen, switch to "Borderless window" or use
   Alt+Tab to see the window.
4. Select an inventory on the left and an item in the middle, then use
   "Set amount" or "Delete". To add, search for an item on the right, enter an
   amount and click "Add".
5. Closing the window only hides it. Starting SMTrainer.exe again shows it.

Updating (no game restart needed)
---------------------------------
On first start a small loader is placed in the game. It loads the actual editor
(SMTrainerCore.dll) from a copy. To update:
1. Copy the new SMTrainerCore.dll over the old one (the game may keep running).
2. Click "Reload" in the editor or start SMTrainer.exe again.
Only when SMTrainerLoader.dll or SMTrainer.exe change does the game need to be
restarted before replacing them (the loader file is locked while the game runs).

Important
---------
- Back up your save before using the editor.
  Saves are usually located at:
  %USERPROFILE%\AppData\LocalLow\<Studio>\SurvivalMachine
- Only for single player or your own sessions with friends who agree.
  In co-op, preferably use it as the host.
- Your own inventory and chest are changed locally; storage and other players'
  inventories are changed via the game's networked functions.
- Equipped items (marked "E" in the game) are stored in "Equippable Slots" and
  "GearCollection". Do not edit their amounts directly; add items to "Default"
  and equip them in the game instead. Repairing them is fine.
- If an inventory is rebuilt (loading, dying, scene change), click "Refresh".
- An antivirus program may flag SMTrainer.exe because it attaches to another
  process. The source code is in the "source" folder.
  The loader keeps copies of the editor in %TEMP%\SMTrainer and deletes them again.
- If something does not work, SMTrainer.log is created next to the DLL.
  Send its contents so the problem can be fixed.

Building (optional)
-------------------
With MinGW-w64:
  x86_64-w64-mingw32-g++ -O2 -std=c++17 -shared -o SMTrainerCore.dll core.cpp -static -lcomctl32 -luser32 -lgdi32
  x86_64-w64-mingw32-g++ -O2 -std=c++17 -shared -o SMTrainerLoader.dll loader.cpp -static -luser32
  x86_64-w64-mingw32-g++ -O2 -std=c++17 -municode -mwindows -o SMTrainer.exe injector.cpp -static
