//! What happens when a control of the window is used.

use windows_sys::Win32::UI::WindowsAndMessaging::{
    BN_CLICKED, CBN_SELCHANGE, EN_CHANGE, EN_KILLFOCUS, IDCANCEL, IDOK,
};

use super::Ui;
use super::actions::key;
use super::controls::{OptionControls, id};
use super::layout::Section;
use super::options::{Kind, OptionInfo, number_text};
use crate::app::request_reload;
use crate::game::options::Id;
use crate::game::time_of_day::{self, Part};
use crate::game::weather::Weather;
use crate::game::{self, diagnostics, player, zombies};
use crate::lang::t;

const OK: u16 = IDOK as u16;
const CANCEL: u16 = IDCANCEL as u16;

impl Ui {
    pub fn on_command(&self, id: u16, code: u32) {
        if self.options.is_filling.get() {
            return;
        }
        let _busy = self.busy();
        let option = self
            .controls
            .options()
            .find(|(option, _)| id == id::OPTION + option.id as u16);
        if let Some((option, controls)) = option {
            self.on_option(option, controls, code);
            return;
        }
        let zombie = id
            .checked_sub(id::ZOMBIE)
            .and_then(|index| zombies::TYPES.get(usize::from(index)));
        if let Some(zombie) = zombie {
            if code == BN_CLICKED {
                let control = self.controls.world.zombie_types[usize::from(id - id::ZOMBIE)];
                let key = key::spawn(zombie);
                self.settings.set_flag(&key, control.is_checked());
            }
            return;
        }
        match id {
            id::REFRESH => self.refresh(),
            id::RELOAD => {
                self.status(t("Reloading editor …"));
                request_reload();
            }
            id::DIAGNOSTICS => {
                self.status(t("Running diagnostics …"));
                self.run_and_show(120, diagnostics::write);
            }
            id::LANGUAGE if code == CBN_SELCHANGE => self.choose_language(),
            id::RESET => self.reset_options(),
            id::SECTION_PLAYER => self.toggle_section(Section::Player),
            id::SECTION_WORLD => self.toggle_section(Section::World),
            id::SECTION_ACTIVITY => self.toggle_section(Section::Activity),
            OK => self.on_enter(),
            CANCEL => self.on_escape(),
            _ => self.on_inventory_command(id, code),
        }
    }

    fn on_inventory_command(&self, id: u16, code: u32) {
        match id {
            id::CLEAR_INVENTORY_SEARCH => self.controls.inventories.inventory_search.clear(),
            id::CLEAR_ITEM_SEARCH => self.controls.inventories.item_search.clear(),
            id::CLEAR_CATALOG_SEARCH => self.controls.inventories.catalog_search.clear(),
            id::ITEM_SEARCH if code == EN_CHANGE => {
                self.controls.inventories.item_search.update_cross();
                self.on_item_search();
            }
            id::INVENTORY_SEARCH if code == EN_CHANGE => {
                self.controls.inventories.inventory_search.update_cross();
                self.fill_collections(None, true);
                self.reload_stacks(false);
            }
            id::CATALOG_SEARCH if code == EN_CHANGE => {
                self.controls.inventories.catalog_search.update_cross();
                self.fill_catalog(self.selected_id().as_deref(), true);
            }
            id::SET_AMOUNT => self.set_amount(),
            id::DELETE => self.delete_stack(),
            id::REPAIR => self.repair_items(false),
            id::REPAIR_ALL => self.repair_items(true),
            id::ADD => self.add_item(),
            id::FIND => self.find_item(),
            _ => self.on_section_command(id, code),
        }
    }

    /// The two sections, without their options.
    fn on_section_command(&self, id: u16, code: u32) {
        let middle = self.controls.world.middle;
        match id {
            id::TELEPORT => self.run_and_show(15, player::teleport),
            id::BLUEPRINTS => self.unlock_blueprints(),
            id::REPAIR_MACHINE => self.run_and_show(30, game::repair_machine),
            id::KILL_ALL => {
                let headshots = self.options.values.with(|v| v.is_on(Id::Headshots));
                self.run_and_show(30, move || zombies::kill_all(headshots));
            }
            id::SPAWN => self.spawn_zombies(),
            id::SPAWN_COUNT if code == EN_CHANGE => {
                if let Some(count) = self.spawn_count() {
                    self.settings.set(key::SPAWN_COUNT, count);
                }
            }
            id::DAY => self.set_time(Part::Day),
            id::DUSK => self.set_time(Part::Dusk),
            id::NIGHT => self.set_time(Part::Night),
            id::MIDDLE if code == BN_CLICKED => {
                self.settings
                    .set_flag(key::TIME_MIDDLE, middle.is_checked());
            }
            _ => {}
        }
    }

    fn set_time(&self, part: Part) {
        let middle = self.controls.world.middle.is_checked();
        self.run_and_show(5, move || time_of_day::set_time(part, middle));
    }

    fn on_option(&self, option: &OptionInfo, controls: &OptionControls, code: u32) {
        let is_change = match option.kind {
            Kind::Check => code == BN_CLICKED,
            Kind::Number { .. } => code == EN_CHANGE || code == EN_KILLFOCUS,
            Kind::Weather => code == CBN_SELCHANGE,
        };
        if !is_change {
            return;
        }
        let chosen = || self.options.values.with(|values| values.get(option.id));
        let is_blizzard = option.id == Id::Weather
            && self.option_value(option, controls) == Weather::Blizzard as usize as f64;
        if is_blizzard && self.options.guest.get().is_some() {
            self.show_option(option, controls, chosen());
            self.status(t("Only the host can start a blizzard."));
            return;
        }
        self.read_options();
        if code == EN_KILLFOCUS {
            self.show_option(option, controls, chosen());
        }
        // At once, the game can end at any time.
        self.settings.set(option.key, number_text(chosen()));
        // Not every digit that is typed
        if code != EN_CHANGE {
            self.record_option(option);
        }
        self.redraw_heads();
    }

    /// Enter in an amount field
    fn on_enter(&self) {
        if !self.is_ready() {
            return;
        }
        let inventories = &self.controls.inventories;
        if inventories.amount.has_focus() {
            self.set_amount();
        } else if inventories.add_amount.has_focus() {
            self.add_item();
        } else if self.controls.world.spawn_count.has_focus() {
            self.spawn_zombies();
        }
    }

    /// Esc in a search field. The table follows, because its text changes.
    fn on_escape(&self) {
        let inventories = &self.controls.inventories;
        for search in inventories.searches() {
            if search.has_focus() {
                search.set_text("");
            }
        }
    }
}
