//! Effects of the potions of the game, used by guests for god mode and invisibility.
//!
//! The host decides about hits and what enemies see. A guest therefore uses the effects of the
//! game's potions, which the game passes on to the host.

use std::time::{Duration, Instant};

use super::health_value;
use super::options::game;
use super::player::{Part, Player};
use crate::log;
use crate::unity::{Class, Held, Obj, all_loaded, log_once};

const EFFECTS: &str = "allEffects";

/// Which potions the game offers.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Available {
    pub god: bool,
    pub invisible: bool,
}

pub fn available() -> Available {
    let potions = &mut game().potions;
    Available {
        god: potions.god.container().is_some(),
        invisible: potions.invisible.container().is_some(),
    }
}

pub(super) struct Potions {
    pub god: Potion,
    pub invisible: Potion,
}

impl Default for Potions {
    fn default() -> Self {
        Self {
            god: Potion::new("InvincibilityData", "get_Invincible"),
            invisible: Potion::new("InvisibilityData", "get_Invisible"),
        }
    }
}

/// An effect that the player has from us.
struct Active {
    user: Obj,
    since: Instant,
    /// The time until it is renewed, `None` if it lasts.
    renew: Option<Duration>,
}

pub(super) struct Potion {
    /// The class of the effect
    data: &'static str,
    /// The getter on the player's health
    getter: &'static str,
    /// The effect with the fewest side effects
    container: Held,
    active: Option<Active>,
}

impl Potion {
    fn new(data: &'static str, getter: &'static str) -> Self {
        Self {
            data,
            getter,
            container: Held::default(),
            active: None,
        }
    }

    fn is_wanted(&self, effect: Obj) -> bool {
        effect
            .object("data")
            .is_some_and(|data| data.is_kind(self.data))
    }

    fn container(&mut self) -> Option<Obj> {
        const RETRY: Duration = Duration::from_secs(10);
        if let Some(&container) = self.container.alive().first() {
            return Some(container);
        }
        if !self.container.is_older_than(RETRY) {
            return None;
        }
        let class = Class::find("GrapePickers.Effects", "EffectContainer");
        let mut best: Option<(usize, Obj)> = None;
        for container in class.and_then(all_loaded).unwrap_or_default() {
            let effects = items(container);
            if !effects.iter().any(|&effect| self.is_wanted(effect)) {
                continue;
            }
            let count = effects.len();
            log!("{}: {} with {count} effect(s)", self.data, container.name());
            if best.is_none_or(|(fewest, _)| count < fewest) {
                best = Some((count, container));
            }
        }
        let best = best.map(|(_, container)| container);
        if best.is_none() {
            log_once(&format!("no effect found: {}", self.data));
        }
        self.container.set(best.into_iter().collect());
        best
    }

    /// When the effect has to be renewed: after half of its time, `None` if it does not end.
    fn renew_after(&self, container: Obj, user: Obj) -> Option<Duration> {
        const DAY: f32 = 86_400.0;
        let effects = items(container).into_iter();
        effects
            .filter(|&effect| self.is_wanted(effect))
            .filter_map(|effect| {
                let duration = effect.call("GetDuration", &[user.into(), container.into()]);
                let seconds: f32 = duration.ok()??.unbox();
                (seconds > 0.0 && seconds < DAY).then(|| Duration::from_secs_f32(seconds / 2.0))
            })
            .next_back()
    }

    /// Whether the effect is still there, or it is too early to try again.
    fn still_works(&self, health: Obj) -> bool {
        self.active.as_ref().is_some_and(|active| {
            let age = active.since.elapsed();
            age < Duration::from_secs(1)
                || (health.is(self.getter) && active.renew.is_none_or(|renew| age < renew))
        })
    }

    pub fn update(&mut self, player: &mut Player, on: bool) {
        if !on && self.active.is_none() {
            return;
        }
        let user = player.part(Part::Effects);
        let Some((user, health)) = user.zip(player.part(Part::Health)) else {
            return;
        };
        // Another player means another game.
        self.active.take_if(|active| active.user != user);
        if !on && self.active.is_none() {
            return;
        }
        let class = user.class();
        let add = class.method_with("Register", &["EffectContainer", "IApplier"]);
        let remove = class.method_with("Remove", &["EffectContainer"]);
        let (Some(container), Some(add), Some(remove)) = (self.container(), add, remove) else {
            log_once("effects not available");
            self.active = None;
            return;
        };
        if on && (self.still_works(health) || health_value(Some(health), "get_HealthValue") <= 0.0)
        {
            return;
        }
        // Also before a new effect, so that no old timer ends it.
        if self.active.take().is_some() {
            // An exception is already in the log.
            let _ = remove.call(user, &[container.into()]);
        }
        if on {
            let added = add.call(user, &[container.into(), user.into()]);
            self.active = Some(Active {
                user,
                since: Instant::now(),
                renew: added.ok().and_then(|_| self.renew_after(container, user)),
            });
        }
    }
}

fn items(container: Obj) -> Vec<Obj> {
    let effects = container.object(EFFECTS);
    effects.map(Obj::items).unwrap_or_default()
}
