//! Reads and changes the item collections of an inventory.
//!
//! Survival Machine synchronizes inventories via Photon Fusion. The standard functions were replaced
//! by the game with "...Networked" variants that distribute the change to all players. Those are used
//! for shared inventories.
//!
//! The own inventory and chest need the "...Locally" functions: the networked variants would also
//! send the change to other players, whose game applies it to their own inventory.

use std::collections::HashSet;

use super::durability::durability_of;
use crate::unity::{Arg, Class, Error, Obj, Result, classes, scene_objects};

/// Items with a durability that are added at once.
const MAX_UNIQUE: i32 = 200;

/// The inventories of the local player.
pub(super) type LocalInventories = HashSet<Obj>;

pub(super) fn stack_amount(stack: Obj) -> i32 {
    stack.value("get_Amount").unwrap_or(0)
}

pub(super) fn stacks(collection: Obj) -> Vec<Obj> {
    collection.items_of("GetAllItemStacks")
}

pub(super) fn collections(inventory: Obj) -> Vec<Obj> {
    inventory.items_of("get_ItemCollectionsReadOnly")
}

/// Whether the collection still belongs to an active inventory. Protects against old pointers.
pub(super) fn exists(collection: Obj) -> bool {
    let Ok(classes) = classes() else {
        return false;
    };
    scene_objects(classes.inventory)
        .into_iter()
        .any(|inventory| collections(inventory).contains(&collection))
}

/// How many items of a definition are in the collection, `None` if the game does not tell.
pub(super) fn amount_of(collection: Obj, definition: Obj) -> Option<i32> {
    let types = ["ItemDefinition", "Boolean", "Boolean"];
    let method = collection.class().method_prefix("GetItemAmount", &types)?;
    let no = Arg::from(&false);
    let amount = method.call(collection, &[definition.into(), no, no]);
    Some(amount.ok()?.map_or(0, Obj::unbox))
}

/// Whether every item of this definition is an entry of its own (tools, weapons and gear).
pub(super) fn is_unique(definition: Obj) -> bool {
    definition.is("get_IsUnique")
}

fn is_local(collection: Obj, local: &LocalInventories) -> bool {
    collection
        .get("get_Inventory")
        .is_some_and(|inventory| local.contains(&inventory))
}

/// Calls a method with an item or a definition and an amount.
fn call_with_amount(
    collection: Obj,
    name: &str,
    kind: &str,
    object: Obj,
    amount: i32,
) -> Result<Option<Obj>> {
    let method = collection
        .class()
        .method_prefix(name, &[kind, "Int32"])
        .ok_or_else(|| Error::from(format!("{name}({kind}, Int32) not found")))?;
    method.call(collection, &[object.into(), (&amount).into()])
}

fn add_locally(collection: Obj, item: Obj, amount: i32) -> Result<()> {
    call_with_amount(collection, "AddItemLocally", "Item", item, amount).map(drop)
}

/// Increases the amount of an existing item. Returns the amount that was really added.
pub(super) fn add_item(
    local: &LocalInventories,
    collection: Obj,
    item: Obj,
    amount: i32,
) -> Result<i32> {
    let definition = item.get("get_ItemDefinition");
    let count = || amount_of(collection, definition?);
    let before = count();
    if is_local(collection, local) {
        add_locally(collection, item, amount)?;
    } else {
        call_with_amount(collection, "AddItemNetworked", "Item", item, amount)?;
    }
    let after = count();
    Ok(before
        .zip(after)
        .map_or(amount, |(before, after)| after - before))
}

/// Returns the amount that was really removed.
pub(super) fn remove_item(
    local: &LocalInventories,
    collection: Obj,
    item: Obj,
    amount: i32,
) -> Result<i32> {
    let name = if is_local(collection, local) {
        "RemoveItemLocally"
    } else {
        "RemoveItemNetworked"
    };
    let Some(info) = call_with_amount(collection, name, "Item", item, amount)? else {
        return Ok(0);
    };
    let Some(get_amount) = classes()?.item_info.method("get_Amount", 0) else {
        return Ok(0);
    };
    let removed = get_amount.call(info.data(), &[])?;
    Ok(removed.map_or(0, Obj::unbox))
}

/// Adds new items of a definition. Returns the amount that was really added.
pub(super) fn add_new(
    local: &LocalInventories,
    collection: Obj,
    definition: Obj,
    amount: i32,
) -> Result<i32> {
    if is_local(collection, local) {
        add_new_locally(collection, definition, amount)
    } else if is_unique(definition) {
        add_new_unique(collection, definition, amount)
    } else {
        add_new_stack(collection, definition, amount)
    }
}

fn create_item(definition: Obj) -> Result<Obj> {
    let create = classes()?
        .manager
        .and_then(|manager| manager.method_prefix("CreateItem", &["ItemDefinition"]))
        .ok_or("CreateItem not found")?;
    let item = create.call_prefix(Arg::NULL, &[definition.into()])?;
    Ok(item.ok_or("CreateItem returned nothing")?)
}

fn add_new_locally(collection: Obj, definition: Obj, amount: i32) -> Result<i32> {
    let before = amount_of(collection, definition);
    let (times, each) = if is_unique(definition) {
        (amount.min(MAX_UNIQUE), 1)
    } else {
        (1, amount)
    };
    let result =
        (0..times).try_for_each(|_| add_locally(collection, create_item(definition)?, each));
    let after = amount_of(collection, definition);
    match before.zip(after) {
        Some((before, after)) if after > before => Ok(after - before),
        _ => result.map(|()| 0),
    }
}

fn add_new_stack(collection: Obj, definition: Obj, amount: i32) -> Result<i32> {
    const CREATE: &str = "CreateNewStackItemNetworked";
    let before = amount_of(collection, definition);
    let added = || {
        let after = amount_of(collection, definition);
        before
            .zip(after)
            .map_or(0, |(before, after)| after - before)
    };
    let add = "AddItemNetworked";
    let mut result = call_with_amount(collection, add, "ItemDefinition", definition, amount);
    if result.is_ok() && added() > 0 {
        return Ok(added());
    }
    let types = ["ItemDefinition", "Int32", "Boolean"];
    if let Some(method) = collection.class().method_prefix(CREATE, &types) {
        let args = [definition.into(), (&amount).into(), (&true).into()];
        result = method.call(collection, &args);
        if result.is_ok() && before.is_some() {
            return Ok(added().max(0));
        }
    }
    result?;
    Err("rejected by the game (storage full?)".into())
}

/// Creates unique items one by one.
fn add_new_unique(collection: Obj, definition: Obj, amount: i32) -> Result<i32> {
    const CREATE: &str = "CreateNewUniqueItemNetworked";
    let before = amount_of(collection, definition);
    let types = ["ItemDefinition", "Single", "Boolean"];
    let create = collection.class().method_prefix(CREATE, &types);
    let create = create.ok_or_else(|| Error::from(format!("{CREATE} not found")))?;
    let durability = default_durability(definition);
    let count = amount.min(MAX_UNIQUE);
    let result = (1..=count).try_for_each(|number| {
        // One message for all
        let notify = number == count;
        let args = [definition.into(), (&durability).into(), (&notify).into()];
        create.call(collection, &args).map(drop)
    });
    let added = before
        .zip(amount_of(collection, definition))
        .map_or(count, |(before, after)| after - before);
    if added > 0 {
        Ok(added)
    } else {
        result.map(|()| added)
    }
}

fn default_durability(definition: Obj) -> f32 {
    definition
        .get("get_DefaultItem")
        .and_then(durability_of)
        .filter(|&durability| durability > 0.0)
        .unwrap_or(100.0)
}

pub(super) fn notify_changed(collection: Obj) {
    const UPDATE: &str = "CallOnItemCollectionUpdate";
    if let Some(method) = collection.class().method(UPDATE, 0) {
        // An exception is already in the log.
        let _ = method.call(collection, &[]);
    }
}

/// The item definitions that are loaded.
pub(super) fn all_definitions(class: Class) -> Vec<Obj> {
    crate::unity::all_loaded(class).unwrap_or_else(|| scene_objects(class))
}
