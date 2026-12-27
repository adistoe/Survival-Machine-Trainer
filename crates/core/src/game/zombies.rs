//! Kills, spawns and keeps away zombies.

use std::f64::consts::TAU;
use std::hash::{BuildHasher, Hasher, RandomState};
use std::time::Duration;

use super::health_value;
use super::options::game;
use super::player::{self, Part};
use super::time_of_day::Clock;
use super::tweaks::Tweaks;
use super::weapons::HEADSHOT;
use crate::lang::t;
use crate::log;
use crate::unity::{Arg, Class, Held, Method, Obj, classes, log_once, scene_objects};

/// A kind of zombie that can be spawned.
pub struct ZombieType {
    /// Value of `EnemyType` in the game
    pub id: i32,
    /// Name in the settings
    pub key: &'static str,
    pub label: &'static str,
}

const fn zombie_type(id: i32, key: &'static str, label: &'static str) -> ZombieType {
    ZombieType { id, key, label }
}

pub const TYPES: [ZombieType; 7] = [
    zombie_type(0, "Basic", "Normal"),
    zombie_type(1, "Armored", "Armored"),
    zombie_type(2, "Range", "Ranged"),
    zombie_type(3, "Bomber", "Sticky bomber"),
    zombie_type(4, "GraveDigger", "Grave digger"),
    zombie_type(5, "Stinker", "Stinker"),
    zombie_type(8, "Healer", "Healer"),
];

pub const MAX_SPAWN: i32 = 100;
pub const DEFAULT_SPAWN: i32 = 5;

/// Damage by the player, so that the kill counts for them.
fn damage_by_player(health: Obj, attacker: Obj, amount: f32, headshot: bool) {
    let class = health.class();
    let amount = Arg::from(&amount);
    if headshot {
        let types = ["Single", "NetworkObject", "SFXUse", "Single"];
        if let Some(method) = class.method_with("Damage", &types) {
            let args = [amount, attacker.into(), (&HEADSHOT).into(), (&0_f32).into()];
            if method.call(health, &args).is_ok() {
                return;
            }
        } else {
            log!("Kill all: headshots not available");
        }
    }
    let method = class.method_prefix("Damage", &["Single", "NetworkObject"]);
    if let Some(method) = method.filter(|method| method.param_count() == 2) {
        // An exception is already in the log.
        let _ = method.call(health, &[amount, attacker.into()]);
    }
}

fn kill(health: Obj, attacker: Option<Obj>, headshot: bool) -> bool {
    if let Some(attacker) = attacker {
        let value = |getter| health_value(Some(health), getter).max(0.0);
        let points = value("get_HealthValue") + value("get_ShieldValue");
        // A generous margin for armor and difficulty modifiers
        damage_by_player(health, attacker, points * 10.0 + 10_000.0, headshot);
    }
    if health.is("IsAlive") {
        // Not credited to a player
        let _ = health.call("ImmediateDeath", &[]);
    }
    !health.is("IsAlive")
}

pub fn kill_all(headshots: bool) -> String {
    let Some(class) = Class::find("", "EnemyController") else {
        return "EnemyController class not found.".to_owned();
    };
    let attacker = player::network_object();
    if attacker.is_none() {
        log!("Kill all: local player NetworkObject not found, kills will not be credited");
    }
    let living: Vec<Obj> = scene_objects(class)
        .into_iter()
        .filter(|zombie| zombie.is("get_IsAlive"))
        .filter_map(|zombie| zombie.object("myHealth"))
        .collect();
    let killed = living
        .iter()
        .filter(|&&health| kill(health, attacker, headshots))
        .count();
    let alive = living.len();
    log!(
        "Kill all: {alive} alive, {killed} killed, attacker {}",
        if attacker.is_some() { "set" } else { "missing" }
    );
    if alive == 0 {
        return t("No living zombies found nearby.").to_owned();
    }
    let credit = if attacker.is_some() {
        t(" (credited to you).")
    } else {
        t(" (could not be credited to you).")
    };
    format!(
        "{killed}{}{alive}{}{credit}",
        t(" of "),
        t(" zombies killed")
    )
}

/// No new zombies: the game activates its areas only near a player, so without that distance they
/// stay empty, and a night of the zombies is a normal one for a machine without weak points.
#[derive(Default)]
pub(super) struct Calm {
    areas: Held,
    nights: Held,
    /// The clock of the game and its weak points
    weak_points: Held,
}

impl Calm {
    pub fn is_active(&self) -> bool {
        self.areas.is_set()
    }

    pub fn update(&mut self, tweaks: &mut Tweaks, clock: &mut Clock, on: bool) {
        const REFRESH: Duration = Duration::from_secs(2);
        const WEAK_POINTS: &str = "_weakPoints";
        for area in self.areas.find("ChaseAreaActivator", REFRESH) {
            let times = if on { 0.0 } else { 1.0 };
            tweaks.scale::<f32>(area, "distanceToActivateArea", times);
        }
        if !on {
            if let &[clock, points] = self.weak_points.objects()
                && clock.is_alive()
                && clock.object(WEAK_POINTS).is_none()
            {
                clock.set_object(WEAK_POINTS, Some(points));
            }
            self.weak_points.clear();
            self.areas.clear();
            self.nights.clear();
            return;
        }
        for clock in clock.find(REFRESH) {
            let Some(points) = clock.field::<Option<Obj>>(WEAK_POINTS) else {
                log_once("weak points not found");
                continue;
            };
            if !clock.is("get_HasStateAuthority") {
                return;
            }
            if let Some(points) = points.get() {
                self.weak_points.set(vec![clock, points]);
                clock.set_object(WEAK_POINTS, None);
            }
        }
        for night in self.nights.find("VehicleCombatManager", REFRESH) {
            // 3 = waiting for the night, 4 = over
            let wave = night.field::<i32>("currentWaveStatus");
            if wave.is_some_and(|wave| wave.get() < 3) {
                // An attack is going on: no more waves
                let _ = night.call("StopNight", &[]);
            }
        }
    }
}

/// A random number from 0 to 1.
fn random() -> f64 {
    let bits = RandomState::new().build_hasher().finish();
    bits as f64 / u64::MAX as f64
}

/// The chosen types that the game has loaded.
fn usable_types(network: Obj, types: &[i32]) -> Vec<i32> {
    let enemies = network.object("allEnemy").map(Obj::items);
    enemies
        .unwrap_or_default()
        .into_iter()
        .filter(|enemy| enemy.object("manager").is_some())
        .filter_map(|enemy| Some(enemy.field::<i32>("type")?.get()))
        .filter(|id| types.contains(id))
        .collect()
}

/// A spawner that is always there (used by quests and at night).
fn find_spawner() -> Option<Obj> {
    ["CombatFacade", "VehicleCombatManager"]
        .into_iter()
        .filter_map(|owner| Class::find("", owner))
        .flat_map(scene_objects)
        .filter_map(|owner| owner.object("spawner"))
        .find(|spawner| spawner.is_alive())
}

/// Spawns one zombie of a random type around a place.
fn spawn_one(spawn: Method, spawner: Obj, [x, y, z]: [f32; 3], types: &[i32]) -> bool {
    let angle = random() * TAU;
    let distance = 7.0 + random() * 7.0;
    // The game puts them on the ground below.
    let place = [
        (f64::from(x) + angle.cos() * distance) as f32,
        y + 3.0,
        (f64::from(z) + angle.sin() * distance) as f32,
    ];
    let index = (random() * types.len() as f64) as usize;
    let id = types[index.min(types.len() - 1)];
    let args = [
        (&place).into(),
        (&id).into(),
        Arg::NULL,
        (&false).into(),
        (&0_f32).into(),
        (&0_f32).into(),
    ];
    matches!(spawn.call(spawner, &args), Ok(Some(_)))
}

/// The result of spawning zombies.
pub struct Spawned {
    pub count: i32,
    /// Why there are not more
    pub problem: Option<String>,
}

/// Spawns zombies of random types out of the given ones around the player, the same way as the
/// quests of the game do it.
pub fn spawn(count: i32, types: &[i32]) -> Spawned {
    const PARAMS: &[&str] = &[
        "Vector3",
        "EnemyType",
        "Transform",
        "Boolean",
        "Single",
        "Single",
    ];
    let fail = |problem: &str| Spawned {
        count: 0,
        problem: Some(t(problem).to_owned()),
    };
    if let Err(error) = classes() {
        return fail(&error.to_string());
    }
    let Some(movement) = game().player.part(Part::Movement) else {
        return fail("Player not found. Load a save first.");
    };
    let network = Class::find("", "NetworkEnemySpawner")
        .and_then(|class| class.method("get_Instance", 0))
        .and_then(|method| method.call(Arg::NULL, &[]).ok().flatten());
    let Some(network) = network.filter(|network| network.is_alive()) else {
        return fail("No zombies can be spawned here.");
    };
    if !network.is("get_HasStateAuthority") {
        return fail("Only the host can spawn zombies.");
    }
    let usable = usable_types(network, types);
    if usable.is_empty() {
        return fail("The game does not offer these types here.");
    }
    let spawner = find_spawner();
    let method = spawner.and_then(|spawner| spawner.class().method_prefix("Spawn", PARAMS));
    let Some((spawner, method)) = spawner.zip(method) else {
        log_once("enemy spawner not found");
        return fail("No zombies can be spawned here.");
    };
    let transform = movement.get("get_transform");
    let place = transform.and_then(|transform| transform.value::<[f32; 3]>("get_position"));
    let Some(place) = place else {
        log_once("player position not found");
        return fail("No zombies can be spawned here.");
    };
    let refused = (0..count).find(|_| !spawn_one(method, spawner, place, &usable));
    match refused {
        Some(done) => Spawned {
            count: done,
            ..fail("The game refused to spawn more zombies (see SMTrainer.log).")
        },
        None => Spawned {
            count,
            problem: None,
        },
    }
}
