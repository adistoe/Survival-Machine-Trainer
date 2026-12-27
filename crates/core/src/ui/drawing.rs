//! Draws the background, the title and the buttons.

use windows_sys::Win32::Foundation::{COLORREF, LRESULT, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_RIGHT, DT_SINGLELINE, DT_VCENTER,
};
use windows_sys::Win32::UI::Controls::{
    DRAWITEMSTRUCT, ODS_DISABLED, ODS_FOCUS, ODS_NOFOCUSRECT, ODS_SELECTED, ODT_COMBOBOX,
    ODT_STATIC, WM_MOUSELEAVE,
};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    TME_LEAVE, TRACKMOUSEEVENT, TrackMouseEvent,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{WM_ERASEBKGND, WM_MOUSEMOVE};

use super::controls::id;
use super::layout::{Card, Section};
use super::options::OPTIONS;
use super::{Ui, theme, with_ui};
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, Object, shrink};

/// The buttons in the accent color
const MAIN_ACTIONS: [u16; 7] = [
    id::SET_AMOUNT,
    id::ADD,
    id::TELEPORT,
    id::BLUEPRINTS,
    id::SPAWN,
    id::REPAIR_MACHINE,
    id::KILL_ALL,
];

/// How far the side of a title row leans
const HEAD_SLANT: i32 = 12;
const BUTTON_SLANT: i32 = 7;

#[derive(Clone, Copy, PartialEq, Eq)]
enum Look {
    Normal,
    Hot,
    Down,
    Off,
}

impl Ui {
    pub fn paint_panel(&self, panel: Window, canvas: Canvas) {
        let rect = panel.client_rect();
        if panel == self.bar {
            canvas.fill(rect, &self.theme.card);
            let line = Object::pen(theme::LINE);
            let _pen = canvas.select(&line);
            canvas.line((0, 0), (rect.right, 0));
            return;
        }
        canvas.fill(rect, &self.theme.background);
        for card in self.layout.cards.get().iter() {
            self.paint_card(canvas, card);
        }
    }

    fn paint_card(&self, canvas: Canvas, card: &Card) {
        let (fill, border) = if card.is_notice {
            (&self.theme.notice, theme::ACCENT_DOWN)
        } else {
            (&self.theme.card, theme::LINE)
        };
        canvas.fill(card.rect, fill);
        canvas.frame(card.rect, &Object::brush(border));
        if card.is_notice {
            return;
        }
        let mut head = shrink(card.rect, 1, 1);
        head.bottom = card.rect.top + card.head - 1;
        canvas.slanted_rect(head, self.s(HEAD_SLANT), theme::HEAD);
        if let Some((x, end)) = card.divider {
            let line = Object::pen(theme::LINE);
            let _pen = canvas.select(&line);
            canvas.line((x, card.rect.top + card.head + self.s(8)), (x, end));
        }
    }

    /// Draws a control that leaves this to its parent.
    pub fn draw_item(&self, item: &DRAWITEMSTRUCT) {
        match item.CtlType {
            ODT_COMBOBOX => self.draw_combo_entry(item),
            ODT_STATIC => Canvas(item.hDC).buffered(item.rcItem, |canvas| {
                self.draw_title(canvas, item.rcItem);
            }),
            _ => {
                Canvas(item.hDC).buffered(item.rcItem, |canvas| {
                    self.draw_button(canvas, item);
                });
            }
        }
    }

    /// The name of the trainer, with one word in the accent color like in the logo of the game.
    fn draw_title(&self, canvas: Canvas, rect: RECT) {
        canvas.fill(rect, &self.theme.background);
        canvas.set_transparent();
        let _font = canvas.select(&self.theme.title);
        let mut area = rect;
        for word in super::TITLE.split_inclusive(' ') {
            canvas.set_text_color(if word.trim_end() == "Machine" {
                theme::ACCENT
            } else {
                theme::TEXT
            });
            let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
            canvas.text_in(area, word, format);
            area.left += canvas.text_size(word).cx;
        }
    }

    fn draw_button(&self, canvas: Canvas, item: &DRAWITEMSTRUCT) {
        let button = Window(item.hwndItem);
        let is_hot = self.hot.get() == Some(button);
        let look = if item.itemState & ODS_DISABLED != 0 {
            Look::Off
        } else if item.itemState & ODS_SELECTED != 0 {
            Look::Down
        } else if is_hot {
            Look::Hot
        } else {
            Look::Normal
        };
        canvas.fill(item.rcItem, self.ground(button).1);
        canvas.set_transparent();
        let text = button.text();
        let mut slant = HEAD_SLANT;
        match item.CtlID as u16 {
            id::CLEAR_INVENTORY_SEARCH | id::CLEAR_ITEM_SEARCH | id::CLEAR_CATALOG_SEARCH => {
                self.draw_cross(canvas, item.rcItem, is_hot);
                return;
            }
            id::SECTION_PLAYER => {
                self.draw_section_head(canvas, item.rcItem, &text, Section::Player, look);
            }
            id::SECTION_WORLD => {
                self.draw_section_head(canvas, item.rcItem, &text, Section::World, look);
            }
            id::SECTION_ACTIVITY => {
                self.draw_section_head(canvas, item.rcItem, &text, Section::Activity, look);
            }
            id => {
                slant = BUTTON_SLANT;
                self.draw_plain_button(
                    canvas,
                    item.rcItem,
                    &text,
                    MAIN_ACTIONS.contains(&id),
                    look,
                );
            }
        }
        if item.itemState & ODS_FOCUS != 0 && item.itemState & ODS_NOFOCUSRECT == 0 {
            let mut area = shrink(item.rcItem, self.s(3), self.s(3));
            area.right -= self.s(slant);
            canvas.focus_rect(area);
        }
    }

    /// How many options of a section are active.
    fn active_count(&self, section: Section) -> usize {
        let values = self.active_values();
        let options = OPTIONS.iter().filter(|option| option.section == section);
        options.filter(|option| values.is_on(option.id)).count()
    }

    /// The title of a section with an arrow, who can use it and how many options are active.
    fn draw_section_head(
        &self,
        canvas: Canvas,
        rect: RECT,
        title: &str,
        section: Section,
        look: Look,
    ) {
        let color = match look {
            Look::Down => theme::HEAD_DOWN,
            Look::Hot => theme::HEAD_HOT,
            _ => theme::HEAD,
        };
        canvas.slanted_rect(rect, self.s(HEAD_SLANT), color);
        self.draw_arrow(canvas, rect, self.layout.is_open(section));
        let format = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        let mut area = rect;
        area.left += self.s(30);
        {
            let _font = canvas.select(&self.theme.section);
            canvas.set_text_color(theme::TEXT);
            canvas.text_in(area, title, format | DT_LEFT);
        }
        if section == Section::Activity {
            return;
        }
        area.right -= self.s(HEAD_SLANT + 8);
        let _font = canvas.select(&self.theme.font);
        let count = self.active_count(section);
        if count > 0 {
            let active = t(" active").trim_start();
            canvas.set_text_color(theme::MUTED);
            canvas.text_in(area, active, format | DT_RIGHT);
            area.right -= canvas.text_size(active).cx + self.s(6);
            let mut badge = shrink(area, 0, self.s(4));
            badge.left = badge.right - self.s(24);
            self.draw_badge(canvas, badge, count);
            area.right = badge.left - self.s(12);
        }
        if self.options.guest.get().is_some() {
            canvas.set_text_color(theme::MUTED);
            let text = t("Greyed out: only for the host");
            canvas.text_in(area, text, format | DT_RIGHT);
        }
    }

    fn draw_cross(&self, canvas: Canvas, rect: RECT, is_hot: bool) {
        let x = i32::midpoint(rect.left, rect.right);
        let y = i32::midpoint(rect.top, rect.bottom);
        let size = self.s(4);
        let line = Object::pen(if is_hot { theme::TEXT } else { theme::MUTED });
        let _pen = canvas.select(&line);
        // The end of a line is not drawn.
        canvas.line((x - size, y - size), (x + size + 1, y + size + 1));
        canvas.line((x - size, y + size), (x + size + 1, y - size - 1));
    }

    /// Points down when open and right when folded.
    fn draw_arrow(&self, canvas: Canvas, rect: RECT, is_open: bool) {
        let (x, y) = (rect.left + self.s(16), i32::midpoint(rect.top, rect.bottom));
        let size = self.s(5);
        let half = size / 2;
        let points = if is_open {
            [
                (x - size, y - half),
                (x + size, y - half),
                (x, y + half + 1),
            ]
        } else {
            [
                (x - half, y - size),
                (x - half, y + size),
                (x + half + 1, y),
            ]
        };
        canvas.shape(&points, theme::BADGE);
    }

    /// Slanted buttons: orange for the main actions, teal for the rest.
    fn draw_plain_button(&self, canvas: Canvas, rect: RECT, text: &str, is_main: bool, look: Look) {
        let (fill, text_color): (COLORREF, COLORREF) = match (is_main, look) {
            (_, Look::Off) => (theme::BUTTON_OFF, theme::TEXT_OFF),
            (true, Look::Down) => (theme::ACCENT_DOWN, theme::DARK_TEXT),
            (true, Look::Hot) => (theme::ACCENT_HOT, theme::DARK_TEXT),
            (true, Look::Normal) => (theme::ACCENT, theme::DARK_TEXT),
            (false, Look::Down) => (theme::BUTTON_DOWN, theme::TEXT),
            (false, Look::Hot) => (theme::BUTTON_HOT, theme::TEXT),
            (false, Look::Normal) => (theme::BUTTON, theme::TEXT),
        };
        let slant = self.s(BUTTON_SLANT);
        canvas.slanted_rect(rect, slant, fill);
        let _font = canvas.select(if is_main && look != Look::Off {
            &self.theme.bold
        } else {
            &self.theme.font
        });
        canvas.set_text_color(text_color);
        let format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
        let mut area = shrink(rect, self.s(4), 0);
        area.right -= slant / 2;
        canvas.text_in(area, text, format);
    }
}

/// Remembers the control under the mouse and draws it again when that changes.
pub fn follow_mouse(message: Message) {
    let control = message.window;
    with_ui(|ui| match message.id {
        WM_MOUSEMOVE if ui.hot.replace(Some(control)) != Some(control) => {
            control.invalidate();
            let mut track = TRACKMOUSEEVENT {
                cbSize: size_of::<TRACKMOUSEEVENT>() as u32,
                dwFlags: TME_LEAVE,
                hwndTrack: control.0,
                ..Default::default()
            };
            // SAFETY: The structure is complete.
            unsafe { TrackMouseEvent(&mut track) };
        }
        WM_MOUSELEAVE => {
            if ui.hot.get() == Some(control) {
                ui.hot.set(None);
            }
            control.invalidate();
        }
        _ => {}
    });
}

/// The messages of the buttons.
pub fn on_button(message: Message) -> Option<LRESULT> {
    match message.id {
        WM_MOUSEMOVE | WM_MOUSELEAVE => {
            follow_mouse(message);
            None
        }
        WM_ERASEBKGND => Some(1),
        _ => None,
    }
}
