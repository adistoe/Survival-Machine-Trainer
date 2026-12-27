//! What the buttons do.

use std::cell::Cell;
use std::time::Duration;

use windows_sys::Win32::UI::WindowsAndMessaging::{IDYES, MB_DEFBUTTON2, MB_ICONWARNING, MB_YESNO};

use super::options::number_text;
use super::{NOT_RESPONDING, Ui};
use crate::app::{run_on_main, run_on_main_within};
use crate::game::{blueprints, durability, inventories, zombies};
use crate::lang::t;
use crate::win::Window;

/// The settings of the world section that are no options.
pub mod key {
    use crate::game::zombies::ZombieType;

    pub const SPAWN_COUNT: &str = "SpawnCount";
    pub const TIME_MIDDLE: &str = "TimeMiddle";

    pub fn spawn(zombie: &ZombieType) -> String {
        format!("Spawn{}", zombie.key)
    }
}

/// Zombies appear a few at a time, so that the game does not stutter.
#[derive(Default)]
pub struct SpawnRun {
    left: Cell<i32>,
    done: Cell<i32>,
}

/// A whole number from 0 to 1,000,000.
fn parse_amount(text: &str) -> Option<i32> {
    const MOST: i32 = 1_000_000;
    text.trim_start()
        .parse()
        .ok()
        .filter(|amount| (0..=MOST).contains(amount))
}

fn amount_in(field: Window) -> Option<i32> {
    parse_amount(&field.text())
}

impl Ui {
    /// Runs an action on the main thread of the game and shows its result.
    pub fn run_and_show(&self, seconds: u64, action: impl FnOnce() -> String + Send) {
        let result = run_on_main_within(Duration::from_secs(seconds), action);
        self.report(result.as_deref().unwrap_or_else(|| t(NOT_RESPONDING)));
    }

    /// Like `run_and_show` for actions that change the items of the selected inventory. The event
    /// names the item, if there is one.
    fn change_items(&self, item: Option<&str>, action: impl FnOnce() -> String + Send) {
        let result = run_on_main(action);
        self.reload_stacks(true);
        let text = result.as_deref().unwrap_or_else(|| t(NOT_RESPONDING));
        self.status(text);
        match item {
            Some(item) => self.record(&format!("{item}: {text}")),
            None => self.record(text),
        }
    }

    pub fn delete_stack(&self) {
        let Some((collection, stack)) = self.selected_collection().zip(self.selected_stack())
        else {
            self.status(t("Please select an inventory and an item first."));
            return;
        };
        let name = inventories::shown_name(&stack.name, &stack.id);
        let question = format!(
            "{}{name}{}",
            t("Really delete “"),
            t("” from this inventory?")
        );
        if self.main.confirm(&question, t("Delete item")) {
            self.change_items(Some(name), || inventories::delete(collection, stack.object));
        }
    }

    pub fn set_amount(&self) {
        let Some((collection, stack)) = self.selected_collection().zip(self.selected_stack())
        else {
            self.status(t("Please select an inventory and an item first."));
            return;
        };
        let Some(amount) = amount_in(self.controls.inventories.amount) else {
            self.status(t("Please enter a number between 0 and 1,000,000."));
            return;
        };
        let name = inventories::shown_name(&stack.name, &stack.id);
        let object = stack.object;
        self.change_items(Some(name), || {
            if amount == 0 {
                inventories::delete(collection, object)
            } else {
                inventories::set_amount(collection, object, amount)
            }
        });
    }

    /// Repairs the selected item or all in the selected inventory.
    pub fn repair_items(&self, all: bool) {
        let Some(collection) = self.selected_collection() else {
            self.status(t("Please select an inventory first."));
            return;
        };
        let stack = self.selected_stack().filter(|_| !all);
        if !all && stack.is_none() {
            self.status(t("Please select an item."));
            return;
        }
        let name = stack
            .as_ref()
            .map(|stack| inventories::shown_name(&stack.name, &stack.id));
        let object = stack.as_ref().map(|stack| stack.object);
        self.change_items(name, || durability::repair(collection, object));
    }

    pub fn add_item(&self) {
        let selected = self.selected_collection().zip(self.selected_definition());
        let Some((collection, definition)) = selected else {
            self.status(t(
                "Please select an inventory on the left and an item on the right.",
            ));
            return;
        };
        let amount = amount_in(self.controls.inventories.add_amount);
        let Some(amount) = amount.filter(|&amount| amount > 0) else {
            self.status(t("Please enter an amount between 1 and 1,000,000."));
            return;
        };
        self.change_items(None, || inventories::add(collection, definition, amount));
    }

    /// Shows only inventories with the selected item type.
    pub fn find_item(&self) {
        let Some(definition) = self.selected_definition() else {
            self.status(t("Please select an item on the right."));
            return;
        };
        let collections = self.data.collections.get();
        let collections: Vec<_> = collections.iter().map(|entry| entry.object).collect();
        let timeout = Duration::from_secs(60);
        let answer = run_on_main_within(timeout, || inventories::find(&collections, definition));
        let (found, message) = match answer {
            Some((found, message)) => (Some(found).filter(|found| !found.is_empty()), message),
            None => (None, t(NOT_RESPONDING).to_owned()),
        };
        self.controls.inventories.inventory_search.set_text("");
        self.data.found.set(found);
        self.fill_collections(None, true);
        self.reload_stacks(false);
        self.status(&message);
    }

    pub fn unlock_blueprints(&self) {
        let question = "Unlock all blueprints for all players?\n\nThis cannot be undone once the game has saved. Make a copy of your save first.";
        let style = MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2;
        let title = t("Unlock all blueprints");
        if self.main.message_box(t(question), title, style) == IDYES {
            self.run_and_show(30, blueprints::unlock_all);
        }
    }

    /// The number of zombies, if it is allowed.
    pub fn spawn_count(&self) -> Option<i32> {
        amount_in(self.controls.world.spawn_count)
            .filter(|count| (1..=zombies::MAX_SPAWN).contains(count))
    }

    pub fn spawn_zombies(&self) {
        let Some(count) = self.spawn_count() else {
            self.status(t("Please enter a number of zombies between 1 and 100."));
            return;
        };
        self.stop_spawning();
        self.spawn_run.left.set(count);
        self.spawn_run.done.set(0);
    }

    pub fn stop_spawning(&self) {
        let done = self.spawn_run.done.get();
        if self.spawn_run.left.replace(0) > 0 && done > 0 {
            self.record(format!("{done}{}", t(" zombies spawned. ")).trim_end());
        }
    }

    /// Spawns the next zombies.
    pub fn spawn_step(&self) {
        const AT_ONCE: i32 = 2;
        let left = self.spawn_run.left.get();
        if left == 0 {
            return;
        }
        let types: Vec<i32> = zombies::TYPES
            .iter()
            .zip(self.controls.world.zombie_types)
            .filter(|(_, control)| control.is_checked())
            .map(|(zombie, _)| zombie.id)
            .collect();
        if types.is_empty() {
            self.stop_spawning();
            self.status(t("Please tick at least one type of zombie."));
            return;
        }
        let count = left.min(AT_ONCE);
        let spawned = run_on_main_within(Duration::from_secs(5), || zombies::spawn(count, &types));
        let (count, problem) = match spawned {
            Some(spawned) => (spawned.count, spawned.problem),
            None => (0, Some(t(NOT_RESPONDING).to_owned())),
        };
        let done = self.spawn_run.done.get() + count;
        self.spawn_run.done.set(done);
        let left = if problem.is_none() { left - count } else { 0 };
        self.spawn_run.left.set(left);
        let mut text = String::new();
        if done > 0 || problem.is_none() {
            text = format!("{done}{}", t(" zombies spawned. "));
        }
        text += &problem.unwrap_or_default();
        if left > 0 {
            self.status(&text);
        } else {
            self.report(text.trim_end());
        }
    }

    /// Resets the options and the choice of zombies; the window, its tables and the language stay as
    /// they are.
    pub fn reset_options(&self) {
        let question = t("Reset all options to their default values?");
        if !self.main.confirm(question, t("Reset all options")) {
            return;
        }
        self.stop_spawning();
        for (option, controls) in self.controls.options() {
            self.show_option(option, controls, option.id.off());
            self.settings.set(option.key, number_text(option.id.off()));
        }
        // The next update restores the values of the game.
        self.read_options();
        self.know_options();
        let world = &self.controls.world;
        for (zombie, control) in zombies::TYPES.iter().zip(world.zombie_types) {
            control.set_checked(true);
            self.settings.set_flag(&key::spawn(zombie), true);
        }
        world
            .spawn_count
            .set_text(&zombies::DEFAULT_SPAWN.to_string());
        self.settings.set(key::SPAWN_COUNT, zombies::DEFAULT_SPAWN);
        world.middle.set_checked(false);
        self.settings.set_flag(key::TIME_MIDDLE, false);
        self.redraw_heads();
        self.report(t("All options are back to their default values."));
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn amounts() {
        assert_eq!(parse_amount("0"), Some(0));
        assert_eq!(parse_amount("1000000"), Some(1_000_000));
        for text in ["", "-1", "1000001", "12x", "1.5", "99999999999"] {
            assert_eq!(parse_amount(text), None, "{text}");
        }
    }
}
