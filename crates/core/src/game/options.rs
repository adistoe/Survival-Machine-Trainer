//! Player and world options.
//!
//! All of them work at runtime only: nothing is written to the save, and `switch_off` puts
//! everything back.

use std::sync::{LazyLock, MutexGuard};
use std::time::{Duration, Instant};

use super::machine::Machine;
use super::player::Player;
use super::player_options::PlayerOptions;
use super::potions::Potions;
use super::time_of_day::Clock;
use super::tweaks::Tweaks;
use super::weapons::Weapons;
use super::weather::{Weather, WeatherOption};
use super::zombies::Calm;
use crate::sync::Shared;
use crate::unity::classes;

#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
pub enum Id {
    God,
    Invisible,
    NoWear,
    InstantReload,
    Stamina,
    Headshots,
    JumpHeight,
    Jumps,
    Speed,
    Glide,
    DamageDealt,
    DamageTaken,
    ReloadSpeed,
    ProtectMachine,
    NoMachineWear,
    Gear1,
    Gear2,
    Gear3,
    FreezeTime,
    Calm,
    Weather,
    Fuel,
    Heat,
}

impl Id {
    pub const COUNT: usize = Self::Heat as usize + 1;

    /// The value with which the option changes nothing.
    pub fn off(self) -> f64 {
        match self {
            Self::DamageTaken | Self::Fuel => 100.0,
            Self::JumpHeight
            | Self::Jumps
            | Self::Speed
            | Self::Glide
            | Self::DamageDealt
            | Self::ReloadSpeed
            | Self::Gear1
            | Self::Gear2
            | Self::Gear3
            | Self::Heat => 1.0,
            _ => 0.0,
        }
    }
}

/// The values of all options.
#[derive(Clone, Debug, PartialEq)]
pub struct Values {
    values: [Option<f64>; Id::COUNT],
    /// Playing in the game of someone else
    pub is_guest: bool,
}

impl Values {
    pub const OFF: Self = Self {
        values: [None; Id::COUNT],
        is_guest: false,
    };

    pub fn get(&self, id: Id) -> f64 {
        self.values[id as usize].unwrap_or(id.off())
    }

    pub fn set(&mut self, id: Id, value: f64) {
        self.values[id as usize] = Some(value);
    }

    pub fn is_on(&self, id: Id) -> bool {
        self.get(id) != id.off()
    }

    pub fn weather(&self) -> Weather {
        Weather::from_index(self.get(Id::Weather) as usize)
    }
}

/// What is known about the running game and changed in it.
#[derive(Default)]
pub(super) struct Game {
    pub tweaks: Tweaks,
    pub player: Player,
    pub potions: Potions,
    pub clock: Clock,
    player_options: PlayerOptions,
    weapons: Weapons,
    machine: Machine,
    calm: Calm,
    weather: WeatherOption,
    slow_update: Option<Instant>,
}

/// Only the main thread uses this state, so the game can be called while it is locked.
pub(super) fn game() -> MutexGuard<'static, Game> {
    static GAME: LazyLock<Shared<Game>> = LazyLock::new(Shared::default);
    GAME.lock()
}

/// Applies the options. The window calls this several times per second.
pub fn update(values: &Values) {
    if classes().is_ok() {
        game().update(values);
    }
}

/// Puts everything back to the values of the game.
pub fn switch_off() {
    if classes().is_ok() {
        game().switch_off();
    }
}

impl Game {
    fn update(&mut self, values: &Values) {
        const SLOW: Duration = Duration::from_secs(1);
        let on = |id| values.is_on(id);
        let is_slow = self.slow_update.is_none_or(|last| last.elapsed() >= SLOW);

        self.player_options
            .update_health(&mut self.player, &mut self.potions, values);
        if on(Id::Stamina) {
            self.player_options.update_stamina(&mut self.player);
        }
        if on(Id::InstantReload) || on(Id::ReloadSpeed) {
            self.weapons.update_reload(&mut self.player, values);
        }
        if on(Id::Fuel) {
            self.machine.update_fuel(values.get(Id::Fuel) / 100.0);
        } else {
            self.machine.forget_fuel();
        }
        if on(Id::FreezeTime) {
            self.clock.freeze();
        } else {
            self.clock.unfreeze();
        }
        if is_slow {
            self.slow_update = Some(Instant::now());
            self.update_slowly(values);
        }
        let weather = values.weather();
        if (is_slow || self.weather.is_new(weather))
            && (weather != Weather::Game || self.weather.is_active())
        {
            self.weather.update(weather);
        }
    }

    fn update_slowly(&mut self, values: &Values) {
        let on = |id| values.is_on(id);
        let Self { tweaks, player, .. } = self;
        self.player_options.update_jump(player, tweaks, values);
        self.player_options.update_speed(player, values);
        self.player_options.update_glider(player, tweaks, values);
        self.player_options.update_modifiers(player, values);
        if on(Id::Headshots) || self.weapons.has_headshots() {
            self.weapons
                .update_headshots(player, tweaks, on(Id::Headshots));
        }
        if on(Id::ProtectMachine) || on(Id::NoMachineWear) || self.machine.is_protected() {
            self.machine
                .update_parts(tweaks, on(Id::ProtectMachine), on(Id::NoMachineWear));
        }
        if on(Id::Heat) || self.machine.has_heaters() {
            self.machine.update_heaters(tweaks, values.get(Id::Heat));
        }
        if on(Id::Gear1) || on(Id::Gear2) || on(Id::Gear3) || self.machine.has_drive() {
            self.machine.update_gears(tweaks, values);
        }
        if on(Id::Calm) || self.calm.is_active() {
            self.calm.update(tweaks, &mut self.clock, on(Id::Calm));
        }
    }

    fn switch_off(&mut self) {
        let off = &Values::OFF;
        let Self { tweaks, player, .. } = self;
        self.player_options
            .update_health(player, &mut self.potions, off);
        if !tweaks.is_empty() {
            self.player_options.update_jump(player, tweaks, off);
        }
        self.player_options.update_speed(player, off);
        self.player_options.update_glider(player, tweaks, off);
        if self.player_options.has_modifiers() {
            self.player_options.update_modifiers(player, off);
        }
        if self.weapons.has_headshots() {
            self.weapons.update_headshots(player, tweaks, false);
        }
        if self.machine.is_protected() {
            self.machine.update_parts(tweaks, false, false);
        }
        if self.machine.has_heaters() {
            self.machine.update_heaters(tweaks, 1.0);
        }
        if self.machine.has_drive() {
            self.machine.update_gears(tweaks, off);
        }
        if self.calm.is_active() {
            self.calm.update(tweaks, &mut self.clock, false);
        }
        if self.weather.is_active() {
            self.weather.update(Weather::Game);
        }
        self.machine.forget();
        self.clock.forget();
        self.tweaks.clear();
        self.player.forget();
    }
}
