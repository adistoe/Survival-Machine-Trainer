// Is the game running, and is a save loaded? Until then, everything that needs the game is disabled.
#pragma once

enum class Link { NO_GAME, NO_SAVE, READY };

bool HasGame();  // false: the window runs in SMTrainer.exe and waits for the game
bool Ready();
void StartLink();  // state of a new window
void SetLink(Link link);
void LookForSave();  // at the start: a loaded save is used at once
void WaitForSave();  // checks for a loaded save and continues once it is there
void CheckSave();    // back to waiting if the player has left the save
