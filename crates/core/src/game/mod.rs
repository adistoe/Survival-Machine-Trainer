//! Everything the trainer does in the game. The functions here run on its main thread.

pub mod blueprints;
pub mod diagnostics;
pub mod durability;
pub mod inventories;
mod item_collections;
mod item_names;
mod localization;
mod machine;
pub mod options;
pub mod player;
mod player_options;
pub mod potions;
pub mod time_of_day;
mod tweaks;
mod weapons;
pub mod weather;
pub mod zombies;

pub use localization::Language;
pub use machine::repair as repair_machine;

use crate::unity::Obj;

/// The class of the save, there is one object per player.
const PLAYER_CLASS: &str = "SavePlayerData";

/// A number of a health component, -1 if it is unknown.
fn health_value(health: Option<Obj>, getter: &str) -> f32 {
    health
        .and_then(|health| health.value(getter))
        .unwrap_or(-1.0)
}
