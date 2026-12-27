//! Unlocks the blueprints.

use std::collections::BTreeSet;

use crate::lang::t;
use crate::log;
use crate::unity::{Arg, Class, Obj, all_loaded, classes, scene_objects};

const IS_UNLOCKED: &str = "IsRecipeUnlocked";

fn id_of(recipe: Obj) -> i32 {
    recipe.value("get_ID").unwrap_or(0)
}

/// Asks the game about a recipe; `fallback` is the answer if it does not reply.
fn ask(research: Obj, question: &str, recipe: Obj, fallback: bool) -> bool {
    let answer = research.call(question, &[recipe.into()]);
    answer.ok().flatten().map_or(fallback, Obj::unbox)
}

#[derive(Default)]
struct Unlocked {
    /// All recipes that can be unlocked
    recipes: Vec<Obj>,
    before: i32,
    added: i32,
    has_failed: bool,
}

fn unlock_recipes(research: Obj, all: Vec<Obj>) -> Unlocked {
    /// The size of the shared list
    const CAPACITY: i32 = 2000;
    let saved = research.get("GetSaveData");
    let before = saved.and_then(|saved| saved.value("get_Count"));
    let mut result = Unlocked {
        before: before.unwrap_or(CAPACITY),
        ..Unlocked::default()
    };
    for recipe in all {
        if id_of(recipe) == 0 || ask(research, "IsBasic", recipe, true) {
            continue;
        }
        result.recipes.push(recipe);
        if result.has_failed || ask(research, IS_UNLOCKED, recipe, true) {
            continue;
        }
        let has_space = result.before + result.added < CAPACITY;
        if has_space
            && research.call("UnlockDebug", &[recipe.into()]).is_ok()
            && ask(research, IS_UNLOCKED, recipe, false)
        {
            result.added += 1;
        } else {
            result.has_failed = true;
        }
    }
    result
}

fn running_quests(class: &str) -> Vec<Obj> {
    let quests = Class::find("", class).and_then(all_loaded);
    let mut quests = quests.unwrap_or_default();
    quests.retain(|quest| {
        // Active or visible
        let state = quest.field::<i32>("_subtaskState");
        state.is_some_and(|state| matches!(state.get(), 1 | 2))
    });
    quests
}

fn is_in_category(recipe: Obj, category: Option<Obj>) -> bool {
    let Some(own) = recipe.get("get_Category") else {
        return false;
    };
    let is_wanted = |other| Some(other) == category;
    is_wanted(own) || own.items_of("get_Parents").into_iter().any(is_wanted)
}

/// Whether a quest that searches for something accepts this recipe.
fn fits(quest: Obj, search_for: i32, recipe: Obj) -> bool {
    match search_for {
        // Any blueprint
        2 => true,
        3 => quest.object("craftingRecipe") == Some(recipe),
        4 => is_in_category(recipe, quest.object("craftingCategory")),
        _ => false,
    }
}

/// Recipes that running quests wait for.
fn quest_recipes(research: Obj, recipes: &[Obj]) -> BTreeSet<Obj> {
    let is_unlocked = |recipe: &Obj| ask(research, IS_UNLOCKED, *recipe, false);
    let wanted = running_quests("SubTaskFindOrCreateUnlocker")
        .into_iter()
        .filter_map(|quest| quest.object("itemRecipe"))
        .filter(|recipe| recipes.contains(recipe) && is_unlocked(recipe));
    let searched = running_quests("SubTaskFindData")
        .into_iter()
        .filter_map(|quest| {
            // The values below are places.
            let search_for = quest.field::<i32>("searchFor")?.get();
            let mut recipes = recipes.iter().copied();
            recipes.find(|recipe| fits(quest, search_for, *recipe) && is_unlocked(recipe))
        });
    wanted.chain(searched).collect()
}

/// Adds all recipes to the unlocked ones, which the host shares with all players and which are part
/// of the save. This is silent, a message per blueprint would flood the screen. Only quests waiting
/// for a blueprint get the message of the game.
pub fn unlock_all() -> String {
    if let Err(error) = classes() {
        return error.to_string();
    }
    let research = Class::find("", "NetworkedResearchManager")
        .and_then(|class| scene_objects(class).first().copied());
    let get_recipes = Class::find(
        "Opsive.UltimateInventorySystem.Core",
        "InventorySystemManager",
    )
    .and_then(|class| class.method("GetAllCraftingrecipies", 0));
    let nothing = || t("No blueprints found. Load a save first.").to_owned();
    let Some((research, get_recipes)) = research.zip(get_recipes) else {
        return nothing();
    };
    if !research.is("get_HasStateAuthority") {
        return t("Only the host can unlock blueprints.").to_owned();
    }
    let all = get_recipes.call(Arg::NULL, &[]).ok().flatten();
    let result = unlock_recipes(research, all.map(Obj::items).unwrap_or_default());
    if result.recipes.is_empty() {
        return nothing();
    }
    // Quests that are already running only react to the message.
    let quest_recipes = quest_recipes(research, &result.recipes);
    for &recipe in &quest_recipes {
        let id = id_of(recipe);
        let args = [(&id).into(), (&false).into()];
        // An exception is already in the log.
        let _ = research.call("NotifyOfUnlockedRecipeRPC", &args);
    }
    let added = result.added;
    log!(
        "Blueprints: {} recipes, {} unlocked before, {added} added, {} quests informed{}",
        result.recipes.len(),
        result.before,
        quest_recipes.len(),
        if result.has_failed { ", stopped" } else { "" }
    );
    if result.has_failed {
        let text = t(" blueprints unlocked, then the game refused (see SMTrainer.log).");
        format!("{added}{text}")
    } else if added > 0 {
        format!("{added}{}", t(" blueprints unlocked for all players."))
    } else {
        t("All blueprints are already unlocked.").to_owned()
    }
}
