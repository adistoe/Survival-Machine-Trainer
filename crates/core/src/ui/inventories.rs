//! Fills the tables of the inventories, their items and all item types.

use std::collections::HashMap;
use std::rc::Rc;
use std::time::Duration;

use super::table::Table;
use super::{Ui, state::State};
use crate::app::{run_on_main, run_on_main_within};
use crate::game::inventories::{self, Collection, Definition, Inventories, Stack};
use crate::lang::t;
use crate::unity::{Obj, Result};

/// What the tables show.
#[derive(Default)]
pub struct Data {
    pub collections: State<Vec<Collection>>,
    /// The items of the selected collection
    pub stacks: State<Vec<Stack>>,
    pub definitions: State<Vec<Definition>>,
    /// Collections with the item of the last search, only these are shown then
    pub found: State<Option<HashMap<Obj, i32>>>,
}

impl Data {
    fn collections_with(&self, search: &str) -> Vec<usize> {
        let found = self.found.get();
        self.collections.with(|all| {
            let is_shown = |entry: &Collection| {
                let is_found = (*found).as_ref();
                let is_found = is_found.is_none_or(|found| found.contains_key(&entry.object));
                let Collection {
                    inventory,
                    section,
                    count,
                    ..
                } = entry;
                is_found && contains(&format!("{inventory}  ›  {section}  ({count})"), search)
            };
            positions(all, is_shown)
        })
    }

    fn definitions_with(&self, search: &str) -> Vec<usize> {
        self.definitions.with(|all| {
            positions(all, |entry| {
                contains(&format!("{}  ({})", entry.name, entry.id), search)
            })
        })
    }
}

fn positions<T>(all: &[T], is_shown: impl Fn(&T) -> bool) -> Vec<usize> {
    let entries = all.iter().enumerate();
    entries
        .filter(|(_, entry)| is_shown(entry))
        .map(|(index, _)| index)
        .collect()
}

/// Searches without a difference between upper and lower case.
fn contains(text: &str, search: &str) -> bool {
    text.to_lowercase().contains(&search.to_lowercase())
}

impl Ui {
    pub fn tables(&self) -> [&Table; 3] {
        let controls = &self.controls.inventories;
        [&controls.inventories, &controls.items, &controls.catalog]
    }

    pub fn selected_collection(&self) -> Option<Obj> {
        let entry = self.controls.inventories.inventories.selected()?;
        let all = self.data.collections.get();
        all.get(entry).map(|collection| collection.object)
    }

    pub fn selected_stack(&self) -> Option<Stack> {
        let entry = self.controls.inventories.items.selected()?;
        self.data.stacks.with(|all| all.get(entry).cloned())
    }

    pub fn selected_definition(&self) -> Option<Obj> {
        let entry = self.controls.inventories.catalog.selected()?;
        let all = self.data.definitions.get();
        all.get(entry).map(|definition| definition.object)
    }

    /// Shows the name of the selected inventory above its items.
    pub fn show_items_of(&self) {
        let controls = &self.controls.inventories;
        let entry = controls.inventories.selected();
        let all = self.data.collections.get();
        let text = match entry.and_then(|entry| all.get(entry)) {
            Some(entry) => format!("{} › {}", entry.inventory, entry.section),
            None => t("Select an inventory on the left.").to_owned(),
        };
        controls.items_of.set_text(&text);
    }

    pub fn fill_collections(&self, selected: Option<Obj>, to_top: bool) {
        let controls = &self.controls.inventories;
        let view = self
            .data
            .collections_with(&controls.inventory_search.text());
        let entry = self.data.collections.with(|all| {
            all.iter()
                .position(|collection| Some(collection.object) == selected)
        });
        controls.inventories.show(&self.data, view, entry, to_top);
        self.show_items_of();
    }

    pub fn fill_items(&self, selected: Option<Obj>, to_top: bool) {
        let (count, entry) = self.data.stacks.with(|all| {
            let entry = all.iter().position(|stack| Some(stack.object) == selected);
            (all.len(), entry)
        });
        let items = &self.controls.inventories.items;
        items.show(&self.data, (0..count).collect(), entry, to_top);
    }

    /// Fills the table with all item types. Keeps the selected one.
    pub fn fill_catalog(&self, selected: Option<&str>, to_top: bool) {
        let controls = &self.controls.inventories;
        let view = self.data.definitions_with(&controls.catalog_search.text());
        let entry = self.data.definitions.with(|all| {
            all.iter()
                .position(|definition| Some(definition.id.as_str()) == selected)
        });
        controls.catalog.show(&self.data, view, entry, to_top);
    }

    /// The ID of the selected item type.
    pub fn selected_id(&self) -> Option<String> {
        let entry = self.controls.inventories.catalog.selected()?;
        let all = self.data.definitions.get();
        all.get(entry).map(|definition| definition.id.clone())
    }

    pub fn show_amount(&self) {
        let amount = self.selected_stack().map(|stack| stack.amount.to_string());
        let field = self.controls.inventories.amount;
        field.set_text(&amount.unwrap_or_default());
    }

    /// Loads the items of the selected inventory. With `keep`, the selected item stays; if it is
    /// gone, the one that took its row is selected.
    pub fn reload_stacks(&self, keep: bool) {
        let items = &self.controls.inventories.items;
        let row = items.selected_row().filter(|_| keep);
        let selected = self.selected_stack().filter(|_| keep);
        match self.selected_collection() {
            None => self.data.stacks.set(Vec::new()),
            Some(collection) => {
                if let Some((stacks, _)) = run_on_main(|| inventories::load_stacks(collection)) {
                    self.data.stacks.set(stacks);
                }
            }
        }
        self.fill_items(selected.map(|stack| stack.object), !keep);
        if let Some(row) = row
            && items.selected_row().is_none()
        {
            items.select_row(row.min(items.row_count().saturating_sub(1)));
        }
        self.show_amount();
        self.show_items_of();
    }

    /// Takes over what the game has answered. Returns the message for the player.
    fn use_inventories(&self, answer: Option<Result<Inventories>>, silence: &str) -> String {
        match answer {
            None => t(silence).to_owned(),
            Some(Err(error)) => error.to_string(),
            Some(Ok(inventories)) => {
                self.data.collections.set(inventories.collections);
                if let Some(definitions) = inventories.definitions {
                    self.data.definitions.set(definitions);
                }
                inventories.message
            }
        }
    }

    /// Loads all tables again.
    pub fn refresh(&self) {
        let known = self.data.definitions.with(Vec::len);
        let language = self.name_language();
        let load = || inventories::refresh(language, known);
        self.load_all(
            Duration::from_secs(15),
            load,
            "Game not responding (is it loading?).",
        );
    }

    /// Loads all tables again with the names in another language.
    pub fn reload_names(&self) {
        self.status(t("Loading names …"));
        let language = self.name_language();
        let load = || inventories::set_language(language);
        self.load_all(Duration::from_secs(60), load, super::NOT_RESPONDING);
    }

    fn load_all(
        &self,
        timeout: Duration,
        load: impl FnOnce() -> Result<Inventories> + Send,
        silence: &str,
    ) {
        let collection = self.selected_collection();
        let id = self.selected_id();
        self.data.found.set(None);
        let answer = run_on_main_within(timeout, load);
        let message = self.use_inventories(answer, silence);
        self.update_language();
        self.update_guest();
        self.fill_collections(collection, false);
        self.fill_catalog(id.as_deref(), false);
        self.reload_stacks(true);
        self.status(&message);
    }

    /// Updates the tables from time to time. Selection and scroll position are kept, and nothing is
    /// drawn again if nothing has changed.
    pub fn auto_refresh(&self) {
        /// The inventories are only read every few times.
        const INVENTORIES: u32 = 3;
        if self.is_busy.get() || !self.main.is_visible() || self.main.is_minimized() {
            return;
        }
        let _busy = self.busy();
        self.ticks.set(self.ticks.get().wrapping_add(1));
        if self.ticks.get().is_multiple_of(INVENTORIES) {
            self.refresh_inventories();
        }
        self.refresh_items();
    }

    fn refresh_inventories(&self) {
        const TIMEOUT: Duration = Duration::from_secs(3);
        let selected = self.selected_collection();
        let id = self.selected_id();
        let before = self.data.collections.get();
        let known = self.data.definitions.with(Vec::len);
        let answer = run_on_main_within(TIMEOUT, || inventories::load(known, true));
        if answer.is_none() {
            return;
        }
        let definitions = self.data.definitions.get();
        self.use_inventories(answer, "");
        self.update_language();
        if !Rc::ptr_eq(&definitions, &self.data.definitions.get()) {
            self.fill_catalog(id.as_deref(), false);
        }
        if *before != *self.data.collections.get() {
            self.fill_collections(selected, false);
            if selected.is_some() && self.selected_collection().is_none() {
                self.reload_stacks(false);
            }
        }
    }

    fn refresh_items(&self) {
        const TIMEOUT: Duration = Duration::from_secs(3);
        let Some(collection) = self.selected_collection() else {
            return;
        };
        let selected = self.selected_stack().map(|stack| stack.object);
        let answer = run_on_main_within(TIMEOUT, || inventories::load_stacks(collection));
        if let Some((stacks, _)) = answer
            && self.data.stacks.with(|before| *before != stacks)
        {
            self.data.stacks.set(stacks);
            self.fill_items(selected, false);
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn object(number: usize) -> Obj {
        Obj::invented(number).unwrap()
    }

    fn data() -> Data {
        let collection = |number, inventory: &str, section: &str| Collection {
            object: object(number),
            inventory: inventory.to_owned(),
            section: section.to_owned(),
            count: 0,
        };
        let definition = |number, name: &str, id: &str| Definition {
            object: object(number),
            name: name.to_owned(),
            id: id.to_owned(),
        };
        let data = Data::default();
        data.collections.set(vec![
            collection(1, "Chest", "Default"),
            collection(2, "Player", "Hotbar"),
            collection(3, "Player", "Default"),
        ]);
        data.definitions.set(vec![
            definition(21, "Apple", "_Material_Apple"),
            definition(22, "", "_Banner"),
        ]);
        data
    }

    #[test]
    fn search() {
        let data = data();
        assert_eq!(data.collections_with(""), [0, 1, 2]);
        assert_eq!(data.collections_with("PLAYER"), [1, 2]);
        assert_eq!(data.definitions_with("_banner"), [1]);
        assert!(data.definitions_with("nothing").is_empty());
        assert!(contains("Größe", "GRÖ"));
    }

    #[test]
    fn found_inventories() {
        let data = data();
        let found = HashMap::from([(object(1), 5), (object(3), 1)]);
        data.found.set(Some(found));
        assert_eq!(data.collections_with(""), [0, 2]);
        assert_eq!(data.collections_with("chest"), [0]);
    }
}
