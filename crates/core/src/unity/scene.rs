//! Finds objects in the running game.

use std::collections::BTreeSet;
use std::sync::OnceLock;
use std::sync::atomic::{AtomicBool, Ordering};

use super::class::Class;
use super::object::{Arg, Obj};
use super::{Error, Result};
use crate::log;
use crate::sync::Shared;

const INVENTORY_SYSTEM: &str = "Opsive.UltimateInventorySystem";

/// Central classes of the game.
pub struct Classes {
    pub inventory: Class,
    pub item_collection: Option<Class>,
    pub item_info: Class,
    pub item_definition: Class,
    /// `InventorySystemManager`
    pub manager: Option<Class>,
    pub unity_object: Class,
    pub component: Option<Class>,
    pub resources: Option<Class>,
    pub game_object: Option<Class>,
}

/// The central classes. They are looked up the first time, and again while the game starts.
pub fn classes() -> Result<&'static Classes> {
    static CLASSES: OnceLock<Classes> = OnceLock::new();
    static IS_LOGGED: AtomicBool = AtomicBool::new(false);
    if let Some(classes) = CLASSES.get() {
        return Ok(classes);
    }
    let system = |name| Class::find(INVENTORY_SYSTEM, name);
    let engine = |name| Class::find("UnityEngine", name);
    let collections = "Opsive.UltimateInventorySystem.Core.InventoryCollections";
    let inventory = Class::find(collections, "Inventory").or_else(|| system("Inventory"));
    let item_collection = system("ItemCollection");
    let item_info = system("ItemInfo");
    let item_definition = system("ItemDefinition");
    let manager = system("InventorySystemManager");
    let unity_object = engine("Object");
    let found = || {
        Some(Classes {
            inventory: inventory?,
            item_collection,
            item_info: item_info?,
            item_definition: item_definition?,
            manager,
            unity_object: unity_object?,
            component: engine("Component"),
            resources: engine("Resources"),
            game_object: engine("GameObject"),
        })
    };
    let found = found();
    if found.is_some() || !IS_LOGGED.swap(true, Ordering::Relaxed) {
        let known = |class: Option<Class>| if class.is_some() { "yes" } else { "NO" };
        log!(
            "Classes: Inventory={} ItemCollection={} ItemInfo={} ItemDefinition={} Manager={} Object={}",
            known(inventory),
            known(item_collection),
            known(item_info),
            known(item_definition),
            known(manager),
            known(unity_object),
        );
    }
    let found = found.ok_or_else(|| {
        Error::from("Inventory classes not found (game update?). See the log for details.")
    })?;
    log_methods(&found);
    Ok(CLASSES.get_or_init(|| found))
}

fn log_methods(classes: &Classes) {
    let known = |class: Option<Class>, name, types: &[&str]| {
        let method = class.and_then(|class| class.method_prefix(name, types));
        if method.is_some() { "yes" } else { "NO" }
    };
    log!(
        "Methods: GetAllItemStacks={} CreateItem={} FindObjectsByType={}",
        known(classes.item_collection, "GetAllItemStacks", &[]),
        known(classes.manager, "CreateItem", &["ItemDefinition"]),
        known(
            Some(classes.unity_object),
            "FindObjectsByType",
            &["Type", "FindObjectsSortMode"]
        ),
    );
}

/// All active objects of a class in the scene.
pub fn scene_objects(class: Class) -> Vec<Obj> {
    let Ok(classes) = classes() else {
        return Vec::new();
    };
    let kind = Arg::from(class.type_object());
    let object = classes.unity_object;
    // Unity 6 has the first one, older versions the others.
    let attempts: [(&str, &[&str], &[Arg<'_>]); 3] = [
        (
            "FindObjectsByType",
            &["Type", "FindObjectsSortMode"],
            &[kind, (&0_i32).into()],
        ),
        ("FindObjectsOfType", &["Type"], &[kind]),
        (
            "FindObjectsOfType",
            &["Type", "Boolean"],
            &[kind, (&false).into()],
        ),
    ];
    for (name, types, args) in attempts {
        let method = object.method_with(name, types);
        if let Some(Ok(found)) = method.map(|method| method.call(Arg::NULL, args)) {
            return found.map(Obj::items).unwrap_or_default();
        }
    }
    let is_active = |object: &Obj| {
        let game_object = object.get("get_gameObject");
        game_object.is_some_and(|object| object.is("get_activeInHierarchy"))
    };
    let mut all = all_loaded(class).unwrap_or_default();
    all.retain(is_active);
    all
}

/// All loaded objects of a class, also those that are not in the scene. `None` if the game does not
/// offer that.
pub fn all_loaded(class: Class) -> Option<Vec<Obj>> {
    let resources = classes().ok()?.resources?;
    let method = resources.method_with("FindObjectsOfTypeAll", &["Type"])?;
    let found = method.call(Arg::NULL, &[class.type_object().into()]).ok()?;
    Some(found.map(Obj::items).unwrap_or_default())
}

/// Writes a problem to the log the first time it occurs.
pub fn log_once(problem: &str) {
    static LOGGED: Shared<BTreeSet<String>> = Shared::new(BTreeSet::new());
    if LOGGED.lock().insert(problem.to_owned()) {
        log!("Options: {problem}");
    }
}
