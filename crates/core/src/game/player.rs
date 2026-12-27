//! The local player and its components.

use std::time::{Duration, Instant};

use super::PLAYER_CLASS;
use super::options::game;
use crate::lang::t;
use crate::unity::{Class, Held, Obj, Result, classes, log_once, scene_objects};

/// Whether the object belongs to the player at this computer.
pub(super) fn is_local(player: Obj) -> bool {
    player.is("get_HasInputAuthority")
}

fn local_player() -> Option<Obj> {
    let players = scene_objects(Class::find("", PLAYER_CLASS)?);
    players.into_iter().find(|&player| is_local(player))
}

/// The network object of the local player. Damage with it as the attacker is credited to the player
/// (kill counters, loot, quests).
pub(super) fn network_object() -> Option<Obj> {
    let player = local_player()?;
    // Fusion offers it as a property or a field depending on the version. The last resort is the
    // component.
    player
        .get("get_Object")
        .or_else(|| player.object("Object"))
        .or_else(|| {
            let class = Class::find("Fusion", "NetworkObject")?;
            get_component(player.get("get_gameObject")?, "GetComponent", class)
        })
}

fn get_component(object: Obj, getter: &str, class: Class) -> Option<Obj> {
    let game_object = classes().ok()?.game_object?;
    let method = game_object
        .method_prefix(getter, &["Type"])
        .filter(|method| method.param_count() == 1)?;
    method
        .call(object, &[class.type_object().into()])
        .ok()
        .flatten()
}

/// A component of an object, its children or its parents.
pub(super) fn component(object: Obj, namespace: &str, class_name: &str) -> Option<Obj> {
    let class = Class::find(namespace, class_name)?;
    let getters = [
        "GetComponent",
        "GetComponentInChildren",
        "GetComponentInParent",
    ];
    let found = getters
        .into_iter()
        .filter_map(|getter| get_component(object, getter, class))
        .find(|component| component.is_alive());
    if found.is_none() {
        log_once(&format!("component not found on the player: {class_name}"));
    }
    found
}

#[derive(Clone, Copy, Debug)]
pub(super) enum Part {
    Save,
    Health,
    Movement,
    Scaling,
    Skin,
    Stamina,
    Effects,
}

impl Part {
    const COUNT: usize = Self::Effects as usize + 1;
}

/// Components of the local player. They are looked up again from time to time.
#[derive(Default)]
pub(super) struct Player {
    parts: [Option<Obj>; Part::COUNT],
    held: Held,
    searched: Option<Instant>,
}

impl Player {
    pub fn forget(&mut self) {
        self.parts = Default::default();
        self.held.clear();
    }

    pub fn part(&mut self, part: Part) -> Option<Obj> {
        const RETRY: Duration = Duration::from_millis(500);
        const REFRESH: Duration = Duration::from_secs(5);
        let save = self.parts[Part::Save as usize];
        let is_due = if save.is_some_and(Obj::is_alive) {
            self.held.is_older_than(REFRESH)
        } else {
            self.searched.is_none_or(|last| last.elapsed() > RETRY)
        };
        if is_due {
            self.searched = Some(Instant::now());
            self.search();
        }
        self.parts[part as usize].filter(|part| part.is_alive())
    }

    fn search(&mut self) {
        let Some(save) = local_player() else {
            self.forget();
            return;
        };
        let object = save.get("get_gameObject");
        let find = |namespace, name| component(object?, namespace, name);
        let health = save.object("playerHealth");
        // In the order of `Part`
        self.parts = [
            Some(save),
            health.or_else(|| find("", "CharacterHealth")),
            find("Opsive", "UltimateCharacterLocomotion"),
            find("", "LocalCombatScaling"),
            find("", "SkinManager"),
            find("", "StaminaController"),
            find("GrapePickers", "EffectsController"),
        ];
        self.held
            .set(self.parts.iter().flatten().copied().collect());
    }

    pub fn ability(&mut self, name: &str) -> Option<Obj> {
        let movement = self.part(Part::Movement)?;
        let ability = ["get_Abilities", "get_ItemAbilities"]
            .into_iter()
            .flat_map(|list| movement.items_of(list))
            .find(|ability| ability.is_kind(name));
        if ability.is_none() {
            log_once(&format!("ability not found: {name}"));
        }
        ability
    }
}

/// Whether the local player is in the world.
pub fn is_save_loaded() -> Result<bool> {
    classes()?;
    let class = Class::find("", PLAYER_CLASS).ok_or("Player class not found (game update?).")?;
    Ok(scene_objects(class).into_iter().any(is_local))
}

/// Whether the player has joined the game of someone else. Without a loaded save nobody counts as a
/// guest.
pub fn is_guest() -> bool {
    if classes().is_err() || local_player().is_none() {
        return false;
    }
    let clocks = Class::find("", "DayAndNightTimeMenager").map(scene_objects);
    clocks
        .and_then(|clocks| clocks.first().copied())
        .is_some_and(|clock| !clock.is("get_HasStateAuthority"))
}

/// The "unstuck" teleport of the game: it takes the player to the machine after a countdown of
/// 5 seconds.
pub fn teleport() -> String {
    let Some(ability) = game().player.ability("ToFarAbility") else {
        return t("Player not found. Load a save first.").to_owned();
    };
    let teleport = ability
        .class()
        .method_prefix("ForceTeleportation", &["Boolean"]);
    let is_done = teleport.is_some_and(|method| method.call(ability, &[(&false).into()]).is_ok());
    let text = if is_done {
        t("Teleporting to the machine in 5 seconds …")
    } else {
        t("The teleport did not work (see SMTrainer.log).")
    };
    text.to_owned()
}
