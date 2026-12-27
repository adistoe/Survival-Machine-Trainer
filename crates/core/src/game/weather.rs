//! The weather.
//!
//! Rain has a switch of its own, the blizzard follows its times, which the game shares with all
//! players.

use std::time::Duration;

use super::health_value;
use crate::unity::{Held, Obj, log_once};

/// Weather that stays, in the order of the selection.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Weather {
    /// As the game wants it
    #[default]
    Game,
    Clear,
    Rain,
    Blizzard,
}

impl Weather {
    pub const ALL: [Self; 4] = [Self::Game, Self::Clear, Self::Rain, Self::Blizzard];

    pub fn from_index(index: usize) -> Self {
        Self::ALL.get(index).copied().unwrap_or_default()
    }
}

/// Times of a blizzard
#[derive(Clone, Copy, Debug)]
struct Storm {
    start: f32,
    end: f32,
    forced: i32,
}

impl Storm {
    const NEVER: Self = Self {
        start: -1.0,
        end: -1.0,
        forced: 0,
    };
    const ALWAYS: Self = Self {
        start: 0.0,
        end: 10_000.0,
        forced: 1,
    };

    fn read(manager: Obj) -> Self {
        Self {
            start: health_value(Some(manager), "get_stormStartMinute"),
            end: health_value(Some(manager), "get_stormEndMinute"),
            forced: manager.value("get__isForced").unwrap_or(0),
        }
    }

    fn write(&self, manager: Obj) {
        let method = |name| manager.class().method(name, 1);
        let (Some(start), Some(end), Some(forced)) = (
            method("set_stormStartMinute"),
            method("set_stormEndMinute"),
            method("set__isForced"),
        ) else {
            log_once("blizzard not found");
            return;
        };
        // Exceptions are already in the log.
        let _ = start.call(manager, &[(&self.start).into()]);
        let _ = end.call(manager, &[(&self.end).into()]);
        let _ = forced.call(manager, &[(&self.forced).into()]);
    }

    fn is_forced(&self) -> bool {
        self.forced != 0
    }
}

impl PartialEq for Storm {
    fn eq(&self, other: &Self) -> bool {
        (self.start - other.start).abs() < 0.1
            && (self.end - other.end).abs() < 0.1
            && self.is_forced() == other.is_forced()
    }
}

/// The times of a blizzard that we have replaced.
#[derive(Clone, Copy)]
struct Replaced {
    set: Storm,
    original: Storm,
}

#[derive(Default)]
pub(super) struct WeatherOption {
    managers: Held,
    current: Weather,
    storm: Option<Replaced>,
}

impl WeatherOption {
    pub fn is_active(&self) -> bool {
        self.managers.is_set()
    }

    pub fn is_new(&self, weather: Weather) -> bool {
        weather != self.current
    }

    pub fn update(&mut self, weather: Weather) {
        let managers = self.managers.find("WeatherManager", Duration::from_secs(2));
        for manager in managers {
            let field = |name| manager.field::<bool>(name);
            let (Some(rain), Some(keep), Some(blizzard)) = (
                field("_rainActive"),
                field("_rainForced"),
                field("_blizzardActive"),
            ) else {
                log_once("weather not found");
                continue;
            };
            let mut is_changed = self.is_new(weather);
            if manager.is("get_HasStateAuthority") {
                is_changed |= self.update_storm(manager, weather);
            }
            keep.set(weather != Weather::Game);
            // Exceptions are already in the log.
            if weather != Weather::Rain && rain.get() {
                let _ = manager.call("DisableRain", &[]);
            }
            if is_changed {
                // Starts or ends a blizzard, and goes back to the rain of the game.
                let _ = manager.call("UpdateWeatherForCurrentTime", &[]);
            }
            if weather == Weather::Rain && !rain.get() && !blizzard.get() {
                let _ = manager.call("EnableRain", &[]);
            }
            finish_change(manager);
        }
        self.current = weather;
        if weather == Weather::Game {
            self.storm = None;
            self.managers.clear();
        }
    }

    /// Sets the times of the blizzard, or gives them back to the game. Returns whether they are new.
    fn update_storm(&mut self, manager: Obj, weather: Weather) -> bool {
        let now = Storm::read(manager);
        let ours = self.storm.filter(|storm| storm.set == now);
        if weather == Weather::Game {
            if let Some(storm) = ours {
                storm.original.write(manager);
            }
            return false;
        }
        let set = if weather == Weather::Blizzard {
            Storm::ALWAYS
        } else {
            Storm::NEVER
        };
        // Also the new times that the game picks every day
        let original = ours.map_or_else(|| original_storm(now, self.storm), |storm| storm.original);
        let is_changed = ours.is_none_or(|storm| storm.set != set);
        if is_changed {
            set.write(manager);
        }
        self.storm = Some(Replaced { set, original });
        is_changed
    }
}

/// The times that the game has just set. Our own switch may still be in them.
fn original_storm(now: Storm, last: Option<Replaced>) -> Storm {
    match last {
        Some(last) if now.is_forced() == last.set.is_forced() => Storm {
            forced: last.original.forced,
            ..now
        },
        _ => now,
    }
}

/// The game blends slowly between two kinds of weather, with fog or darkness in between. This ends
/// the blending.
fn finish_change(manager: Obj) {
    let fields = manager.object("weatherController").and_then(|sky| {
        let is_changing = sky.field::<bool>("m_isWeatherChanging")?;
        Some((is_changing, sky.field::<f32>("m_weatherTransitionStart")?))
    });
    let Some((is_changing, start)) = fields else {
        log_once("change of the weather not found");
        return;
    };
    if is_changing.get() {
        start.set(-1e9);
    }
}
