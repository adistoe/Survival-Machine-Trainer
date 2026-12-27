//! Inventories, their items and all item types, as shown in the tables.

use std::collections::{BTreeMap, HashMap, HashSet};
use std::sync::{LazyLock, MutexGuard};

use super::durability::{durability_of, max_durability};
use super::item_collections::{
    LocalInventories, add_item, add_new, all_definitions, collections, exists, is_unique,
    remove_item, stack_amount, stacks,
};
use super::item_names::ItemNames;
use super::localization::Language;
use super::{PLAYER_CLASS, player};
use crate::lang::{self, t};
use crate::log;
use crate::sync::Shared;
use crate::unity::{Arg, Class, Obj, Result, classes, scene_objects};

const INVENTORY_GONE: &str = "This inventory no longer exists. Please click “Refresh”.";
const ENTRY_GONE: &str = "Entry no longer exists. The list was reloaded.";

/// A section of an inventory.
#[derive(Clone, Debug, PartialEq)]
pub struct Collection {
    pub object: Obj,
    pub inventory: String,
    pub section: String,
    pub count: usize,
}

#[derive(Clone, Debug, PartialEq)]
pub struct Stack {
    pub object: Obj,
    pub name: String,
    pub id: String,
    pub amount: i32,
    pub durability: Option<f32>,
    pub max_durability: Option<f32>,
}

/// An item type.
#[derive(Clone, Debug, PartialEq)]
pub struct Definition {
    pub object: Obj,
    pub name: String,
    pub id: String,
}

/// The name, or the ID of items without a name.
pub fn shown_name<'a>(name: &'a str, id: &'a str) -> &'a str {
    if name.is_empty() { id } else { name }
}

/// All inventories.
#[derive(Clone, Debug)]
pub struct Inventories {
    pub collections: Vec<Collection>,
    /// The item types, `None` if they are already known
    pub definitions: Option<Vec<Definition>>,
    pub message: String,
}

/// Notices when the game uses another language than the names of the item types.
#[derive(Default)]
struct LanguageWatch {
    /// The language of the names
    current: String,
    /// The language at the last check
    last: String,
}

impl LanguageWatch {
    /// Only true from the second check on, because the game first loads the new texts.
    fn is_outdated(&mut self, code: &str) -> bool {
        let is_settled = self.last == code;
        code.clone_into(&mut self.last);
        is_settled && !code.is_empty() && self.current != code
    }
}

#[derive(Default)]
struct State {
    names: ItemNames,
    watch: LanguageWatch,
    local: LocalInventories,
}

/// Only the main thread uses this state, so the game can be called while it is locked.
fn state() -> MutexGuard<'static, State> {
    static STATE: LazyLock<Shared<State>> = LazyLock::new(Shared::default);
    STATE.lock()
}

/// Drops everything that belongs to the last save.
pub fn forget() {
    let mut state = state();
    state.local.clear();
    state.names.forget();
}

/// Who an inventory belongs to, in the order of the list.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
enum Role {
    Own,
    OwnChest,
    OtherPlayer,
    OtherChest,
    Storage,
}

impl Role {
    fn is_local(self) -> bool {
        matches!(self, Self::Own | Self::OwnChest)
    }

    fn label(self) -> &'static str {
        t(match self {
            Self::Own => "Your inventory",
            Self::OwnChest => "Your personal chest",
            Self::OtherPlayer => "Other player's inventory",
            Self::OtherChest => "Other player's personal chest",
            Self::Storage => "Storage",
        })
    }
}

fn find_roles() -> HashMap<Obj, Role> {
    let all = |class| {
        let class = Class::find("", class);
        class.map(scene_objects).unwrap_or_default()
    };
    let mut roles = HashMap::new();
    for owner in all(PLAYER_CLASS) {
        let (inventory, chest) = if player::is_local(owner) {
            (Role::Own, Role::OwnChest)
        } else {
            (Role::OtherPlayer, Role::OtherChest)
        };
        for (field, role) in [("playerInventory", inventory), ("personalChest", chest)] {
            if let Some(object) = owner.object(field) {
                roles.insert(object, role);
            }
        }
    }
    for storage in all("StorageSystem") {
        if let Some(inventory) = storage.get("get_Inventory") {
            roles.entry(inventory).or_insert(Role::Storage);
        }
    }
    roles
}

fn load_collections(class: Class, roles: &HashMap<Obj, Role>) -> Vec<Collection> {
    let mut found = Vec::new();
    for inventory in scene_objects(class) {
        let owner = inventory.get("get_gameObject").map(Obj::name);
        let owner = owner.unwrap_or_default();
        let role = roles.get(&inventory).copied();
        let label = match role {
            Some(role) => format!("★ {} · {owner}", role.label()),
            None => owner,
        };
        for collection in collections(inventory) {
            let name = collection.text_of("get_Name");
            let section = if name.is_empty() {
                t("(no name)").to_owned()
            } else {
                name
            };
            let entry = Collection {
                object: collection,
                inventory: label.clone(),
                section,
                count: stacks(collection).len(),
            };
            found.push((role, entry));
        }
    }
    found.sort_by(|(role, a), (other, b)| {
        // Those without a role are last.
        let by_role = (role.is_none(), role).cmp(&(other.is_none(), other));
        let by_name = || (&a.inventory, &a.section).cmp(&(&b.inventory, &b.section));
        by_role.then_with(by_name)
    });
    found.into_iter().map(|(_, entry)| entry).collect()
}

/// Sorts like Windows does, without a difference between upper and lower case.
fn sort_key(name: &str, id: &str) -> String {
    shown_name(name, id).to_ascii_lowercase()
}

fn load_definitions(names: &mut ItemNames) -> Result<Vec<Definition>> {
    let classes = classes()?;
    let by_id = classes
        .manager
        .and_then(|manager| manager.method_prefix("GetItemDefinition", &["UInt32"]));
    // Every definition exists twice. We use the version that is registered with the manager.
    let registered = |definition: Obj, id: u32| {
        by_id
            .and_then(|method| method.call(Arg::NULL, &[(&id).into()]).ok().flatten())
            .or_else(|| definition.is("get_IsInitialized").then_some(definition))
    };
    let mut seen = BTreeMap::new();
    for definition in all_definitions(classes.item_definition) {
        let Some(id) = definition.value::<u32>("get_ID") else {
            continue;
        };
        if !seen.contains_key(&id)
            && let Some(definition) = registered(definition, id)
        {
            seen.insert(id, definition);
        }
    }
    let mut definitions = Vec::new();
    for object in seen.into_values() {
        let id = object.name();
        if !id.is_empty() {
            let name = names.display_name(object);
            definitions.push(Definition { object, name, id });
        }
    }
    definitions.sort_by_cached_key(|definition| sort_key(&definition.name, &definition.id));
    Ok(definitions)
}

/// Finds all inventories and, if none are known yet or the language has changed, all item types.
pub fn load(known_definitions: usize, is_quiet: bool) -> Result<Inventories> {
    state().load(known_definitions, is_quiet)
}

/// Loads everything again and makes sure that the names are in the given language.
pub fn refresh(language: Language, known_definitions: usize) -> Result<Inventories> {
    if state().names.is_in(language) {
        load(known_definitions, false)
    } else {
        set_language(language)
    }
}

/// Changes the language of the names and loads everything again.
pub fn set_language(language: Language) -> Result<Inventories> {
    classes()?;
    let mut state = state();
    state.names.set_language(language);
    let mut inventories = state.load(0, false)?;
    if !state.names.has_texts() {
        inventories.message = t(
            "No texts found for this language (it may not be loaded in the game). Names are derived from the ID.",
        )
        .to_owned();
    }
    Ok(inventories)
}

impl State {
    fn load(&mut self, known_definitions: usize, is_quiet: bool) -> Result<Inventories> {
        let classes = classes()?;
        let code = self.names.language().wanted_code();
        lang::set_german(code.starts_with("de"));
        let is_outdated = self.watch.is_outdated(&code);
        let roles = find_roles();
        let local = roles.iter().filter(|(_, role)| role.is_local());
        self.local = local.map(|(&inventory, _)| inventory).collect();
        let collections = load_collections(classes.inventory, &roles);
        if is_outdated {
            self.names.read_again();
        }
        let definitions = if known_definitions == 0 || is_outdated {
            let definitions = load_definitions(&mut self.names)?;
            self.watch.current = code;
            Some(definitions)
        } else {
            None
        };
        let types = definitions.as_ref().map_or(known_definitions, Vec::len);
        let count = collections.len();
        if !is_quiet {
            let with_role = roles.len();
            log!("{count} collections ({with_role} with role), {types} item definitions");
        }
        let message = if collections.is_empty() {
            t("No inventories found. Load a save first, then click “Refresh”.").to_owned()
        } else {
            let (and, end) = (
                t(" inventories/storages and "),
                t(" item types found. ★ = players and storage."),
            );
            format!("{count}{and}{types}{end}")
        };
        Ok(Inventories {
            collections,
            definitions,
            message,
        })
    }
}

/// The items of a collection, sorted by name, and a message.
pub fn load_stacks(collection: Obj) -> (Vec<Stack>, String) {
    if !exists(collection) {
        return (Vec::new(), t(INVENTORY_GONE).to_owned());
    }
    let names = &mut state().names;
    let mut found = Vec::new();
    for object in stacks(collection) {
        let Some(item) = object.get("get_Item") else {
            continue;
        };
        let (name, id) = names.names_of(item);
        let definition = item.get("get_ItemDefinition");
        let unique = definition.filter(|&definition| is_unique(definition));
        found.push(Stack {
            object,
            name,
            id,
            amount: stack_amount(object),
            durability: unique.and_then(|_| durability_of(item)),
            max_durability: unique.and_then(|definition| max_durability(item, definition)),
        });
    }
    found.sort_by_cached_key(|stack| sort_key(&stack.name, &stack.id));
    let message = format!("{}{}", found.len(), t(" entries."));
    (found, message)
}

/// Text for an amount that did not change.
fn failure(what: &str, result: Result<i32>, default: &str) -> String {
    let reason = result.map_or_else(|error| error.to_string(), |_| default.to_owned());
    format!("{}{reason}", t(what))
}

fn limit(added: i32, wanted: i32) -> &'static str {
    if added < wanted {
        t(" (limit reached).")
    } else {
        "."
    }
}

/// The item of an entry, `None` if the entry no longer exists.
fn item_of(collection: Obj, stack: Obj) -> Option<Obj> {
    let is_there = exists(collection) && stacks(collection).contains(&stack);
    is_there.then(|| stack.get("get_Item"))?
}

pub fn set_amount(collection: Obj, stack: Obj, target: i32) -> String {
    let Some(item) = item_of(collection, stack) else {
        return t(ENTRY_GONE).to_owned();
    };
    let local = &state().local;
    let now = stack_amount(stack);
    if target == now {
        return t("Amount unchanged.").to_owned();
    }
    if target < now {
        return match remove_item(local, collection, item, now - target) {
            Ok(removed) if removed > 0 => format!("{removed}{}", t(" removed.")),
            result => failure("Removing failed: ", result, "rejected by the game"),
        };
    }
    let wanted = target - now;
    let definition = item.get("get_ItemDefinition");
    let result = match definition.filter(|&definition| is_unique(definition)) {
        Some(definition) => add_new(local, collection, definition, wanted),
        None => add_item(local, collection, item, wanted),
    };
    match result {
        Ok(added) if added > 0 => format!("{added}{}{}", t(" added"), limit(added, wanted)),
        result => failure(
            "Adding failed: ",
            result,
            "rejected by the game (storage full or stack limit?)",
        ),
    }
}

pub fn delete(collection: Obj, stack: Obj) -> String {
    let Some(item) = item_of(collection, stack) else {
        return t(ENTRY_GONE).to_owned();
    };
    match remove_item(&state().local, collection, item, stack_amount(stack)) {
        Ok(removed) if removed > 0 => format!("{}{removed}).", t("Deleted (")),
        result => failure("Deleting failed: ", result, "rejected by the game"),
    }
}

/// Finds all collections with items of these IDs. Returns them with the amount and a message that
/// calls the items `name`.
pub fn find(collections: &[Obj], ids: &HashSet<String>, name: &str) -> (HashMap<Obj, i32>, String) {
    let is_wanted = |stack: &Obj| {
        let item = stack.get("get_Item");
        let definition = item.and_then(|item| item.get("get_ItemDefinition"));
        definition.is_some_and(|definition| ids.contains(&definition.name()))
    };
    let amount = |&collection: &Obj| {
        let stacks = stacks(collection).into_iter().filter(is_wanted);
        let amount: i32 = stacks.map(stack_amount).sum();
        (amount > 0).then_some((collection, amount))
    };
    let found: HashMap<Obj, i32> = collections.iter().filter_map(amount).collect();
    let message = if found.is_empty() {
        format!("“{name}{}", t("” is not in any loaded inventory."))
    } else {
        let total: i32 = found.values().sum();
        format!(
            "“{name}{}{total}{}{}{}",
            t("” found: "),
            t(" pieces in "),
            found.len(),
            t(" inventories.")
        )
    };
    (found, message)
}

pub fn add(collection: Obj, definition: Obj, amount: i32) -> String {
    if !exists(collection) {
        return t(INVENTORY_GONE).to_owned();
    }
    match add_new(&state().local, collection, definition, amount) {
        Ok(added) if added > 0 => format!(
            "{added} × {}{}{}",
            definition.name(),
            t(" added"),
            limit(added, amount)
        ),
        result => failure(
            "Adding failed: ",
            result,
            "rejected by the game (storage full or item not allowed here?)",
        ),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn language_changes() {
        let mut watch = LanguageWatch::default();
        watch.is_outdated("en");
        watch.current = "en".to_owned();
        assert!(!watch.is_outdated("en"));
        // The new texts may still be loading.
        assert!(!watch.is_outdated("de"));
        assert!(watch.is_outdated("de"));
        watch.current = "de".to_owned();
        assert!(!watch.is_outdated("de"));
        // The language of the game is unknown for a moment.
        assert!(!watch.is_outdated(""));
        assert!(!watch.is_outdated(""));
    }
}
