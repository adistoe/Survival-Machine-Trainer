//! Fills the tables of the inventories, their items and all item types.

use std::collections::HashMap;
use std::rc::Rc;
use std::time::Duration;

use super::table::Table;
use super::window::timer;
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
    /// Collections with items that match the search, only these are shown then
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

    fn stacks_with(&self, search: &str) -> Vec<usize> {
        self.stacks.with(|all| {
            positions(all, |stack| {
                contains(&search_text(&stack.name, &stack.id), search)
            })
        })
    }

    pub fn definitions_with(&self, search: &str) -> Vec<usize> {
        self.definitions.with(|all| {
            positions(all, |entry| {
                contains(&search_text(&entry.name, &entry.id), search)
            })
        })
    }
}

/// What a search for an item looks at. As a search it finds only this item.
pub fn search_text(name: &str, id: &str) -> String {
    format!("{name} ({id})").trim_start().to_owned()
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

    pub fn selected_definition(&self) -> Option<Definition> {
        let entry = self.controls.inventories.catalog.selected()?;
        self.data.definitions.with(|all| all.get(entry).cloned())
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

    /// Filters the items at once and the inventories when the player stops typing.
    pub fn on_item_search(&self) {
        const PAUSE: u32 = 250;
        let selected = self.selected_stack().map(|stack| stack.object);
        self.fill_items(selected, true);
        self.show_amount();
        if self.item_search_text().is_empty() {
            self.search_inventories();
        } else {
            self.main.start_timer(timer::SEARCH, PAUSE);
        }
    }

    fn item_search_text(&self) -> String {
        let text = self.controls.inventories.item_search.text();
        text.trim().to_owned()
    }

    pub fn clear_item_search(&self) {
        let search = self.controls.inventories.item_search;
        if search.has_text() {
            search.set_text("");
        }
    }

    /// The inventories with items that match the text, and a message. `None` if the game does not
    /// respond.
    fn find(&self, text: &str) -> Option<(HashMap<Obj, i32>, String)> {
        const TIMEOUT: Duration = Duration::from_secs(5);
        let definitions = self.data.definitions.get();
        let matches = self.data.definitions_with(text).into_iter();
        let ids = matches.map(|index| definitions[index].id.clone()).collect();
        let collections = self.data.collections.get();
        let collections: Vec<_> = collections.iter().map(|entry| entry.object).collect();
        run_on_main_within(TIMEOUT, || inventories::find(&collections, &ids, text))
    }

    /// Shows only inventories with items that match the search, or all without a search.
    pub fn search_inventories(&self) {
        self.main.stop_timer(timer::SEARCH);
        let text = self.item_search_text();
        if text.is_empty() || !self.is_ready() {
            if self.data.found.with(Option::is_some) {
                self.show_found(None);
                self.status("");
            }
            return;
        }
        match self.find(&text) {
            Some((found, message)) => {
                self.show_found(Some(found));
                self.status(&message);
            }
            None => self.status(t(super::NOT_RESPONDING)),
        }
    }

    fn show_found(&self, found: Option<HashMap<Obj, i32>>) {
        let selected = self.selected_collection();
        self.data.found.set(found);
        self.refill_collections(selected);
    }

    /// Fills the table again. The items go if their inventory is no longer shown.
    fn refill_collections(&self, selected: Option<Obj>) {
        self.fill_collections(selected, false);
        if selected.is_some() && self.selected_collection().is_none() {
            self.reload_stacks(false);
        }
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
        let controls = &self.controls.inventories;
        let view = self.data.stacks_with(&self.item_search_text());
        let entry = self
            .data
            .stacks
            .with(|all| all.iter().position(|stack| Some(stack.object) == selected));
        controls.items.show(&self.data, view, entry, to_top);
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
        self.clear_item_search();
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
            // The names may be in another language now.
            self.clear_item_search();
            self.fill_catalog(id.as_deref(), false);
        }
        let mut is_changed = *before != *self.data.collections.get();
        // Items may have been moved in the meantime.
        if self.data.found.with(Option::is_some)
            && let Some((found, _)) = self.find(&self.item_search_text())
        {
            is_changed |= self
                .data
                .found
                .with(|before| before.as_ref() != Some(&found));
            self.data.found.set(Some(found));
        }
        if is_changed {
            self.refill_collections(selected);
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
    fn search_for_one_item() {
        let data = data();
        let stack = |number, name: &str, id: &str| Stack {
            object: object(number),
            name: name.to_owned(),
            id: id.to_owned(),
            amount: 1,
            durability: None,
            max_durability: None,
        };
        data.stacks.set(vec![
            stack(31, "Apple Pie", "Apple_Pie"),
            stack(32, "Apple", "_Material_Apple"),
            stack(33, "", "_Banner"),
        ]);
        assert_eq!(data.stacks_with("apple"), [0, 1]);
        let text = search_text("Apple", "_Material_Apple");
        assert_eq!(data.stacks_with(&text), [1]);
        assert_eq!(data.definitions_with(&text), [0]);
        assert_eq!(data.stacks_with(&search_text("", "_Banner")), [2]);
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
