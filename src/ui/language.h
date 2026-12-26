// Switches the language of the window.
#pragma once

void ApplyUiLanguage(bool force = false);

// The chosen language, or the last one of the game: known before a save is loaded.
void RestoreUiLanguage();
void RememberGameLanguage();
