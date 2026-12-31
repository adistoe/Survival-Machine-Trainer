//! The pages of the sidebar with their sections.

use super::Ui;
use super::options::OPTIONS;

/// The numbers are part of the settings.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Page {
    Inventories,
    Player,
    Machine,
    Zombies,
    World,
    Activity,
    Settings,
}

impl Page {
    pub const COUNT: usize = 7;
    /// In the order of the sidebar
    pub const ALL: [Self; Self::COUNT] = [
        Self::Inventories,
        Self::Player,
        Self::Machine,
        Self::Zombies,
        Self::World,
        Self::Activity,
        Self::Settings,
    ];

    pub fn title(self) -> &'static str {
        match self {
            Self::Inventories => "Inventories",
            Self::Player => "Player",
            Self::Machine => "Machine",
            Self::Zombies => "Zombies",
            Self::World => "World",
            Self::Activity => "Activity",
            Self::Settings => "Settings",
        }
    }

    /// A character of the icon font.
    pub fn icon(self) -> &'static str {
        match self {
            Self::Inventories => "\u{E7B8}",
            Self::Player => "\u{E77B}",
            Self::Machine => "\u{E804}",
            Self::Zombies => "\u{EBE8}",
            Self::World => "\u{E706}",
            Self::Activity => "\u{E81C}",
            Self::Settings => "\u{E713}",
        }
    }

    pub fn sections(self) -> &'static [Section] {
        match self {
            Self::Inventories => &[Section::Inventories],
            Self::Player => &[
                Section::Health,
                Section::Movement,
                Section::Weapons,
                Section::Blueprints,
            ],
            Self::Machine => &[Section::Condition, Section::Drive],
            Self::Zombies => &[Section::Nearby, Section::Spawn],
            Self::World => &[Section::World],
            Self::Activity => &[Section::Activity],
            Self::Settings => &[Section::Settings],
        }
    }

    /// The key in the settings that tells whether it is pinned.
    pub fn key(self) -> String {
        format!("Pinned{}", self as usize)
    }
}

/// The controls of a card, or of the three tables.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Section {
    Inventories,
    Health,
    Movement,
    Weapons,
    Blueprints,
    Condition,
    Drive,
    Nearby,
    Spawn,
    World,
    Activity,
    Settings,
}

impl Section {
    pub const COUNT: usize = 12;

    /// The title above the card, empty if that of the page is enough.
    pub fn title(self) -> &'static str {
        match self {
            Self::Health => "Health and stamina",
            Self::Movement => "Movement",
            Self::Weapons => "Weapons and tools",
            Self::Blueprints => "Blueprints",
            Self::Condition => "Condition",
            Self::Drive => "Speed, fuel and heat",
            Self::Nearby => "Zombies nearby",
            Self::Spawn => "Spawn zombies",
            Self::Inventories | Self::World | Self::Activity | Self::Settings => "",
        }
    }
}

impl Ui {
    /// How many options of a page are active.
    pub fn active_count(&self, page: Page) -> usize {
        let values = self.active_values();
        OPTIONS
            .iter()
            .filter(|option| page.sections().contains(&option.section))
            .filter(|option| values.is_on(option.id))
            .count()
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::lang::testing::is_translated;

    #[test]
    fn every_section_is_on_one_page() {
        let sections = Page::ALL.iter().flat_map(|page| page.sections());
        let numbers: Vec<usize> = sections.map(|&section| section as usize).collect();
        // The titles and controls are stored in this order.
        assert_eq!(numbers, (0..Section::COUNT).collect::<Vec<_>>());
    }

    #[test]
    fn pages_are_in_order() {
        let mut pages = Page::ALL.iter().enumerate();
        assert!(pages.all(|(index, &page)| index == page as usize));
    }

    #[test]
    fn titles_are_translated() {
        let sections = Page::ALL.iter().flat_map(|page| page.sections());
        let titles = sections.map(|section| section.title());
        for title in titles.chain(Page::ALL.map(Page::title)) {
            assert!(title.is_empty() || is_translated(title), "{title}");
        }
    }
}
