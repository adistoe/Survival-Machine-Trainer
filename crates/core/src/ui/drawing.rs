//! Draws the background and the buttons.

use windows_sys::Win32::Foundation::{LRESULT, POINT, RECT};
use windows_sys::Win32::Graphics::Gdi::{
    DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_RIGHT, DT_SINGLELINE, DT_VCENTER,
};
use windows_sys::Win32::UI::Controls::{
    DRAWITEMSTRUCT, ODS_DISABLED, ODS_FOCUS, ODS_NOFOCUSRECT, ODS_SELECTED, WM_MOUSELEAVE,
};
use windows_sys::Win32::UI::Input::KeyboardAndMouse::{
    TME_LEAVE, TRACKMOUSEEVENT, TrackMouseEvent,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{WM_ERASEBKGND, WM_MOUSEMOVE};

use super::controls::id;
use super::layout::Section;
use super::options::OPTIONS;
use super::{Ui, theme, with_ui};
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, Object, shrink};

/// The buttons in blue
const MAIN_ACTIONS: [u16; 7] = [
    id::SET_AMOUNT,
    id::ADD,
    id::TELEPORT,
    id::BLUEPRINTS,
    id::SPAWN,
    id::REPAIR_MACHINE,
    id::KILL_ALL,
];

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
        let is_bar = panel == self.bar;
        let background = if is_bar {
            &self.theme.card
        } else {
            &self.theme.background
        };
        canvas.fill(rect, background);
        let line = Object::pen(theme::LINE);
        let _pen = canvas.select(&line);
        if is_bar {
            canvas.line((0, 0), (rect.right, 0));
            return;
        }
        for card in self.layout.cards.get().iter() {
            let _brush = canvas.select(if card.is_notice {
                &self.theme.notice
            } else {
                &self.theme.card
            });
            canvas.round_rect(card.rect, self.s(14));
            let RECT {
                left,
                top,
                right,
                bottom,
            } = card.rect;
            if bottom - top <= card.head + 2 {
                continue;
            }
            let y = top + card.head;
            canvas.line((left + 1, y), (right - 1, y));
            if let Some((x, end)) = card.divider {
                canvas.line((x, y + self.s(18)), (x, end));
            }
        }
    }

    pub fn draw_button(&self, item: &DRAWITEMSTRUCT) {
        let button = Window(item.hwndItem);
        let canvas = Canvas(item.hDC);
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
        let is_on_background = self.controls.groups.on_background.contains(&button);
        let brush = if is_on_background {
            &self.theme.background
        } else {
            &self.theme.card
        };
        canvas.fill(item.rcItem, brush);
        canvas.set_transparent();
        let text = button.text();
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
                let is_main = look != Look::Off && MAIN_ACTIONS.contains(&id);
                self.draw_plain_button(canvas, item.rcItem, &text, is_main, is_hot, look);
            }
        }
        if item.itemState & ODS_FOCUS != 0 && item.itemState & ODS_NOFOCUSRECT == 0 {
            canvas.focus_rect(shrink(item.rcItem, self.s(4), self.s(4)));
        }
    }

    /// Who can use the section and how many options are active.
    fn section_summary(&self, section: Section) -> String {
        if section == Section::Activity {
            return String::new();
        }
        let values = self.active_values();
        let options = OPTIONS.iter().filter(|option| option.section == section);
        let count = options.filter(|option| values.is_on(option.id)).count();
        let mut parts = Vec::new();
        if values.is_guest {
            parts.push(t("Greyed out: only for the host").to_owned());
        }
        if count > 0 {
            parts.push(format!("{count}{}", t(" active")));
        }
        parts.join(" · ")
    }

    /// The title of a section with an arrow and a summary.
    fn draw_section_head(
        &self,
        canvas: Canvas,
        rect: RECT,
        title: &str,
        section: Section,
        look: Look,
    ) {
        let highlight = match look {
            Look::Down => Some(theme::DOWN),
            Look::Hot => Some(theme::HOT),
            _ => None,
        };
        if let Some(color) = highlight {
            let fill = Object::brush(color);
            let (_brush, _pen) = (canvas.select(&fill), canvas.select_no_pen());
            let mut area = shrink(rect, self.s(4), self.s(4));
            area.right += 1;
            area.bottom += 1;
            canvas.round_rect(area, self.s(10));
        }
        self.draw_arrow(canvas, rect, self.layout.is_open(section));
        let format = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        let mut area = rect;
        area.left += self.s(44);
        {
            let _font = canvas.select(&self.theme.section);
            canvas.set_text_color(theme::TEXT);
            canvas.text_in(area, title, format | DT_LEFT);
        }
        area.right -= self.s(20);
        let _font = canvas.select(&self.theme.font);
        canvas.set_text_color(theme::MUTED);
        canvas.text_in(area, &self.section_summary(section), format | DT_RIGHT);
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
        let (x, y) = (rect.left + self.s(26), i32::midpoint(rect.top, rect.bottom));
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
        let (fill, line) = (Object::brush(theme::MUTED), Object::pen(theme::MUTED));
        let (_brush, _pen) = (canvas.select(&fill), canvas.select(&line));
        canvas.polygon(&points.map(|(x, y)| POINT { x, y }));
    }

    /// Rounded buttons: blue for the main actions, white for the rest.
    fn draw_plain_button(
        &self,
        canvas: Canvas,
        rect: RECT,
        text: &str,
        is_main: bool,
        is_hot: bool,
        look: Look,
    ) {
        let border = if is_hot {
            theme::BORDER_HOT
        } else {
            theme::BORDER
        };
        let (fill, line, text_color) = match (is_main, look) {
            (_, Look::Off) => (theme::BACKGROUND, theme::LINE, theme::TEXT_OFF),
            (true, Look::Down) => (theme::ACCENT_DOWN, theme::ACCENT_DOWN, theme::CARD),
            (true, Look::Hot) => (theme::ACCENT_HOT, theme::ACCENT_HOT, theme::CARD),
            (true, Look::Normal) => (theme::ACCENT, theme::ACCENT, theme::CARD),
            (false, Look::Down) => (theme::DOWN, border, theme::TEXT),
            (false, Look::Hot) => (theme::HOT, border, theme::TEXT),
            (false, Look::Normal) => (theme::CARD, border, theme::TEXT),
        };
        {
            let (fill, line) = (Object::brush(fill), Object::pen(line));
            let (_brush, _pen) = (canvas.select(&fill), canvas.select(&line));
            canvas.round_rect(rect, self.s(12));
        }
        let _font = canvas.select(if is_main {
            &self.theme.bold
        } else {
            &self.theme.font
        });
        canvas.set_text_color(text_color);
        let format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;
        canvas.text_in(shrink(rect, self.s(6), 0), text, format);
    }
}

/// The messages of the buttons.
pub fn on_button(message: Message) -> Option<LRESULT> {
    let button = message.window;
    match message.id {
        WM_MOUSEMOVE => {
            with_ui(|ui| {
                if ui.hot.replace(Some(button)) != Some(button) {
                    button.invalidate();
                    let mut track = TRACKMOUSEEVENT {
                        cbSize: size_of::<TRACKMOUSEEVENT>() as u32,
                        dwFlags: TME_LEAVE,
                        hwndTrack: button.0,
                        ..Default::default()
                    };
                    // SAFETY: The structure is complete.
                    unsafe { TrackMouseEvent(&mut track) };
                }
            });
            None
        }
        WM_MOUSELEAVE => {
            with_ui(|ui| {
                if ui.hot.get() == Some(button) {
                    ui.hot.set(None);
                }
            });
            button.invalidate();
            None
        }
        WM_ERASEBKGND => Some(1),
        _ => None,
    }
}
