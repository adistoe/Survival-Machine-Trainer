//! Options for weapons: headshots and reloading.

use std::collections::HashMap;
use std::time::{Duration, Instant};

use super::options::{Id, Values};
use super::player::{Part, Player, component};
use super::tweaks::Tweaks;
use crate::unity::{Class, Held, Obj, all_loaded, classes, log_once};

/// Value of `SFXUse` in the game, the type of a hit.
pub(super) const HEADSHOT: i32 = 11;

const DAMAGE_TYPE: &str = "m_DamageType";
const CRITICAL_CHANCE: &str = "m_CriticalHitChance";

/// Kills count as headshots: the last hit decides, and its type comes from the weapon. A random
/// critical hit would replace that type, so there are none meanwhile. Arrows and the like carry a
/// type of their own, new ones copy it from their prefab.
#[derive(Default)]
pub(super) struct Weapons {
    weapons: Held,
    /// The own type of a projectile by the name of its prefab
    projectiles: HashMap<String, i32>,
    reload_since: Option<Instant>,
}

impl Weapons {
    pub fn has_headshots(&self) -> bool {
        self.weapons.is_set()
    }

    pub fn update_headshots(&mut self, player: &mut Player, tweaks: &mut Tweaks, on: bool) {
        if !on {
            self.stop_headshots(tweaks);
            return;
        }
        let Some(movement) = player.part(Part::Movement) else {
            return;
        };
        let is_due = self.weapons.is_older_than(Duration::from_secs(2));
        if is_due && !self.find_weapons(movement, tweaks) {
            return;
        }
        let mut has_new = false;
        for weapon in self.weapons.alive() {
            set_headshot(tweaks, weapon, true);
            has_new |= is_due && self.remember_projectile(weapon);
        }
        if has_new {
            self.set_projectiles(true);
        }
    }

    fn stop_headshots(&mut self, tweaks: &mut Tweaks) {
        for weapon in self.weapons.alive() {
            set_headshot(tweaks, weapon, false);
        }
        if !self.projectiles.is_empty() {
            self.set_projectiles(false);
        }
        self.projectiles.clear();
        self.weapons.clear();
    }

    /// Finds the weapons of the player. Those that are no longer theirs get their values back.
    fn find_weapons(&mut self, movement: Obj, tweaks: &mut Tweaks) -> bool {
        let get = classes()
            .ok()
            .and_then(|classes| classes.game_object)
            .and_then(|class| class.method_with("GetComponentsInChildren", &["Type", "Boolean"]));
        let Some((object, get)) = movement.get("get_gameObject").zip(get) else {
            log_once("weapons not found");
            return false;
        };
        // Also weapons that are not in the hand
        let with_inactive = true;
        let mine: Vec<Obj> = ["ShootableWeapon", "MeleeWeapon"]
            .into_iter()
            .filter_map(|kind| Class::find("Opsive", kind))
            .filter_map(|class| {
                let args = [class.type_object().into(), (&with_inactive).into()];
                get.call(object, &args).ok().flatten()
            })
            .flat_map(Obj::items)
            .collect();
        for weapon in self.weapons.alive() {
            if !mine.contains(&weapon) {
                set_headshot(tweaks, weapon, false);
            }
        }
        self.weapons.set(mine);
        true
    }

    /// Remembers the own type of a weapon's projectile. Returns whether it is a new one.
    fn remember_projectile(&mut self, weapon: Obj) -> bool {
        let prefab = weapon.object("m_Projectile").filter(|o| o.is_alive());
        let kind = prefab
            .and_then(|prefab| component(prefab, "Opsive", "TrajectoryObject"))
            .and_then(|projectile| projectile.field::<i32>(DAMAGE_TYPE));
        let Some((prefab, kind)) = prefab.zip(kind) else {
            return false;
        };
        let kind = kind.get();
        if kind == HEADSHOT {
            return false;
        }
        self.projectiles.entry(prefab.name()).or_insert(kind);
        true
    }

    fn set_projectiles(&self, on: bool) {
        let class = Class::find("Opsive", "TrajectoryObject");
        let Some(all) = class.and_then(all_loaded) else {
            log_once("projectiles not found");
            return;
        };
        for projectile in all {
            let name = projectile.name();
            let prefab = name.split("(Clone)").next().unwrap_or_default();
            let own = self.projectiles.get(prefab);
            if let Some((field, &own)) = projectile.field(DAMAGE_TYPE).zip(own) {
                field.set(if on { HEADSHOT } else { own });
            }
        }
    }

    /// Finishes a running reload early, with the same calls that the animation makes at its end.
    pub fn update_reload(&mut self, player: &mut Player, values: &Values) {
        const IS_ACTIVE: &str = "get_IsActive";
        let reload = player.ability("Reload");
        let Some(reload) = reload.filter(|reload| reload.is(IS_ACTIVE)) else {
            self.reload_since = None;
            return;
        };
        let since = *self.reload_since.get_or_insert_with(Instant::now);
        let started = reload.field::<bool>("_animationStarted");
        let Some((started, duration)) = started.zip(reload.field::<f32>("_reloadDuration")) else {
            log_once("reload fields not found");
            return;
        };
        let wait = f64::from(duration.get()) / values.get(Id::ReloadSpeed);
        let is_due = started.get() && since.elapsed().as_secs_f64() >= wait;
        if !is_due && !values.is_on(Id::InstantReload) {
            return;
        }
        for step in ["OnItemReload", "OnItemReloadComplete"] {
            for slot in ["", "FirstSlot", "SecondSlot", "ThirdSlot"] {
                if reload.is(IS_ACTIVE) {
                    // An exception is already in the log.
                    let _ = reload.call(&format!("{step}{slot}"), &[]);
                }
            }
        }
        self.reload_since = None;
    }
}

fn set_headshot(tweaks: &mut Tweaks, weapon: Obj, on: bool) {
    let (kind, chance) = if on {
        (HEADSHOT.into(), -1e6)
    } else {
        (
            tweaks.original::<i32>(weapon, DAMAGE_TYPE),
            tweaks.original::<f32>(weapon, CRITICAL_CHANCE),
        )
    };
    tweaks.set::<i32>(weapon, DAMAGE_TYPE, kind);
    tweaks.set::<f32>(weapon, CRITICAL_CHANCE, chance);
}
