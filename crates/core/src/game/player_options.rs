//! Options for the player: health, stamina, movement, damage and wear.

use std::collections::HashMap;

use super::health_value;
use super::options::{Id, Values};
use super::player::{Part, Player};
use super::potions::Potions;
use super::tweaks::Tweaks;
use crate::unity::{Class, Field, Obj, log_once};

/// Values of `StatType` in the game.
#[derive(Clone, Copy, Debug, PartialEq, Eq, Hash)]
#[repr(i32)]
enum Stat {
    Damage = 0,
    Durability = 6,
    DamageReduction = 13,
}

type Vector = [f32; 3];

/// A speed of the player: the value of the game and the one we set.
#[derive(Clone, Copy)]
struct Speed {
    movement: Obj,
    base: Vector,
    set: Vector,
}

/// What is changed at the moment.
#[derive(Default)]
pub(super) struct PlayerOptions {
    is_god: bool,
    is_invisible: bool,
    has_glider: bool,
    /// Our modifiers, only used if the list of the game still contains them.
    modifiers: HashMap<Stat, Obj>,
    ground_speed: Option<Speed>,
    air_speed: Option<Speed>,
}

impl PlayerOptions {
    pub fn has_modifiers(&self) -> bool {
        !self.modifiers.is_empty()
    }

    pub fn update_health(&mut self, player: &mut Player, potions: &mut Potions, values: &Values) {
        let Some(health) = player.part(Part::Health) else {
            return;
        };
        let (god, invisible) = (values.is_on(Id::God), values.is_on(Id::Invisible));
        let is_guest = values.is_guest;
        potions.god.update(player, is_guest && god);
        potions.invisible.update(player, is_guest && invisible);
        // The rest is for the host.
        let (god, invisible) = (god && !is_guest, invisible && !is_guest);

        if god {
            if !health.is("get_Invincible") {
                health.set("set_Invincible", true);
            }
            let now = health_value(Some(health), "get_HealthValue");
            let max = health_value(Some(health), "get_MaxHealthValue");
            if now > 0.0 && max > 0.0 && now < max * 0.99 {
                // Hunger and similar effects
                let _ = health.call("HealToFull", &[]);
            }
        } else if self.is_god {
            health.set("set_Invincible", false);
        }
        self.is_god = god;

        let is_different = if invisible {
            !health.is("get_Invisible")
        } else {
            self.is_invisible
        };
        if is_different {
            // Enemies ignore the player.
            health.set("set_Invisible", invisible);
            if let Some(skin) = player.part(Part::Skin) {
                // The look of the potion
                skin.set("SetInvisible", invisible);
            }
        }
        self.is_invisible = invisible;
    }

    /// Stamina is refilled faster than sprinting or fighting can use it up.
    pub fn update_stamina(&self, player: &mut Player) {
        let Some(stamina) = player.part(Part::Stamina) else {
            return;
        };
        let now = health_value(Some(stamina), "get_Value");
        let max = health_value(Some(stamina), "get_MaxValue");
        if max <= 0.0 || now >= max {
            return;
        }
        match stamina.class().method("set_Value", 1) {
            // An exception is already in the log.
            Some(method) => drop(method.call(stamina, &[(&max).into()])),
            None => log_once("method not found: set_Value"),
        }
    }

    pub fn update_jump(&self, player: &mut Player, tweaks: &mut Tweaks, values: &Values) {
        const FORCE: &str = "m_Force";
        const AIR_FORCE: &str = "m_AirborneJumpForce";
        const AIR_FRAMES: &str = "m_AirborneJumpFrames";
        const COUNT: &str = "m_MaxAirborneJumpCount";
        let Some(jump) = player.ability("Jump") else {
            return;
        };
        if tweaks.is_replaced::<f32>(jump, AIR_FORCE) || tweaks.is_replaced::<i32>(jump, AIR_FRAMES)
        {
            // Jump boots were put on: their number of jumps counts as the original.
            tweaks.forget(jump, COUNT);
        }
        // The height grows with the square of the force.
        let times = values.get(Id::JumpHeight).sqrt();
        let force = tweaks.original::<f32>(jump, FORCE);
        let count = tweaks.original::<i32>(jump, COUNT);
        // With boots the game itself already allows another jump.
        let has_boots = count != 0.0;
        let (air_force, air_frames) = if has_boots || values.get(Id::Jumps) <= 1.0 {
            (
                tweaks.original::<f32>(jump, AIR_FORCE),
                tweaks.original::<i32>(jump, AIR_FRAMES),
            )
        } else {
            (force, tweaks.original::<i32>(jump, "m_Frames"))
        };
        tweaks.set::<f32>(jump, FORCE, force * times);
        tweaks.set::<f32>(jump, AIR_FORCE, air_force * times);
        tweaks.set::<i32>(jump, AIR_FRAMES, air_frames);
        let count = if count < 0.0 {
            count
        } else {
            count.max(values.get(Id::Jumps) - 1.0)
        };
        tweaks.set::<i32>(jump, COUNT, count);
    }

    /// Walking speed. Buffs of the game add to the acceleration and later take the same amount away
    /// again, while other states may set it to a fixed value (crouching). A changed value that is
    /// still close to ours comes from a buff. Our own value is slightly off, so that it never equals
    /// one of the game by chance.
    pub fn update_speed(&mut self, player: &mut Player, values: &Values) {
        let Some(movement) = player.part(Part::Movement) else {
            return;
        };
        let Some(field) = movement.field::<Vector>("m_MotorAcceleration") else {
            log_once("field not found: m_MotorAcceleration");
            return;
        };
        let is_on = values.is_on(Id::Speed);
        let known = self.ground_speed.filter(|speed| speed.movement == movement);
        if !is_on && known.is_none() {
            return;
        }
        let now = field.get();
        let mut speed = known.unwrap_or(Speed {
            movement,
            base: now,
            set: now,
        });
        speed.base = original_speed(now, &speed);
        let times = if is_on {
            values.get(Id::Speed) * 1.0001
        } else {
            1.0
        };
        speed.set = scaled(speed.base, times);
        field.set(speed.set);
        self.update_air_speed(movement, times);
        self.ground_speed = is_on.then_some(speed);
    }

    /// Buffs do not touch the acceleration in the air.
    fn update_air_speed(&mut self, movement: Obj, times: f64) {
        let Some(field): Option<Field<Vector>> = movement.field("m_MotorAirborneAcceleration")
        else {
            return;
        };
        let now = field.get();
        let base = self
            .air_speed
            .filter(|air| air.movement == movement && now[0] == air.set[0] && now[2] == air.set[2])
            .map_or(now, |air| air.base);
        let set = scaled(base, times);
        field.set(set);
        self.air_speed = Some(Speed {
            movement,
            base,
            set,
        });
    }

    /// Speed of the glider. The lowest speed stays, so that braking still works.
    pub fn update_glider(&mut self, player: &mut Player, tweaks: &mut Tweaks, values: &Values) {
        let is_on = values.is_on(Id::Glide);
        if !is_on && !self.has_glider {
            return;
        }
        let Some(glider) = player.ability("GliderAbility") else {
            return;
        };
        for field in ["basicSpeed", "maxSpeed"] {
            tweaks.scale::<f32>(glider, field, values.get(Id::Glide));
        }
        self.has_glider = is_on;
    }

    pub fn update_modifiers(&mut self, player: &mut Player, values: &Values) {
        let Some(scaling) = player.part(Part::Scaling) else {
            return;
        };
        let value = |id, value: f64| values.is_on(id).then_some(value as f32);
        let dealt = values.get(Id::DamageDealt) - 1.0;
        let reduction = 1.0 - values.get(Id::DamageTaken) / 100.0;
        self.set_modifier(scaling, Stat::Damage, value(Id::DamageDealt, dealt));
        self.set_modifier(
            scaling,
            Stat::DamageReduction,
            value(Id::DamageTaken, reduction),
        );
        // The game divides the wear by this.
        self.set_modifier(scaling, Stat::Durability, value(Id::NoWear, 1e6));
    }

    /// The game adds up all modifiers of a character (buffs, equipment). One more entry of our own
    /// changes damage and wear for the local player only.
    fn set_modifier(&mut self, scaling: Obj, stat: Stat, value: Option<f32>) {
        const TYPES: &[&str] = &["StatType", "ModifierData"];
        let stat_value = stat as i32;
        let list = scaling
            .object("_globalModifiers")
            .and_then(|all| all.call("get_Item", &[(&stat_value).into()]).ok().flatten());
        let Some(list) = list else {
            log_once("modifier list not found");
            return;
        };
        let present = self
            .modifiers
            .get(&stat)
            .copied()
            .filter(|modifier| list.items().contains(modifier));
        let class = scaling.class();
        let Some(value) = value else {
            let remove = class.method_prefix("RemoveModifier", TYPES);
            if let (Some(modifier), Some(remove)) = (present, remove) {
                // An exception is already in the log.
                let _ = remove.call(scaling, &[(&stat_value).into(), modifier.into()]);
            }
            self.modifiers.remove(&stat);
            return;
        };
        let modifier = present.or_else(|| {
            let add = class.method_prefix("AddModifier", TYPES);
            let Some((class, add)) = Class::find("", "ModifierData").zip(add) else {
                log_once("modifiers not available");
                return None;
            };
            let modifier = new_modifier(class)?;
            add.call(scaling, &[(&stat_value).into(), modifier.into()])
                .ok()?;
            self.modifiers.insert(stat, modifier);
            Some(modifier)
        });
        if let Some(field) = modifier.and_then(|modifier| modifier.field("Value")) {
            field.set(value);
        }
    }
}

fn new_modifier(class: Class) -> Option<Obj> {
    let modifier = class.new_object()?;
    // An exception is already in the log.
    let _ = modifier.call(".ctor", &[]);
    let from = modifier.field::<f32>("MinHealth");
    let to = modifier.field::<f32>("maxHealth");
    let (Some(from), Some(to), Some(_)) = (from, to, modifier.field::<f32>("Value")) else {
        log_once("modifier fields not found");
        return None;
    };
    // Independent of the player's health
    from.set(-1.0);
    to.set(1e9);
    Some(modifier)
}

fn scaled(base: Vector, times: f64) -> Vector {
    base.map(|value| (f64::from(value) * times) as f32)
}

/// The speed of the game without our change.
fn original_speed(now: Vector, speed: &Speed) -> Vector {
    let distance = |other: Vector| -> f32 {
        now.iter()
            .zip(other)
            .map(|(now, other)| (now - other).abs())
            .sum()
    };
    let to_set = distance(speed.set);
    let size: f32 = speed.set.iter().map(|value| value.abs()).sum();
    if to_set <= size * 1e-5 {
        return speed.base;
    }
    let is_buff = to_set < distance(speed.base) && to_set > size * 1e-3;
    if !is_buff {
        return now;
    }
    std::array::from_fn(|i| now[i] - (speed.set[i] - speed.base[i]))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn speed() -> Speed {
        Speed {
            movement: Obj::invented(8).unwrap(),
            base: [1.0, 0.0, 1.0],
            set: [3.0, 0.0, 3.0],
        }
    }

    #[test]
    fn unchanged_speed_keeps_its_original() {
        assert_eq!(original_speed([3.0, 0.0, 3.0], &speed()), [1.0, 0.0, 1.0]);
    }

    #[test]
    fn buffs_add_to_the_original() {
        assert_eq!(original_speed([3.5, 0.0, 3.5], &speed()), [1.5, 0.0, 1.5]);
    }

    #[test]
    fn fixed_values_replace_the_original() {
        assert_eq!(original_speed([0.5, 0.0, 0.5], &speed()), [0.5, 0.0, 0.5]);
    }
}
