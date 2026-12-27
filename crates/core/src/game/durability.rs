//! Durability and repair of items.
//!
//! The game stores the condition of unique items as "Durability".

use std::sync::atomic::{AtomicU32, Ordering};

use super::item_collections::{exists, is_unique, notify_changed, stacks};
use crate::lang::t;
use crate::log;
use crate::unity::{Arg, Obj, Result, classes};

pub(super) fn durability_of(item: Obj) -> Option<f32> {
    let inventory = classes().ok()?.inventory;
    let method = inventory.method_prefix("GetDurability", &["Item"])?;
    let durability = method.call(Arg::NULL, &[item.into()]).ok()??;
    Some(durability.unbox())
}

fn attributes(object: Obj) -> Vec<Obj> {
    object.items_of("GetAttributeList")
}

fn attribute_name(attribute: Obj) -> String {
    attribute.text_of("get_Name")
}

fn attribute_value(attribute: Obj) -> Option<Obj> {
    attribute.get("GetValueAsObject")
}

fn number(value: Obj) -> Option<f32> {
    match value.class().name() {
        "Single" => Some(value.unbox()),
        "Int32" => Some(value.unbox::<i32>() as f32),
        "UInt32" => Some(value.unbox::<u32>() as f32),
        "Double" => Some(value.unbox::<f64>() as f32),
        _ => None,
    }
}

fn log_attributes(item: Obj, label: &str) {
    let mut text = String::new();
    for attribute in attributes(item) {
        let value = attribute_value(attribute);
        let shown = value.map_or_else(
            || "null".to_owned(),
            |value| match number(value) {
                Some(number) => number.to_string(),
                None => format!("<{}>", value.class().name()),
            },
        );
        text += &format!("{}={shown}; ", attribute_name(attribute));
    }
    log!("Attributes {label}: {text}");
}

/// The maximum durability, every item has its own. It is an attribute like "MaxDurability" on the
/// item or its definition, otherwise the durability of a fresh instance.
pub(super) fn max_durability(item: Obj, definition: Obj) -> Option<f32> {
    let is_max = |attribute: &Obj| {
        let name = attribute_name(*attribute).to_ascii_lowercase();
        name.contains("max") && (name.contains("durab") || name.contains("health"))
    };
    [item, definition]
        .into_iter()
        .flat_map(attributes)
        .filter(is_max)
        .filter_map(|attribute| number(attribute_value(attribute)?))
        .find(|&max| max > 0.0)
        .or_else(|| durability_of(definition.get("get_DefaultItem")?))
        .filter(|&max| max > 0.0)
}

fn has_durability(item: Obj, value: f32) -> bool {
    durability_of(item).is_some_and(|now| now >= value - 0.001)
}

fn set_by_game(item: Obj, value: f32) -> bool {
    let method = classes().ok().and_then(|classes| {
        classes
            .inventory
            .method_prefix("SetDurability", &["Item", "Single"])
    });
    method.is_some_and(|method| {
        // An exception is already in the log.
        let _ = method.call(Arg::NULL, &[item.into(), (&value).into()]);
        has_durability(item, value)
    })
}

/// Writes the "Durability" attribute of the item directly.
fn set_attribute(item: Obj, value: f32) -> bool {
    let attribute = attributes(item)
        .into_iter()
        .find(|&attribute| attribute_name(attribute).eq_ignore_ascii_case("durability"));
    if let Some(attribute) = attribute {
        let class = attribute.class();
        let setter = ["SetOverrideValue", "SetValue"]
            .into_iter()
            .find_map(|name| class.method_prefix(name, &["Single"]));
        if let Some(setter) = setter {
            // Exceptions are already in the log.
            let _ = setter.call_prefix(attribute, &[(&value).into()]);
            let _ = item.call("ReevaluateAttributes", &[]);
        } else {
            log!("Repair: no setter on attribute {}", class.full_name());
        }
    }
    has_durability(item, value)
}

/// Returns whether the item needed a repair.
fn repair_item(item: Obj, definition: Obj) -> Result<bool> {
    static LOGGED: AtomicU32 = AtomicU32::new(0);
    let now = durability_of(item);
    let max = max_durability(item, definition);
    if LOGGED.fetch_add(1, Ordering::Relaxed) < 3 {
        log_attributes(item, &definition.name());
        log!(
            "Durability {} / maximum {}",
            now.unwrap_or(-1.0),
            max.unwrap_or(-1.0)
        );
    }
    let max = max.ok_or("maximum durability of this item is unknown (see SMTrainer.log)")?;
    if now.is_none_or(|now| now < 0.0 || now >= max) {
        return Ok(false);
    }
    if set_by_game(item, max) || set_attribute(item, max) {
        return Ok(true);
    }
    log!(
        "Repair: durability still {} after both attempts",
        durability_of(item).unwrap_or(-1.0)
    );
    Err("the game did not accept the new durability (see SMTrainer.log)".into())
}

/// Repairs an entry of the collection, or all of them.
pub fn repair(collection: Obj, stack: Option<Obj>) -> String {
    if !exists(collection) {
        return t("This inventory no longer exists. Please click “Refresh”.").to_owned();
    }
    let (mut candidates, mut repaired) = (0, 0);
    let mut problem = None;
    for entry in stacks(collection) {
        if stack.is_some_and(|stack| stack != entry) {
            continue;
        }
        let item = entry.get("get_Item");
        let definition = item.and_then(|item| item.get("get_ItemDefinition"));
        let Some((item, definition)) = item.zip(definition) else {
            continue;
        };
        if !is_unique(definition) {
            continue;
        }
        candidates += 1;
        match repair_item(item, definition) {
            Ok(is_repaired) => repaired += i32::from(is_repaired),
            Err(error) => problem = Some(error),
        }
    }
    if repaired > 0 {
        notify_changed(collection);
        return format!("{repaired}{}", t(" item(s) repaired."));
    }
    if stack.is_some() && candidates == 0 {
        return t("This item has no durability (only tools, weapons and gear do).").to_owned();
    }
    match problem {
        Some(error) => format!("{}{error}", t("Repair failed: ")),
        None => t("Nothing to repair, everything is already in perfect condition.").to_owned(),
    }
}
