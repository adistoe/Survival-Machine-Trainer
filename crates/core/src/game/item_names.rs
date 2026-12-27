//! Names of the items, as shown in the tables.
//!
//! No item view with a localization setup exists while playing, so we read the loaded string tables
//! of Unity Localization directly: for the wanted language, every entry is indexed by a normalized
//! key (lower case letters and digits only) and item IDs are looked up with the same normalization.

use std::collections::{BTreeMap, HashMap};

use super::localization::{Language, Localization, locale_code};
use crate::lang::t;
use crate::log;
use crate::unity::{Class, Method, Obj, all_loaded};

#[derive(Default)]
struct NameTables {
    /// Text by normalized key
    all: BTreeMap<String, String>,
    /// The same, tables of item definitions only
    items: BTreeMap<String, String>,
}

#[derive(Default)]
pub(super) struct ItemNames {
    tables: NameTables,
    /// The language the tables were built for
    locale_code: Option<String>,
    is_logged: bool,
    localization: Localization,
    language: Language,
    /// The language as an object of the game, if it was chosen
    locale: Option<Obj>,
    /// Names already looked up
    cache: HashMap<Obj, String>,
}

impl ItemNames {
    pub fn language(&self) -> Language {
        self.language
    }

    pub fn set_language(&mut self, language: Language) {
        self.forget();
        self.language = language;
        self.locale = language.find_locale();
    }

    /// Whether the names are already in this language.
    pub fn is_in(&self, language: Language) -> bool {
        let is_known = language == Language::AsInGame || self.locale.is_some();
        self.language == language && is_known
    }

    /// Reads the names again, because the game uses another language now.
    pub fn read_again(&mut self) {
        self.cache.clear();
        self.locale_code = None;
    }

    /// Drops everything that belongs to the last save.
    pub fn forget(&mut self) {
        self.read_again();
        self.locale = None;
    }

    pub fn has_texts(&self) -> bool {
        !self.tables.all.is_empty() || self.localization.is_available()
    }

    pub fn display_name(&mut self, definition: Obj) -> String {
        if let Some(name) = self.cache.get(&definition) {
            return name.clone();
        }
        let id = definition.name();
        let name = self
            .name_in_tables(&id)
            .or_else(|| self.localization.translate(definition, &id, self.locale))
            .unwrap_or_else(|| prettify(&id));
        self.cache.insert(definition, name.clone());
        name
    }

    /// The name and the ID of an item.
    pub fn names_of(&mut self, item: Obj) -> (String, String) {
        let definition = item.get("get_ItemDefinition");
        let id = definition.map(Obj::name).unwrap_or_default();
        let name = definition.map(|definition| self.display_name(definition));
        let id = if id.is_empty() {
            t("(unknown)").to_owned()
        } else {
            id
        };
        (name.unwrap_or_default(), id)
    }

    fn name_in_tables(&mut self, id: &str) -> Option<String> {
        let wanted = self.language.wanted_code();
        if self.locale_code.as_ref() != Some(&wanted) {
            self.tables = NameTables::read(&wanted, !self.is_logged);
            self.is_logged = true;
            self.locale_code = Some(wanted);
        }
        self.tables.look_up(id).map(str::to_owned)
    }
}

impl NameTables {
    fn read(wanted: &str, with_details: bool) -> Self {
        let mut names = Self::default();
        let tables = Class::find("UnityEngine.Localization.Tables", "StringTable");
        let Some(tables) = tables.and_then(all_loaded) else {
            log!("Tables: StringTable class or FindObjectsOfTypeAll missing");
            return names;
        };
        if with_details {
            log!(
                "Tables: {} string tables loaded, wanted locale \"{wanted}\"",
                tables.len()
            );
        }
        for table in tables {
            let code = locale_code(table.get("get_LocaleIdentifier"));
            let Some(shared) = table.get("get_SharedData") else {
                continue;
            };
            let name = shared.text_of("get_TableCollectionName");
            let entries = shared.items_of("get_Entries");
            if with_details {
                log_table(&name, &code, &entries);
            }
            if !wanted.is_empty() && code.starts_with(wanted) {
                names.index(table, &entries, name.contains("ItemDefinition"));
            }
        }
        log!(
            "Tables: {} texts indexed for locale \"{wanted}\"",
            names.all.len()
        );
        names
    }

    fn index(&mut self, table: Obj, entries: &[Obj], has_items: bool) {
        let Some(get_entry) = table.class().method_prefix("GetEntry", &["String"]) else {
            return;
        };
        for entry in entries {
            let Some(key) = entry.get("get_Key") else {
                continue;
            };
            let text = table_text(table, get_entry, key).unwrap_or_default();
            if text.is_empty() {
                continue;
            }
            let key = normalized(&key.text());
            if has_items {
                self.items
                    .entry(key.clone())
                    .or_insert_with(|| text.clone());
            }
            self.all.entry(key).or_insert(text);
        }
    }

    /// The name for the ID of an item.
    fn look_up(&self, id: &str) -> Option<&str> {
        let id = normalized(id);
        let keys = [
            id.clone(),
            format!("{id}name"),
            format!("{id}title"),
            format!("item{id}"),
            format!("itemname{id}"),
            format!("{id}itemname"),
        ];
        let exact = |table: &'_ BTreeMap<String, String>| {
            keys.iter().find(|k| table.contains_key(*k)).cloned()
        };
        if let Some(key) = exact(&self.items) {
            return self.items.get(&key).map(String::as_str);
        }
        if let Some(text) = self.similar(&id) {
            return Some(text);
        }
        self.all.get(&exact(&self.all)?).map(String::as_str)
    }

    /// The text of the shortest key of an item that starts or ends with the ID, without
    /// descriptions.
    fn similar(&self, id: &str) -> Option<&str> {
        const SHORTEST: usize = 4;
        if id.chars().count() < SHORTEST {
            return None;
        }
        self.items
            .iter()
            .filter(|(key, _)| key.len() > id.len())
            .filter(|(key, _)| key.starts_with(id) || key.ends_with(id))
            .filter(|(key, _)| !key.contains("description") && !key.ends_with("desc"))
            .min_by_key(|(key, _)| key.chars().count())
            .map(|(_, text)| text.as_str())
    }
}

fn log_table(name: &str, code: &str, entries: &[Obj]) {
    let sample: Vec<String> = entries
        .iter()
        .take(4)
        .map(|entry| entry.text_of("get_Key"))
        .collect();
    log!(
        "  table \"{name}\" [{code}] {} entries, e.g. {}",
        entries.len(),
        sample.join(" | ")
    );
}

fn table_text(table: Obj, get_entry: Method, key: Obj) -> Option<String> {
    let entry = get_entry.call_prefix(table, &[key.into()]).ok()??;
    let text = entry
        .get("get_Value")
        .or_else(|| entry.get("get_LocalizedValue"))?;
    Some(text.text())
}

/// Makes an ID readable.
fn prettify(id: &str) -> String {
    let words: Vec<&str> = id
        .split(['_', ' '])
        .filter(|word| !word.is_empty())
        .collect();
    words.join(" ")
}

/// Only letters and digits in lower case.
fn normalized(key: &str) -> String {
    key.chars()
        .filter(|c| c.is_alphanumeric())
        .flat_map(char::to_lowercase)
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn tables(items: &[(&str, &str)], others: &[(&str, &str)]) -> NameTables {
        let index = |entries: &[(&str, &str)]| -> BTreeMap<String, String> {
            let entries = entries.iter();
            entries
                .map(|(key, text)| (normalized(key), (*text).to_owned()))
                .collect()
        };
        let items = index(items);
        let mut all = index(others);
        all.extend(items.clone());
        NameTables { all, items }
    }

    #[test]
    fn readable_id() {
        assert_eq!(prettify("_Tools_Pickaxe_Tier_3"), "Tools Pickaxe Tier 3");
        assert_eq!(prettify("__Berry__Jam_ "), "Berry Jam");
        assert_eq!(prettify("___"), "");
    }

    #[test]
    fn normalized_key() {
        assert_eq!(normalized("_Weapon-Sword Tier_2"), "weaponswordtier2");
        assert_eq!(normalized("_ - "), "");
    }

    #[test]
    fn no_tables() {
        assert_eq!(NameTables::default().look_up("Berry_Jam"), None);
    }

    #[test]
    fn exact_key() {
        let tables = tables(
            &[
                ("berry jam", "Beerenmarmelade"),
                ("berry_jam_large", "Große Marmelade"),
                ("Item_Sword_", "Schwert"),
            ],
            &[],
        );
        assert_eq!(tables.look_up("Berry_Jam"), Some("Beerenmarmelade"));
        assert_eq!(tables.look_up("_Sword"), Some("Schwert"));
        assert_eq!(tables.look_up("Unknown"), None);
    }

    #[test]
    fn similar_key() {
        let tables = tables(
            &[
                ("sword_description", "A sharp blade"),
                ("sword_desc", "Sharp"),
                ("sword_tier_2_label", "Better sword"),
                ("sword_label", "Sword"),
                ("axe_label", "Axe"),
            ],
            &[],
        );
        // The shortest, but no description
        assert_eq!(tables.look_up("Sword"), Some("Sword"));
        // Too short to guess
        assert_eq!(tables.look_up("Axe"), None);
    }

    #[test]
    fn item_table_first() {
        let other = ("apple", "Apple tree");
        assert_eq!(tables(&[], &[other]).look_up("Apple"), Some("Apple tree"));
        let both = tables(&[("material_apple", "Apple")], &[other]);
        assert_eq!(both.look_up("Apple"), Some("Apple"));
    }
}
