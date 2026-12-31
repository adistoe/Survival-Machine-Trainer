//! Switches the language of the window.

use super::Ui;
use crate::game::Language;
use crate::lang::{is_german, set_german, t};
use crate::settings::Settings;

const NAMES: &str = "Names";
const GAME_LANGUAGE: &str = "GameLanguage";

fn chosen_language(settings: &Settings) -> Language {
    let index = usize::try_from(settings.int(NAMES, 0));
    Language::from_index(index.unwrap_or(0))
}

/// Uses the chosen language, or the last one of the game: known before a save is loaded.
pub fn restore_language(settings: &Settings) {
    set_german(match chosen_language(settings) {
        Language::AsInGame => settings.text(GAME_LANGUAGE) == "de",
        Language::German => true,
        Language::English => false,
    });
}

fn remember_game_language(settings: &Settings) {
    let code = if is_german() { "de" } else { "en" };
    if chosen_language(settings) == Language::AsInGame && settings.text(GAME_LANGUAGE) != code {
        settings.set(GAME_LANGUAGE, code);
    }
}

impl Ui {
    /// The chosen language of the item names.
    pub fn name_language(&self) -> Language {
        chosen_language(&self.settings)
    }

    /// Follows the language that the game uses now.
    pub fn update_language(&self) {
        if self.shows_german.get() != is_german() {
            self.show_language();
        }
        remember_game_language(&self.settings);
    }

    /// Shows all texts in the current language.
    pub fn show_language(&self) {
        self.shows_german.set(is_german());
        for (control, text) in &self.controls.groups.translated {
            // In a row, the name and the sign for a factor are apart.
            control.set_text(t(text).trim_end_matches([':', '×', ' ']));
        }
        let inventories = &self.controls.inventories;
        for search in [inventories.inventory_search, inventories.item_search] {
            search.set_hint(t("Search …"));
        }
        inventories
            .catalog_search
            .set_hint(t("Search name or ID …"));
        for table in self.tables() {
            table.show_titles();
        }
        for (index, title) in ["Time", "Event"].into_iter().enumerate() {
            self.controls.activity.set_column_title(index, t(title));
        }
        let names = ["As in game", "German", "English"];
        let selected = self.name_language() as usize;
        self.controls.settings.language.fill(names.map(t), selected);
        self.fill_weather();
        self.show_items_of();
        // The width of some controls depends on their text.
        self.arrange();
    }

    /// The player has chosen a language.
    pub fn choose_language(&self) {
        let index = self.controls.settings.language.selected().unwrap_or(0);
        self.settings.set(NAMES, index);
        if self.is_ready() {
            self.reload_names();
            return;
        }
        // The names follow with the save.
        restore_language(&self.settings);
        if self.shows_german.get() != is_german() {
            self.show_language();
        }
    }
}

/// All texts that come from tables.
#[cfg(test)]
fn table_texts() -> Vec<&'static str> {
    use super::{options::OPTIONS, table::Content};
    use crate::game::zombies::TYPES;
    let options = OPTIONS.iter().map(|option| option.label);
    let zombies = TYPES.iter().map(|zombie| zombie.label);
    let titles = [Content::Inventories, Content::Items, Content::Catalog]
        .into_iter()
        .flat_map(|content| content.titles().iter().copied());
    options.chain(zombies).chain(titles).collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::lang::testing::{LanguageLock, is_translated};
    use crate::settings::testing::TempSettings;

    #[test]
    fn everything_is_translated() {
        for text in table_texts() {
            assert!(is_translated(text), "{text}");
        }
    }

    #[test]
    fn before_a_save_is_loaded() {
        let _lock = LanguageLock::new();
        let settings = TempSettings::new();
        restore_language(&settings);
        assert!(!is_german());
        // The game is in German.
        set_german(true);
        remember_game_language(&settings);
        set_german(false);
        restore_language(&settings);
        assert!(is_german());
        // Chosen: English
        settings.set(NAMES, 2);
        remember_game_language(&settings);
        restore_language(&settings);
        assert!(!is_german());
        settings.set(NAMES, 1);
        restore_language(&settings);
        assert!(is_german());
    }
}
