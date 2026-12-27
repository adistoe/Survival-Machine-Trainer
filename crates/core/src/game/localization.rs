//! Translates item names with the localization of the game.
//!
//! The game translates item names via Unity Localization (`LocalizeItemView`). We read the same
//! settings (attribute name, key format, table) from one of the game's item views and query the
//! translation the same way.

use crate::log;
use crate::unity::{Arg, Class, Method, Obj, all_loaded, classes, new_text};

const TABLES: &str = "UnityEngine.Localization.Tables";

/// The language of the item names, in the order of the selection.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Language {
    #[default]
    AsInGame,
    German,
    English,
}

impl Language {
    pub const ALL: [Self; 3] = [Self::AsInGame, Self::German, Self::English];

    pub fn from_index(index: usize) -> Self {
        Self::ALL.get(index).copied().unwrap_or_default()
    }

    /// The code of a chosen language.
    fn code(self) -> Option<&'static str> {
        match self {
            Self::AsInGame => None,
            Self::German => Some("de"),
            Self::English => Some("en"),
        }
    }

    /// The code of the language, e.g. "de".
    pub(super) fn wanted_code(self) -> String {
        self.code().map_or_else(game_locale_code, str::to_owned)
    }

    /// The object of the game for a chosen language.
    pub(super) fn find_locale(self) -> Option<Obj> {
        find_locale(self.code()?)
    }
}

/// How the game looks up the names.
struct Setup {
    /// `TableReference`, a structure
    table: Vec<u8>,
    attribute: String,
    key_format: String,
    has_underscores: bool,
    string_class: Class,
    entry_from_text: Method,
    constructor: Method,
    get_text: Method,
}

#[derive(Default)]
enum State {
    #[default]
    New,
    Ready(Box<Setup>),
    Unavailable,
}

#[derive(Default)]
pub(super) struct Localization {
    state: State,
    fails: u32,
    hits: u32,
}

impl Localization {
    pub fn is_available(&self) -> bool {
        matches!(self.state, State::Ready(_))
    }

    /// The name of an item, `None` if there is no translation. The language is `locale`, or that of
    /// the game.
    pub fn translate(&mut self, definition: Obj, id: &str, locale: Option<Obj>) -> Option<String> {
        if matches!(self.state, State::New) {
            self.state = Setup::find().map_or(State::Unavailable, |s| State::Ready(Box::new(s)));
        }
        let State::Ready(setup) = &self.state else {
            return None;
        };
        let key = setup.key(definition, id);
        let Some(text) = setup.text(&key, locale) else {
            self.fails += 1;
            if self.fails > 15 && self.hits == 0 {
                self.state = State::Unavailable;
                log!("Localization disabled (only errors)");
            }
            return None;
        };
        if text.is_empty() || text.starts_with("No translation found") || text == key {
            return None;
        }
        self.hits += 1;
        if self.hits <= 3 {
            log!("Localization: {key} -> {text}");
        }
        Some(text)
    }
}

impl Setup {
    fn find() -> Option<Self> {
        let view_class = Class::find(
            "Opsive.UltimateInventorySystem.Integrations.UnityLocalization",
            "LocalizeItemView",
        );
        let entry_class = Class::find(TABLES, "TableEntryReference");
        let string_class = Class::find("UnityEngine.Localization", "LocalizedString");
        let (Some(view_class), Some(entry_class), Some(string_class)) =
            (view_class, entry_class, string_class)
        else {
            log!("Localization: classes missing");
            return None;
        };
        let entry_from_text = entry_class.method_prefix("op_Implicit", &["String"]);
        let constructor =
            string_class.method_prefix(".ctor", &["TableReference", "TableEntryReference"]);
        let get_text = string_class.method("GetLocalizedString", 0);
        let (Some(entry_from_text), Some(constructor), Some(get_text)) =
            (entry_from_text, constructor, get_text)
        else {
            log!("Localization: methods missing");
            return None;
        };
        let views = all_loaded(view_class).unwrap_or_default();
        let Some((view, table)) = views
            .into_iter()
            .find_map(|view| Some((view, table_of(view)?)))
        else {
            log!("Localization: no item view with a string table found");
            return None;
        };
        let setup = Self {
            table: table.unbox_bytes(),
            attribute: view.text_of("get_AttributeName"),
            key_format: view.text_of("get_KeyFormat"),
            has_underscores: view.is("get_ReplaceWhiteSpaceWithUnderscores"),
            string_class,
            entry_from_text,
            constructor,
            get_text,
        };
        log!(
            "Localization: table=\"{}\" attribute=\"{}\" format=\"{}\" underscores={}",
            struct_text(table, "get_TableCollectionName"),
            setup.attribute,
            setup.key_format,
            setup.has_underscores
        );
        Some(setup)
    }

    fn key(&self, definition: Obj, id: &str) -> String {
        let value = if self.attribute.is_empty() {
            None
        } else {
            attribute_value(definition, &self.attribute)
        };
        let value = value.filter(|value| !value.is_empty());
        let value = value.as_deref().unwrap_or(id);
        let key = if self.key_format.is_empty() {
            value.to_owned()
        } else {
            self.key_format.replacen("{0}", value, 1)
        };
        if self.has_underscores {
            key.replace(' ', "_")
        } else {
            key
        }
    }

    /// Asks the game for a text. `None` if a call failed, not if there is no translation.
    fn text(&self, key: &str, locale: Option<Obj>) -> Option<String> {
        let entry = self
            .entry_from_text
            .call(Arg::NULL, &[new_text(key).into()])
            .ok()??;
        let text = self.string_class.new_object()?;
        let mut table = self.table.clone();
        self.constructor
            .call(text, &[Arg::structure(&mut table), entry.data()])
            .ok()?;
        if let Some(locale) = locale {
            let set = self
                .string_class
                .method_prefix("set_LocaleOverride", &["Locale"]);
            // Without it, the text is in the language of the game.
            set.and_then(|set| set.call(text, &[locale.into()]).ok());
        }
        let translated = self.get_text.call(text, &[]).ok()?;
        Some(translated.map(Obj::text).unwrap_or_default())
    }
}

/// The table that a label of the game's inventory uses.
fn table_of(view: Obj) -> Option<Obj> {
    const LARGEST: usize = 256;
    let event = view.get("get_LocalizeStringEvent")?;
    let table = event
        .get("get_StringReference")?
        .get("get_TableReference")?;
    (1..=LARGEST)
        .contains(&table.class().value_size())
        .then_some(table)
}

/// The text from a getter of a boxed structure.
fn struct_text(value: Obj, getter: &str) -> String {
    let method = value.class().method(getter, 0);
    let text = method.and_then(|method| method.call(value.data(), &[]).ok().flatten());
    text.map(Obj::text).unwrap_or_default()
}

fn attribute_value(definition: Obj, name: &str) -> Option<String> {
    let find = definition
        .class()
        .method_prefix("TryGetAttribute", &["String"])?;
    let mut attribute: Option<Obj> = None;
    let with_inherited = true;
    let args = [
        new_text(name).into(),
        Arg::out(&mut attribute),
        (&with_inherited).into(),
    ];
    let is_found: bool = find.call_prefix(definition, &args).ok()??.unbox();
    let attribute = attribute.filter(|_| is_found)?;
    let getters = [
        "GetValueAsObject",
        "get_ValueAsObject",
        "GetValue",
        "get_Value",
    ];
    let value = getters.into_iter().find_map(|getter| {
        let method = attribute.class().method(getter, 0)?;
        method.call(attribute, &[]).ok().flatten()
    });
    let Some(value) = value else {
        crate::unity::log_once(&format!(
            "attribute value not readable ({})",
            attribute.class().full_name()
        ));
        return None;
    };
    if value.class().name() == "String" {
        return Some(value.text());
    }
    Some(value.text_of("ToString"))
}

fn settings(getter: &str) -> Option<Obj> {
    let class = Class::find("UnityEngine.Localization.Settings", "LocalizationSettings")?;
    class.method(getter, 0)?.call(Arg::NULL, &[]).ok().flatten()
}

fn find_locale(code: &str) -> Option<Obj> {
    let Some(provider) = settings("get_AvailableLocales") else {
        log!("Languages: AvailableLocales not found");
        return None;
    };
    let locales = provider.items_of("get_Locales").into_iter();
    let found = locales
        .map(|locale| (locale, locale_code(locale.get("get_Identifier"))))
        .find(|(_, other)| other.starts_with(code));
    log!("Language {code} in game: {}", found.is_some());
    found.map(|(locale, _)| locale)
}

/// The code of a `LocaleIdentifier` in lower case.
pub(super) fn locale_code(identifier: Option<Obj>) -> String {
    let code = identifier.map(|identifier| struct_text(identifier, "get_Code"));
    code.unwrap_or_default().to_ascii_lowercase()
}

/// The code of the language that the game currently uses.
fn game_locale_code() -> String {
    let locale = classes().ok().and_then(|_| settings("get_SelectedLocale"));
    locale_code(locale.and_then(|locale| locale.get("get_Identifier")))
}
