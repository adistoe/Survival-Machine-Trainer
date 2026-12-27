//! Writes the structure and state of relevant game classes to a file, so that missing features can
//! be implemented against the real signatures. Reads only, changes nothing.

use std::fs::File;
use std::io::{self, Write};

use super::item_collections::stacks;
use crate::lang::t;
use crate::unity::{
    Class, FieldInfo, Image, Kind, Method, Obj, TypeInfo, classes, images, scene_objects,
};
use crate::{app, log};

const EXAMPLES: [&str; 8] = [
    "WeakPoint",
    "StructureHealth",
    "Structure",
    "WeakPointSystem",
    "EnemyController",
    "NetworkHealth",
    "VehicleHealth",
    "MachineHealth",
];

const UNITY_BASES: [&str; 7] = [
    "Object",
    "MonoBehaviour",
    "Behaviour",
    "Component",
    "ScriptableObject",
    "NetworkBehaviour",
    "SimulationBehaviour",
];

/// Parts of the names of interesting classes.
const GAME_CLASSES: [&str; 16] = [
    "Repair",
    "WeakPoint",
    "StructureHealth",
    "Structure",
    "EnemyController",
    "Zombie",
    "NetworkHealth",
    "Damage",
    "Kill",
    "Death",
    "EnemySpawner",
    "WaveManager",
    "Achievement",
    "PlayerStat",
    "Statistic",
    "Vehicle",
];

const INVENTORY_CLASSES: [&str; 6] = [
    "Inventory",
    "ItemCollection",
    "ItemStack",
    "ItemDefinition",
    "Localiz",
    "InventorySystemManager",
];

const CONTROLLER_CLASSES: [&str; 6] = [
    "Health",
    "CharacterHealth",
    "DamageData",
    "IDamageTarget",
    "IDamageSource",
    "DamageProcessor",
];

/// Writes the diagnostics file next to the log.
pub fn write() -> String {
    if let Err(error) = classes() {
        return error.to_string();
    }
    let path = app::dir()
        .unwrap_or_default()
        .join("SMTrainer-Diagnostics.txt");
    // Without a buffer, so that a crash shows where it happened.
    let result = File::create(path).and_then(|mut file| write_all(&mut file));
    if let Err(error) = result {
        log!("Diagnostics not written: {error}");
        return t("Could not write the diagnostics file.").to_owned();
    }
    log!("Diagnostics written");
    t("Diagnostics saved: SMTrainer-Diagnostics.txt (next to SMTrainerCore.dll).").to_owned()
}

fn write_all(file: &mut impl Write) -> io::Result<()> {
    writeln!(file, "\n=== Runtime: machine and enemies ===")?;
    for class in EXAMPLES {
        write_examples(file, class)?;
    }
    writeln!(file, "\n=== Classes ===")?;
    images().try_for_each(|image| write_image(file, image))
}

fn type_name(info: Option<TypeInfo>) -> &'static str {
    match info.map(TypeInfo::name) {
        None | Some("") => "?",
        Some(name) => name,
    }
}

/// Up to two active objects of a class.
fn write_examples(file: &mut impl Write, name: &str) -> io::Result<()> {
    let Some(class) = Class::find("", name) else {
        return writeln!(file, "\nCLASS {name}: not present");
    };
    let objects = scene_objects(class);
    let count = objects.len();
    writeln!(
        file,
        "\nCLASS {}: {count} active objects",
        class.full_name()
    )?;
    for object in objects.into_iter().take(2) {
        let owner = object.get("get_gameObject");
        writeln!(
            file,
            "  EXAMPLE on GameObject \"{}\" ({})",
            owner.map(Obj::name).unwrap_or_default(),
            object.class().full_name()
        )?;
        if let Some(names) = owner.and_then(component_names) {
            writeln!(file, "    Components: {names}")?;
        }
        write_fields(file, object)?;
    }
    Ok(())
}

fn component_names(object: Obj) -> Option<String> {
    let classes = classes().ok()?;
    let component = classes.component?.type_object()?;
    let get = classes
        .game_object?
        .method_prefix("GetComponents", &["Type"])
        .filter(|method| method.param_count() == 1)?;
    let components = get.call(object, &[component.into()]).ok()??.items();
    let names: Vec<String> = components
        .into_iter()
        .map(|component| component.class().full_name())
        .collect();
    Some(names.join(", "))
}

/// The fields of an object with their current values.
fn write_fields(file: &mut impl Write, object: Obj) -> io::Result<()> {
    let classes = object
        .class()
        .with_parents()
        .take_while(|class| !UNITY_BASES.contains(&class.name()));
    for field in classes.flat_map(Class::fields) {
        if field.is_static() {
            continue;
        }
        let (kind, name) = (type_name(field.type_info()), field.name());
        let value = value_text(object, field);
        writeln!(file, "    {kind} {name}{value}")?;
    }
    Ok(())
}

/// Only real object references are followed (no raw pointers, no structures).
fn value_text(object: Obj, field: FieldInfo) -> String {
    let Some(kind) = field.type_info().map(TypeInfo::kind) else {
        return String::new();
    };
    match kind {
        Kind::Bool => format!(" = {}", object.read::<u8>(field) != 0),
        Kind::Int => format!(" = {}", object.read::<i32>(field)),
        Kind::Uint => format!(" = {}", object.read::<u32>(field)),
        Kind::Float => format!(" = {}", object.read::<f32>(field)),
        Kind::Text | Kind::Object => reference_text(object.read(field), kind == Kind::Text),
        Kind::Other => " (not read)".to_owned(),
    }
}

fn reference_text(value: Option<Obj>, is_text: bool) -> String {
    let Some(value) = value else {
        return " = null".to_owned();
    };
    let class = value.class();
    let text = format!(" = <{}>", class.full_name());
    if is_text {
        return format!("{text} = \"{}\"", value.text());
    }
    let collection = classes().ok().and_then(|classes| classes.item_collection);
    if collection.is_some_and(|collection| collection.is_assignable_from(class)) {
        let (name, count) = (value.text_of("get_Name"), stacks(value).len());
        return format!("{text} -> ItemCollection \"{name}\" with {count} stacks");
    }
    text
}

fn write_image(file: &mut impl Write, image: Image) -> io::Result<()> {
    let name = image.name();
    let is_game = name.contains("Assembly-CSharp");
    let is_inventory_system = name.contains("UltimateInventorySystem");
    let is_controller = name.contains("Opsive.UltimateCharacterController.dll");
    if !is_game && !is_inventory_system && !is_controller {
        return Ok(());
    }
    writeln!(file, "\n##### {name}")?;
    for class in image.classes() {
        let name = class.name();
        // Definitions of generic types can crash the game.
        if name.is_empty() || name.starts_with('<') || name.contains('`') {
            continue;
        }
        let is_wanted = if is_controller {
            !class.is_generic() && CONTROLLER_CLASSES.contains(&name)
        } else {
            is_wanted(class, is_game, is_inventory_system)
        };
        if is_wanted {
            write_class(file, class)?;
        }
    }
    Ok(())
}

fn is_wanted(class: Class, is_game: bool, is_inventory_system: bool) -> bool {
    let name = class.name();
    let has_any = |parts: &[&str]| parts.iter().any(|part| name.contains(part));
    let is_listed =
        is_game && has_any(&GAME_CLASSES) && (!is_inventory_system || has_any(&INVENTORY_CLASSES));
    if !is_listed && name != "InventorySystemManager" {
        return false;
    }
    // Classes inside generic ones are generic too.
    !class
        .with_outer()
        .any(|class| class.is_generic() || class.name().contains('`'))
}

fn write_class(file: &mut impl Write, class: Class) -> io::Result<()> {
    let parent = class.parent().map(Class::full_name);
    let parent = parent.as_deref().unwrap_or("-");
    writeln!(file, "\nclass {} : {parent}", class.full_name())?;
    for field in class.fields() {
        let (prefix, offset) = if field.is_static() {
            ("static ", 0)
        } else {
            ("", field.offset())
        };
        let (kind, name) = (type_name(field.type_info()), field.name());
        writeln!(file, "  field {prefix}{kind} {name} @0x{offset:x}")?;
    }
    for method in class.methods() {
        writeln!(file, "  method {}", signature(method))?;
    }
    Ok(())
}

fn signature(method: Method) -> String {
    let params: Vec<String> = (0..method.param_count())
        .map(|index| {
            let kind = type_name(method.param(index));
            format!("{kind} {}", method.param_name(index))
        })
        .collect();
    format!(
        "{}{}{} {}({})",
        if method.is_static() { "static " } else { "" },
        if method.is_virtual() { "virtual " } else { "" },
        type_name(method.return_type()),
        method.name(),
        params.join(", ")
    )
}
