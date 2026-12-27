//! The machine: repair, protection, wear, fuel, heaters and gears.

use std::collections::{HashMap, HashSet};
use std::time::{Duration, Instant};

use super::options::{Id, Values};
use super::tweaks::Tweaks;
use super::{PLAYER_CLASS, health_value, player};
use crate::lang::t;
use crate::log;
use crate::unity::{Class, Held, Obj, log_once, scene_objects};

const REFRESH: Duration = Duration::from_secs(2);
const WEAR: &str = "m_AutoUpdateAmount";

fn health_of(structure: Obj) -> Option<Obj> {
    structure.get("get_StructureHealth")
}

fn current(health: Obj) -> f32 {
    health_value(Some(health), "get_HealthValue")
}

fn maximum(health: Obj) -> f32 {
    health_value(Some(health), "get_MaxHealthValue")
}

/// The game's own repair without materials, for all players like the repair tool.
fn repair_structure(structure: Obj) {
    if let Some(method) = structure.class().method_prefix("Repair", &["Boolean"]) {
        // An exception is already in the log.
        let _ = method.call(structure, &[(&false).into()]);
    }
}

/// Repairs the machine. Every part, wall and weak point of it is a "Structure" with its own health.
/// World objects of type "Repair" (broken bridges etc. that belong to quests) are skipped.
pub fn repair() -> String {
    let Some(class) = Class::find("", "Structure") else {
        return "Structure class not found.".to_owned();
    };
    let (mut damaged, mut repaired) = (0, 0);
    for structure in scene_objects(class) {
        if structure.class().name() == "Repair" || !structure.is("get_IsPieceBuilt") {
            continue;
        }
        let Some(health) = health_of(structure) else {
            continue;
        };
        let (now, max) = (current(health), maximum(health));
        if now < 0.0 || max <= 0.0 || now >= max - 0.01 {
            continue;
        }
        damaged += 1;
        repair_structure(structure);
        if current(health) < max - 0.01 {
            // Heals the health component directly.
            let _ = health.call("HealToFull", &[]);
        }
        if current(health) >= max - 0.01 {
            repaired += 1;
        }
    }
    log!("Machine repair: {damaged} damaged, {repaired} repaired");
    if damaged == 0 {
        return t("Nothing to repair, the machine is in perfect condition.").to_owned();
    }
    let hint = if repaired < damaged {
        t(" (see SMTrainer.log)")
    } else {
        ""
    };
    let (of, end) = (t(" of "), t(" damaged parts repaired."));
    format!("{repaired}{of}{damaged}{end}{hint}")
}

/// Attacks and wear are separate: every player's game wears out the core components on its own,
/// without any damage. So the host stops its own wear and sends the health of the components to the
/// others.
#[derive(Default)]
struct Wear {
    is_off: bool,
    sent: Option<Instant>,
    players: usize,
    logged: Option<Instant>,
    last: HashMap<Obj, f32>,
}

impl Wear {
    fn update(&mut self, tweaks: &Tweaks, components: &[Obj]) {
        const SEND: Duration = Duration::from_secs(10);
        if !self.is_off || self.sent.is_none_or(|sent| sent.elapsed() >= SEND) {
            self.players = send_health(components);
            self.sent = Some(Instant::now());
        }
        self.log(tweaks, components);
    }

    /// Writes to the log what happens to the components: at the start, every 5 minutes and when one
    /// loses health.
    fn log(&mut self, tweaks: &Tweaks, components: &[Obj]) {
        const INTERVAL: Duration = Duration::from_secs(300);
        let is_start = !self.is_off;
        let all = is_start || self.logged.is_none_or(|at| at.elapsed() >= INTERVAL);
        if is_start {
            self.last.clear();
        }
        if all {
            self.logged = Some(Instant::now());
            log!(
                "Wear: {} components, health sent to {} other players",
                components.len(),
                self.players
            );
        }
        for &component in components {
            let Some(health) = health_of(component) else {
                continue;
            };
            let now = current(health);
            let last = self.last.insert(component, now);
            let lost = last.filter(|&last| now < last - 0.01);
            if all || lost.is_some() {
                log_component(tweaks, component, health, lost.filter(|_| !all));
            }
        }
    }
}

fn log_component(tweaks: &Tweaks, component: Obj, health: Obj, last: Option<f32>) {
    let Some(attribute) = health.get("get_HealthAttribute") else {
        return;
    };
    let after = last.map_or_else(String::new, |last| format!(" after {last:.2}"));
    let kind = attribute.field::<i32>("m_AutoUpdateValueType");
    let amount = attribute.field::<f32>(WEAR);
    log!(
        "  {component:?} {}: health {:.2} of {:.2}{after}, wear type {} amount {:.4} (game {:.4}), \
         host {}, invincible {}",
        component.class().full_name(),
        current(health),
        maximum(health),
        kind.map_or(-1, |kind| kind.get()),
        amount.map_or(-1.0, |amount| amount.get()),
        tweaks.original::<f32>(attribute, WEAR),
        component.is("get_HasStateAuthority"),
        health.is("get_Invincible"),
    );
}

/// Sends the health of the components to the other players. Returns their number.
fn send_health(components: &[Obj]) -> usize {
    let Some(class) = Class::find("", PLAYER_CLASS) else {
        return 0;
    };
    let mut players = 0;
    for other in scene_objects(class) {
        if player::is_local(other) {
            continue;
        }
        let id = other
            .object("Object")
            .and_then(|object| object.value::<i32>("get_InputAuthority"))
            .filter(|&id| id != 0);
        let Some(id) = id else {
            log_once("other player not identified, health of the components not sent");
            continue;
        };
        for component in components {
            let health = health_value(health_of(*component), "get_HealthValue");
            if health <= 0.0 {
                continue;
            }
            if let Err(error) = component.call("SetHealthRPC", &[(&id).into(), (&health).into()]) {
                log_once(&format!("health of a component not sent: {error}"));
            }
        }
        players += 1;
    }
    players
}

#[derive(Default)]
pub(super) struct Machine {
    structures: Held,
    /// Parts that were not invincible before
    protected: HashSet<Obj>,
    wear: Wear,
    engine: Held,
    burners: Held,
    /// Fuel energy at the last update
    energy: HashMap<Obj, f32>,
    heaters: Held,
    drive: Held,
}

impl Machine {
    pub fn is_protected(&self) -> bool {
        !self.protected.is_empty() || self.wear.is_off
    }

    pub fn has_heaters(&self) -> bool {
        self.heaters.is_set()
    }

    pub fn has_drive(&self) -> bool {
        self.drive.is_set()
    }

    pub fn forget_fuel(&mut self) {
        self.energy.clear();
    }

    pub fn forget(&mut self) {
        self.forget_fuel();
        for held in [
            &mut self.engine,
            &mut self.burners,
            &mut self.heaters,
            &mut self.drive,
        ] {
            held.clear();
        }
    }

    pub fn update_parts(&mut self, tweaks: &mut Tweaks, protect: bool, no_wear: bool) {
        let mut components = Vec::new();
        for structure in self.structures.find("Structure", REFRESH) {
            if structure.is_kind("Repair") || !structure.is("get_IsPieceBuilt") {
                continue;
            }
            let Some(health) = health_of(structure) else {
                continue;
            };
            let is_component = structure.is_kind("WeakPoint");
            if is_component
                && (no_wear || self.wear.is_off)
                && let Some(attribute) = health.get("get_HealthAttribute")
            {
                let times = if no_wear { 0.0 } else { 1.0 };
                tweaks.scale::<f32>(attribute, WEAR, times);
                components.push(structure);
            }
            if protect {
                self.protect(structure, health, is_component && !no_wear);
            } else if self.protected.remove(&health) {
                health.set("set_Invincible", false);
            }
        }
        if no_wear {
            self.wear.update(tweaks, &components);
        }
        self.wear.is_off = no_wear;
        if !protect {
            self.protected.clear();
        }
        if !protect && !no_wear {
            self.structures.clear();
        }
    }

    /// Makes a part invincible and repairs damage. A part that wears out is only repaired when it is
    /// broken.
    fn protect(&mut self, structure: Obj, health: Obj, wears_out: bool) {
        if !health.is("get_Invincible") {
            health.set("set_Invincible", true);
            self.protected.insert(health);
        }
        let (now, max) = (current(health), maximum(health));
        let is_fine = now < 0.0 || max <= 0.0 || now >= max * 0.97;
        if !is_fine && !(wears_out && now > 0.0) {
            repair_structure(structure);
        }
    }

    /// Gives back a share of the fuel energy used since the last update. The consumption itself stays
    /// unchanged, because the game divides by it and would stop the engine at zero.
    pub fn update_fuel(&mut self, share: f64) {
        let mut users = self.engine.find("FuelSystem", REFRESH);
        users.extend(self.burners.find("FuelUser", REFRESH));
        let mut energy = HashMap::new();
        for user in users {
            let Some(field) = user.field::<f32>("_energyTaken") else {
                log_once("fuel field not found");
                continue;
            };
            let mut now = field.get();
            if let Some(&last) = self.energy.get(&user)
                && now < last
            {
                now += (f64::from(last - now) * (1.0 - share)) as f32;
                field.set(now);
            }
            energy.insert(user, now);
        }
        self.energy = energy;
    }

    pub fn update_heaters(&mut self, tweaks: &mut Tweaks, times: f64) {
        /// The game adds this itself.
        const EXTRA: f64 = 3.0;
        for heater in self.heaters.find("Heater", REFRESH) {
            let range = tweaks.original::<f32>(heater, "range");
            tweaks.set::<f32>(heater, "range", (range + EXTRA) * times - EXTRA);
        }
    }

    /// Speed of the machine, separately for its three gears. Only the host moves it.
    pub fn update_gears(&mut self, tweaks: &mut Tweaks, values: &Values) {
        const SPEED: &str = "vehicleSpeed";
        for engine in self.drive.find("EngineSystem", REFRESH) {
            if !engine.is("get_HasStateAuthority") {
                continue;
            }
            let upgrade = engine.object("upgrade").and_then(|o| o.object("upgrade"));
            let levels = upgrade.map(Obj::items).unwrap_or_default();
            if levels.is_empty() {
                log_once("gears of the machine not found");
                continue;
            }
            for (&level, id) in levels.iter().zip([Id::Gear1, Id::Gear2, Id::Gear3]) {
                tweaks.scale::<f32>(level, SPEED, values.get(id));
            }
            // The game uses the value when the gear is changed, so a gear already in use needs the
            // new speed now. 1 = stopped, 2 to 4 = gears
            let gear = engine
                .field::<i32>("_speed")
                .and_then(|speed| usize::try_from(speed.get() - 2).ok())
                .and_then(|gear| levels.get(gear));
            let Some(gear) = gear else {
                continue;
            };
            let wanted = gear.field::<f32>(SPEED);
            let now = engine
                .object("spline")
                .and_then(|spline| spline.field::<f32>("_followSpeed"));
            let set = engine.class().method("SetSpeed", 1);
            let (Some(wanted), Some(now), Some(set)) = (wanted, now, set) else {
                log_once("speed of the machine not found");
                continue;
            };
            if now.get() != wanted.get() {
                // An exception is already in the log.
                let _ = set.call(engine, &[(&wanted.get()).into()]);
            }
        }
    }
}
