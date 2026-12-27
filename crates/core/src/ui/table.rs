//! Tables with sortable columns.

use std::cell::Cell;
use std::cmp::Ordering;

use windows_sys::Win32::Graphics::Gdi::RDW_FRAME;
use windows_sys::Win32::UI::WindowsAndMessaging::{GetSystemMetrics, SM_CXVSCROLL};

use super::inventories::Data;
use super::state::State;
use super::theme::Theme;
use crate::game::inventories::{Stack, shown_name};
use crate::lang::t;
use crate::settings::Settings;
use crate::win::{List, compare_texts};

const DURABILITY: usize = 3;

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Content {
    Inventories,
    /// The items of the selected inventory
    Items,
    /// All items that can be added
    Catalog,
}

impl Content {
    /// Name in the settings
    fn key(self) -> &'static str {
        match self {
            Self::Inventories => "Inventories",
            Self::Items => "Items",
            Self::Catalog => "AddItems",
        }
    }

    pub fn titles(self) -> &'static [&'static str] {
        match self {
            Self::Inventories => &["Inventory", "Section", "Items"],
            Self::Items => &["Name", "ID", "Amount", "Durability"],
            Self::Catalog => &["Name", "ID"],
        }
    }

    /// The usual width of each column as a share of the table.
    fn shares(self) -> &'static [f64] {
        match self {
            Self::Inventories => &[0.60, 0.27, 0.12],
            Self::Items => &[0.35, 0.23, 0.17, 0.24],
            Self::Catalog => &[0.47, 0.52],
        }
    }

    pub fn cell(self, data: &Data, entry: usize, column: usize) -> String {
        let text = match self {
            Self::Inventories => data.collections.with(|all| {
                all.get(entry).map(|entry| match column {
                    0 => entry.inventory.clone(),
                    1 => entry.section.clone(),
                    _ => entry.count.to_string(),
                })
            }),
            Self::Items => data.stacks.with(|all| {
                all.get(entry).map(|entry| match column {
                    0 => shown_name(&entry.name, &entry.id).to_owned(),
                    1 => entry.id.clone(),
                    2 => entry.amount.to_string(),
                    _ => durability_text(entry),
                })
            }),
            Self::Catalog => data.definitions.with(|all| {
                all.get(entry).map(|entry| match column {
                    0 => shown_name(&entry.name, &entry.id).to_owned(),
                    _ => entry.id.clone(),
                })
            }),
        };
        text.unwrap_or_default()
    }

    /// The number of a cell in a column that is sorted by numbers. The outer `None` stands for
    /// columns with texts, the inner one for items without durability.
    fn number(self, data: &Data, entry: usize, column: usize) -> Option<Option<f64>> {
        match (self, column) {
            (Self::Inventories, 2) => Some(
                data.collections
                    .with(|all| all.get(entry).map(|entry| entry.count as f64)),
            ),
            (Self::Items, 2) => Some(
                data.stacks
                    .with(|all| all.get(entry).map(|entry| entry.amount.into())),
            ),
            (Self::Items, DURABILITY) => {
                Some(data.stacks.with(|all| durability_share(all.get(entry)?)))
            }
            _ => None,
        }
    }

    /// Sorts entries by a column. Items without durability always come last.
    fn sort(self, data: &Data, entries: &mut [usize], column: usize, descending: bool) {
        let direct = |order: Ordering| if descending { order.reverse() } else { order };
        if self.number(data, 0, column).is_some() {
            let number = |entry| self.number(data, entry, column).flatten();
            entries.sort_by(|&a, &b| match (number(a), number(b)) {
                (Some(a), Some(b)) => direct(a.total_cmp(&b)),
                (a, b) => b.is_some().cmp(&a.is_some()),
            });
            return;
        }
        let mut keys: Vec<(String, usize)> = entries
            .iter()
            .map(|&entry| (self.cell(data, entry, column), entry))
            .collect();
        keys.sort_by(|(a, _), (b, _)| direct(compare_texts(a, b)));
        for (entry, (_, sorted)) in entries.iter_mut().zip(keys) {
            *entry = sorted;
        }
    }
}

fn durability(stack: &Stack) -> Option<f32> {
    stack.durability.filter(|&durability| durability >= 0.0)
}

fn max_durability(stack: &Stack) -> Option<f32> {
    stack.max_durability.filter(|&max| max > 0.0)
}

fn durability_share(stack: &Stack) -> Option<f64> {
    let now = durability(stack)?;
    Some((now / max_durability(stack).unwrap_or(1.0)).into())
}

fn durability_text(stack: &Stack) -> String {
    match (durability(stack), max_durability(stack)) {
        (None, _) => String::new(),
        (Some(now), None) => format!("{}", now.round()),
        (Some(now), Some(max)) => {
            let percent = (now / max * 100.0).round();
            format!("{percent} %  ({}/{})", now.round(), max.round())
        }
    }
}

#[derive(Clone, Copy, Debug, PartialEq, Eq)]
struct Sorting {
    column: usize,
    descending: bool,
}

pub struct Table {
    pub content: Content,
    pub list: List,
    /// The entry in each row
    view: State<Vec<usize>>,
    /// The width of each column as a share of the table
    shares: State<Vec<f64>>,
    /// The widths from the last layout
    widths: State<Vec<i32>>,
    /// `None` for the usual order
    sorting: Cell<Option<Sorting>>,
    /// Code changes the rows, so selection events do not count.
    is_filling: Cell<bool>,
}

impl Table {
    /// Uses an empty list for the content.
    pub fn new(content: Content, list: List, settings: &Settings) -> Self {
        let key = content.key();
        let share = |(index, share): (usize, &f64)| {
            let default = (share * 1000.0) as i32;
            let saved = settings.int(&format!("{key}Column{index}"), default);
            f64::from(saved.clamp(20, 3000)) / 1000.0
        };
        let shares = content.shares().iter().enumerate().map(share).collect();
        for index in 0..content.titles().len() {
            list.insert_column(index, 50);
        }
        let column = usize::try_from(settings.int(&format!("{key}SortBy"), -1)).ok();
        let sorting = column
            .filter(|&column| column < content.titles().len())
            .map(|column| Sorting {
                column,
                descending: settings.flag(&format!("{key}SortDown"), false),
            });
        Self {
            content,
            list,
            view: State::default(),
            shares: State::new(shares),
            widths: State::default(),
            sorting: Cell::new(sorting),
            is_filling: Cell::new(false),
        }
    }

    pub fn is_filling(&self) -> bool {
        self.is_filling.get()
    }

    pub fn show_titles(&self) {
        for (index, title) in self.content.titles().iter().enumerate() {
            let arrow = match self.sorting.get() {
                Some(sorting) if sorting.column != index => "",
                Some(sorting) if sorting.descending => "↓ ",
                Some(_) => "↑ ",
                None => "",
            };
            self.list
                .set_column_title(index, &format!("{arrow}{}", t(title)));
        }
        self.list.redraw_all(RDW_FRAME);
    }

    pub fn selected_row(&self) -> Option<usize> {
        self.list.selected_row()
    }

    /// The entry in the selected row.
    pub fn selected(&self) -> Option<usize> {
        let row = self.selected_row()?;
        self.view.with(|view| view.get(row).copied())
    }

    /// The durability of the item in a row as a share and in numbers, if the column shows it.
    pub fn durability(&self, data: &Data, row: usize, column: usize) -> Option<(f64, String)> {
        if self.content != Content::Items || column != DURABILITY {
            return None;
        }
        let entry = self.view.with(|view| view.get(row).copied())?;
        data.stacks.with(|all| {
            let stack = all.get(entry)?;
            let (now, max) = (durability(stack)?, max_durability(stack)?);
            let numbers = format!("{}/{}", now.round(), max.round());
            Some(((now / max).into(), numbers))
        })
    }

    pub fn row_count(&self) -> usize {
        self.view.with(Vec::len)
    }

    pub fn select_row(&self, row: usize) {
        if row < self.row_count() {
            self.list.focus_row(row);
        }
    }

    /// Shows these entries and selects one of them without reporting it as a click. Only rows that
    /// differ are changed, so the table stays where it is while it refreshes; `to_top` scrolls up
    /// because other entries are shown.
    pub fn show(&self, data: &Data, mut view: Vec<usize>, selected: Option<usize>, to_top: bool) {
        const MANY: usize = 50;
        if let Some(Sorting { column, descending }) = self.sorting.get() {
            self.content.sort(data, &mut view, column, descending);
        }
        let was_filling = self.is_filling.replace(true);
        let list = self.list;
        let is_large = view.len().abs_diff(list.len()) > MANY;
        if is_large {
            list.set_redraw(false);
        }
        list.resize(view.len());
        for (row, &entry) in view.iter().enumerate() {
            for column in 0..self.content.titles().len() {
                list.set_cell(row, column, &self.content.cell(data, entry, column));
            }
        }
        if is_large {
            list.set_redraw(true);
            list.redraw_all(0);
        }
        let row = selected.and_then(|entry| view.iter().position(|&other| other == entry));
        let is_empty = view.is_empty();
        self.view.set(view);
        if self.selected_row() != row {
            list.select_none();
            if let Some(row) = row {
                self.select_row(row);
            }
        }
        if to_top && !is_empty {
            list.scroll_to_top();
        }
        self.is_filling.set(was_filling);
    }

    /// A click on a title: ascending, descending and back to the usual order.
    pub fn sort_by(&self, column: usize, data: &Data, settings: &Settings) {
        if column >= self.content.titles().len() {
            return;
        }
        let entry = self.selected();
        let sorting = match self.sorting.get() {
            Some(old) if old.column == column && old.descending => None,
            old => Some(Sorting {
                column,
                descending: old.is_some_and(|old| old.column == column),
            }),
        };
        self.sorting.set(sorting);
        let key = self.content.key();
        let number = sorting.map_or(-1, |sorting| sorting.column as i32);
        settings.set(&format!("{key}SortBy"), number);
        let is_descending = sorting.is_some_and(|sorting| sorting.descending);
        settings.set_flag(&format!("{key}SortDown"), is_descending);
        self.show_titles();
        let mut view = self.view.get().to_vec();
        view.sort_unstable();
        self.show(data, view, entry, true);
    }

    /// Takes over the widths that the user has changed.
    pub fn read_columns(&self) {
        let mut widths = self.widths.get().to_vec();
        let total: i32 = widths.iter().sum();
        if total == 0 {
            return;
        }
        let mut shares = self.shares.get().to_vec();
        let all: f64 = shares.iter().sum();
        for (index, (share, width)) in shares.iter_mut().zip(&mut widths).enumerate() {
            let now = self.list.column_width(index);
            if now != *width {
                *share = f64::from(now) * all / f64::from(total);
                *width = now;
            }
        }
        self.shares.set(shares);
        self.widths.set(widths);
    }

    /// The columns fill the table and keep the proportions the user gave them.
    pub fn fit_columns(&self, theme: &Theme) {
        let rect = self.list.rect();
        // SAFETY: Has no requirements.
        let scroll_bar = unsafe { GetSystemMetrics(SM_CXVSCROLL) };
        let width = rect.right - rect.left - scroll_bar - theme.scale(2);
        let share_width = |share: &f64| ((share * f64::from(width)) as i32).max(theme.scale(24));
        let widths: Vec<i32> = self
            .shares
            .with(|shares| shares.iter().map(share_width).collect());
        self.widths.set(widths.clone());
        for (index, width) in widths.into_iter().enumerate() {
            self.list.set_column_width(index, width);
        }
    }

    pub fn save_columns(&self, settings: &Settings) {
        self.read_columns();
        let key = self.content.key();
        self.shares.with(|shares| {
            for (index, share) in shares.iter().enumerate() {
                let share = (share * 1000.0).round() as i32;
                settings.set(&format!("{key}Column{index}"), share);
            }
        });
    }
}

#[cfg(test)]
mod tests {
    use std::ops::Deref;

    use super::*;
    use crate::game::inventories::{Collection, Definition};
    use crate::settings::testing::TempSettings;
    use crate::unity::Obj;
    use crate::win::testing::TempList;

    fn object(number: usize) -> Obj {
        Obj::invented(number).unwrap()
    }

    fn data() -> Data {
        let collection = |number, inventory: &str, section: &str, count| Collection {
            object: object(number),
            inventory: inventory.to_owned(),
            section: section.to_owned(),
            count,
        };
        let stack = |number, name: &str, id: &str, amount, durability, max_durability| Stack {
            object: object(number),
            name: name.to_owned(),
            id: id.to_owned(),
            amount,
            durability,
            max_durability,
        };
        let definition = |number, name: &str, id: &str| Definition {
            object: object(number),
            name: name.to_owned(),
            id: id.to_owned(),
        };
        let data = Data::default();
        data.collections.set(vec![
            collection(1, "Chest", "Default", 10),
            collection(2, "Player", "Hotbar", 9),
            collection(3, "Player", "Default", 0),
        ]);
        data.stacks.set(vec![
            stack(11, "Sword 10", "_Sword", 1, Some(30.0), Some(100.0)),
            stack(12, "Jam", "_Jam", 24, None, None),
            stack(13, "", "_Axe", 5, Some(90.0), Some(100.0)),
            stack(14, "Sword 9", "_Old", 100, Some(7.0), None),
        ]);
        data.definitions.set(vec![
            definition(21, "Apple", "_Material_Apple"),
            definition(22, "", "_Banner"),
        ]);
        data
    }

    fn sorted(content: Content, column: usize, descending: bool) -> Vec<usize> {
        let count = if content == Content::Items { 4 } else { 3 };
        let mut entries: Vec<usize> = (0..count).collect();
        content.sort(&data(), &mut entries, column, descending);
        entries
    }

    #[test]
    fn cells() {
        let data = data();
        assert_eq!(Content::Inventories.cell(&data, 0, 0), "Chest");
        assert_eq!(Content::Inventories.cell(&data, 0, 1), "Default");
        assert_eq!(Content::Inventories.cell(&data, 0, 2), "10");
        assert_eq!(Content::Catalog.cell(&data, 0, 0), "Apple");
        // No name known
        assert_eq!(Content::Catalog.cell(&data, 1, 0), "_Banner");
        assert_eq!(Content::Items.cell(&data, 2, 0), "_Axe");
        assert_eq!(Content::Items.cell(&data, 1, 2), "24");
        assert_eq!(Content::Items.cell(&data, 9, 0), "");
    }

    #[test]
    fn durability_cells() {
        let data = data();
        let cell = |entry| Content::Items.cell(&data, entry, DURABILITY);
        assert_eq!(cell(0), "30 %  (30/100)");
        // Does not wear out
        assert_eq!(cell(1), "");
        // Unknown maximum
        assert_eq!(cell(3), "7");
    }

    #[test]
    fn sorting() {
        // As numbers
        assert_eq!(sorted(Content::Inventories, 2, false), [2, 1, 0]);
        // Equal ones keep their order
        assert_eq!(sorted(Content::Inventories, 0, false), [0, 1, 2]);
        // 9 before 10
        assert_eq!(sorted(Content::Items, 0, false), [2, 1, 3, 0]);
        assert_eq!(sorted(Content::Items, 2, true), [3, 1, 2, 0]);
        // Without durability always last
        assert_eq!(sorted(Content::Items, DURABILITY, false), [0, 2, 3, 1]);
        assert_eq!(sorted(Content::Items, DURABILITY, true), [3, 2, 0, 1]);
    }

    struct TempTable {
        table: Table,
        settings: TempSettings,
        _list: TempList,
    }

    impl TempTable {
        fn new(content: Content) -> Self {
            let (list, settings) = (TempList::new(), TempSettings::new());
            Self {
                table: Table::new(content, list.0, &settings),
                settings,
                _list: list,
            }
        }

        fn rows(&self) -> Vec<usize> {
            self.table.view.get().to_vec()
        }
    }

    impl Deref for TempTable {
        type Target = Table;

        fn deref(&self) -> &Table {
            &self.table
        }
    }

    #[test]
    fn clicks_on_a_title() {
        let data = data();
        let table = TempTable::new(Content::Items);
        table.show(&data, vec![0, 1, 2, 3], Some(2), false);
        let click = |column| table.sort_by(column, &data, &table.settings);
        click(2);
        assert_eq!(table.rows(), [0, 2, 1, 3]);
        // The selected item stays selected.
        assert_eq!(table.selected(), Some(2));
        click(2);
        assert_eq!(table.rows(), [3, 1, 2, 0]);
        assert_eq!(table.settings.int("ItemsSortBy", -1), 2);
        assert_eq!(table.settings.int("ItemsSortDown", 0), 1);
        click(2);
        assert_eq!(table.rows(), [0, 1, 2, 3]);
        assert_eq!(table.selected(), Some(2));
        assert_eq!(table.settings.int("ItemsSortBy", 0), -1);
        click(9);
        assert_eq!(table.sorting.get(), None);
    }

    #[test]
    fn durability_bars() {
        let data = data();
        let table = TempTable::new(Content::Items);
        table.show(&data, vec![2, 1, 3], None, false);
        let (share, numbers) = table.durability(&data, 0, DURABILITY).unwrap();
        assert!((share - 0.9).abs() < 1e-6);
        assert_eq!(numbers, "90/100");
        assert_eq!(table.durability(&data, 0, 0), None);
        // Does not wear out
        assert_eq!(table.durability(&data, 1, DURABILITY), None);
        // Unknown maximum
        assert_eq!(table.durability(&data, 2, DURABILITY), None);
        assert_eq!(table.durability(&data, 9, DURABILITY), None);
    }

    #[test]
    fn refresh_keeps_the_selection() {
        let data = data();
        let table = TempTable::new(Content::Items);
        table.show(&data, vec![0, 1, 2, 3], Some(3), false);
        assert_eq!(table.selected(), Some(3));
        data.stacks.update(|stacks| stacks.remove(0));
        table.show(&data, vec![0, 1, 2], Some(2), false);
        assert_eq!(table.selected(), Some(2));
        assert_eq!(table.list.len(), 3);
        assert_eq!(table.list.cell(0, 0), "Jam");
        // Gone
        table.show(&data, vec![0, 1, 2], None, false);
        assert_eq!(table.selected(), None);
    }

    #[test]
    fn saved_sorting() {
        let (list, settings) = (TempList::new(), TempSettings::new());
        settings.set("InventoriesSortBy", 7);
        settings.set("InventoriesColumn0", 9999);
        let table = Table::new(Content::Inventories, list.0, &settings);
        assert_eq!(table.sorting.get(), None);
        assert_eq!(table.shares.with(|shares| shares[0]), 3.0);
    }
}
