//! The fields of the options and their values.

use std::cell::Cell;
use std::time::Duration;

use super::Ui;
use super::controls::OptionControls;
use super::pages::Section;
use super::state::State;
use crate::app::run_on_main_within;
use crate::game::options::{self, Id, Values};
use crate::game::potions::Available;
use crate::game::weather::Weather;
use crate::lang::t;
use crate::win::Combo;

pub enum Kind {
    Check,
    Number {
        min: f64,
        max: f64,
        unit: &'static str,
    },
    /// The kinds of weather
    Weather,
}

pub struct OptionInfo {
    pub id: Id,
    pub section: Section,
    /// Name in the settings
    pub key: &'static str,
    pub label: &'static str,
    pub kind: Kind,
}

impl OptionInfo {
    /// Whether the number multiplies a value of the game.
    pub fn is_factor(&self) -> bool {
        self.label.ends_with('×')
    }

    /// What minus and plus change.
    fn step(&self) -> f64 {
        match self.id {
            Id::Gear1 | Id::Gear2 | Id::Gear3 => 0.1,
            Id::Jumps | Id::DamageDealt | Id::Heat => 1.0,
            Id::DamageTaken | Id::Fuel => 10.0,
            _ => 0.5,
        }
    }

    /// The value after a click on plus or minus.
    pub fn stepped(&self, value: f64, is_up: bool) -> f64 {
        let (min, max) = self.limits();
        let step = if is_up { self.step() } else { -self.step() };
        // Without the small errors that add up
        (((value + step) * 100.0).round() / 100.0).clamp(min, max)
    }

    fn limits(&self) -> (f64, f64) {
        match self.kind {
            Kind::Check => (0.0, 1.0),
            Kind::Number { min, max, .. } => (min, max),
            Kind::Weather => (0.0, (Weather::ALL.len() - 1) as f64),
        }
    }

    /// The value from the settings.
    pub fn saved_value(&self, text: &str) -> f64 {
        if text.is_empty() {
            return self.id.off();
        }
        let (min, max) = self.limits();
        parse_number(text).unwrap_or(0.0).clamp(min, max)
    }

    /// The value of a text that the player has entered.
    fn entered_value(&self, text: &str) -> f64 {
        let (min, max) = self.limits();
        let value = parse_number(text).map_or(self.id.off(), |value| value.clamp(min, max));
        if self.id == Id::Jumps {
            value.floor()
        } else {
            value
        }
    }
}

const fn check(id: Id, section: Section, key: &'static str, label: &'static str) -> OptionInfo {
    OptionInfo {
        id,
        section,
        key,
        label,
        kind: Kind::Check,
    }
}

const fn number(
    id: Id,
    section: Section,
    key: &'static str,
    label: &'static str,
    (min, max): (f64, f64),
    unit: &'static str,
) -> OptionInfo {
    OptionInfo {
        id,
        section,
        key,
        label,
        kind: Kind::Number { min, max, unit },
    }
}

/// All options in the order of the window.
#[rustfmt::skip]
pub static OPTIONS: [OptionInfo; Id::COUNT] = {
    use Section::{Condition, Drive, Health, Movement, Nearby, Weapons, World};
    [
        check(Id::God, Health, "GodMode", "God mode"),
        check(Id::Invisible, Health, "Invisible", "Invisible to enemies"),
        check(Id::NoWear, Weapons, "NoWear", "Tools and weapons do not wear out"),
        check(Id::InstantReload, Weapons, "InstantReload", "Instant reload"),
        check(Id::Stamina, Health, "Stamina", "Unlimited stamina"),
        check(Id::Headshots, Weapons, "Headshots", "Kills count as headshots"),
        number(Id::JumpHeight, Movement, "JumpHeight", "Jump height ×", (1.0, 20.0), ""),
        number(Id::Jumps, Movement, "Jumps", "Jumps in a row", (1.0, 99.0), ""),
        number(Id::Speed, Movement, "MoveSpeed", "Movement speed ×", (1.0, 10.0), ""),
        number(Id::Glide, Movement, "GliderSpeed", "Glider speed ×", (1.0, 10.0), ""),
        number(Id::DamageDealt, Weapons, "DamageDealt", "Damage dealt ×", (1.0, 1000.0), ""),
        number(Id::DamageTaken, Health, "DamageTaken", "Damage taken", (0.0, 100.0), "%"),
        number(Id::ReloadSpeed, Weapons, "ReloadSpeed", "Reload speed ×", (1.0, 20.0), ""),
        check(Id::ProtectMachine, Condition, "ProtectMachine", "No damage from attacks"),
        check(Id::NoMachineWear, Condition, "NoMachineWear", "Core components do not wear out"),
        check(Id::FreezeTime, World, "FreezeTime", "Freeze time"),
        check(Id::Calm, Nearby, "NoNewZombies", "No new zombies"),
        OptionInfo {
            id: Id::Weather,
            section: World,
            key: "Weather",
            label: "Weather:",
            kind: Kind::Weather,
        },
        number(Id::Gear1, Drive, "MachineSpeed1", "Gear 1 speed ×", (0.1, 5.0), ""),
        number(Id::Gear2, Drive, "MachineSpeed2", "Gear 2 speed ×", (0.1, 5.0), ""),
        number(Id::Gear3, Drive, "MachineSpeed3", "Gear 3 speed ×", (0.1, 5.0), ""),
        number(Id::Fuel, Drive, "FuelConsumption", "Fuel consumption", (0.0, 100.0), "%"),
        number(Id::Heat, Drive, "HeaterRadius", "Heater radius ×", (1.0, 50.0), ""),
    ]
};

pub struct OptionState {
    /// The chosen values
    pub values: State<Values>,
    /// What a guest can do with the effects of potions, `None` for the host
    pub guest: Cell<Option<Available>>,
    /// An option is or was active, so the game needs an update.
    pub is_running: Cell<bool>,
    /// A field is being set by code.
    pub is_filling: Cell<bool>,
}

impl Default for OptionState {
    fn default() -> Self {
        Self {
            values: State::new(Values::OFF),
            guest: Cell::new(None),
            is_running: Cell::new(false),
            is_filling: Cell::new(false),
        }
    }
}

/// Whether an option does nothing for a guest.
pub fn is_host_only(id: Id, potions: Available) -> bool {
    match id {
        Id::God => !potions.god,
        Id::Invisible => !potions.invisible,
        Id::DamageTaken
        | Id::ProtectMachine
        | Id::NoMachineWear
        | Id::Gear1
        | Id::Gear2
        | Id::Gear3
        | Id::FreezeTime
        | Id::Calm
        | Id::Fuel
        | Id::Heat => true,
        _ => false,
    }
}

/// Values in use: what only the host can change stays off for others, but keeps its setting.
fn active_values(chosen: &Values, guest: Option<Available>) -> Values {
    let mut values = chosen.clone();
    let Some(potions) = guest else {
        return values;
    };
    values.is_guest = true;
    for option in &OPTIONS {
        if is_host_only(option.id, potions) {
            values.set(option.id, option.id.off());
        }
    }
    if values.weather() == Weather::Blizzard {
        values.set(Id::Weather, Id::Weather.off());
    }
    values
}

/// Reads the number at the start of a text.
fn parse_number(text: &str) -> Option<f64> {
    let text = text.trim_start().replace(',', ".");
    (1..=text.len())
        .rev()
        .find_map(|end| text.get(..end)?.parse().ok())
        .filter(|number: &f64| number.is_finite())
}

/// The number with at most two decimals.
pub fn number_text(value: f64) -> String {
    ((value * 100.0).round() / 100.0).to_string()
}

impl Ui {
    pub fn active_values(&self) -> Values {
        self.options
            .values
            .with(|values| active_values(values, self.options.guest.get()))
    }

    pub fn option_value(&self, option: &OptionInfo, controls: &OptionControls) -> f64 {
        let field = controls.field;
        match option.kind {
            Kind::Check => f64::from(u8::from(field.is_checked())),
            Kind::Number { .. } => option.entered_value(&field.text()),
            Kind::Weather => Combo(field).selected().unwrap_or(0) as f64,
        }
    }

    pub fn show_option(&self, option: &OptionInfo, controls: &OptionControls, value: f64) {
        self.options.is_filling.set(true);
        controls.show(option, value);
        self.options.is_filling.set(false);
    }

    /// Takes over the values of all fields.
    pub fn read_options(&self) {
        let mut values = Values::OFF;
        for (option, controls) in self.controls.options() {
            values.set(option.id, self.option_value(option, controls));
            if values.is_on(option.id) {
                self.options.is_running.set(true);
            }
        }
        self.options.values.set(values);
    }

    /// Applies the options in the game.
    pub fn update_options(&self) {
        const TIMEOUT: Duration = Duration::from_secs(1);
        if !self.options.is_running.get() {
            return;
        }
        let values = self.active_values();
        if OPTIONS.iter().any(|option| values.is_on(option.id)) {
            run_on_main_within(TIMEOUT, || options::update(&values));
        } else if run_on_main_within(TIMEOUT, options::switch_off).is_some() {
            self.options.is_running.set(false);
        }
    }

    /// The English names of the kinds of weather.
    pub fn weather_names(&self) -> [&'static str; 4] {
        let blizzard = if self.options.guest.get().is_some() {
            "Always blizzard (host only)"
        } else {
            "Always blizzard"
        };
        ["As in game", "Always clear", "Always rain", blizzard]
    }

    pub fn fill_weather(&self) {
        let names = self.weather_names();
        for (option, controls) in self.controls.options() {
            if matches!(option.kind, Kind::Weather) {
                let combo = Combo(controls.field);
                combo.fill(names.map(t), combo.selected().unwrap_or(0));
            }
        }
    }

    /// Draws everything again that shows a summary.
    pub fn redraw_heads(&self) {
        for control in self.controls.heads.iter().chain(&self.controls.title.nav) {
            control.invalidate();
        }
    }
}

#[cfg(test)]
mod tests {
    use std::collections::HashSet;

    use super::*;

    fn option(id: Id) -> &'static OptionInfo {
        OPTIONS.iter().find(|option| option.id == id).unwrap()
    }

    #[test]
    fn table() {
        let ids: HashSet<Id> = OPTIONS.iter().map(|option| option.id).collect();
        let keys: HashSet<&str> = OPTIONS.iter().map(|option| option.key).collect();
        assert_eq!(ids.len(), Id::COUNT);
        assert_eq!(keys.len(), Id::COUNT);
        for option in &OPTIONS {
            // The value of the game must be possible.
            let (min, max) = option.limits();
            let off = option.id.off();
            assert!(min < max && min <= off && off <= max, "{}", option.key);
        }
    }

    #[test]
    fn entered_numbers() {
        let entered = |id, text| option(id).entered_value(text);
        assert_eq!(entered(Id::Speed, "2.5"), 2.5);
        assert_eq!(entered(Id::Speed, "2,5"), 2.5);
        assert_eq!(entered(Id::Speed, "2x"), 2.0);
        assert_eq!(entered(Id::Speed, "99"), 10.0);
        assert_eq!(entered(Id::Speed, "-1"), 1.0);
        assert_eq!(entered(Id::Jumps, "2.9"), 2.0);
        assert_eq!(entered(Id::DamageTaken, ""), 100.0);
        assert_eq!(entered(Id::DamageTaken, "abc"), 100.0);
        assert_eq!(entered(Id::DamageTaken, "0"), 0.0);
    }

    #[test]
    fn minus_and_plus() {
        let stepped = |id, value, is_up| option(id).stepped(value, is_up);
        assert_eq!(stepped(Id::Speed, 1.0, true), 1.5);
        assert_eq!(stepped(Id::Speed, 1.0, false), 1.0);
        assert_eq!(stepped(Id::Gear1, 0.2, true), 0.3);
        assert_eq!(stepped(Id::Gear1, 5.0, true), 5.0);
        assert_eq!(stepped(Id::Fuel, 5.0, false), 0.0);
        assert_eq!(stepped(Id::Jumps, 2.0, true), 3.0);
    }

    #[test]
    fn saved_numbers() {
        let saved = |id, text| option(id).saved_value(text);
        assert_eq!(saved(Id::DamageTaken, ""), 100.0);
        assert_eq!(saved(Id::God, "7"), 1.0);
        assert_eq!(saved(Id::Weather, "9"), 3.0);
        assert_eq!(saved(Id::Speed, "nonsense"), 1.0);
    }

    #[test]
    fn shown_numbers() {
        assert_eq!(number_text(1.0), "1");
        assert_eq!(number_text(1.5), "1.5");
        assert_eq!(number_text(0.126), "0.13");
        assert_eq!(number_text(1000.0), "1000");
    }

    #[test]
    fn host_uses_everything() {
        let mut chosen = Values::OFF;
        chosen.set(Id::FreezeTime, 1.0);
        chosen.set(Id::Weather, 3.0);
        let values = active_values(&chosen, None);
        assert_eq!(values, chosen);
        assert_eq!(values.weather(), Weather::Blizzard);
    }

    #[test]
    fn guests_cannot_use_everything() {
        let mut chosen = Values::OFF;
        for id in [Id::God, Id::Invisible, Id::Speed, Id::FreezeTime, Id::Fuel] {
            chosen.set(id, 2.0);
        }
        chosen.set(Id::Weather, 3.0);
        let guest = Some(Available {
            god: true,
            invisible: false,
        });
        let values = active_values(&chosen, guest);
        assert!(values.is_guest);
        assert!(values.is_on(Id::God) && values.is_on(Id::Speed));
        for id in [Id::Invisible, Id::FreezeTime, Id::Fuel, Id::Weather] {
            assert!(!values.is_on(id), "{id:?}");
        }
        // The setting is kept.
        assert!(chosen.is_on(Id::FreezeTime));
        chosen.set(Id::Weather, 2.0);
        assert_eq!(active_values(&chosen, guest).weather(), Weather::Rain);
    }
}
