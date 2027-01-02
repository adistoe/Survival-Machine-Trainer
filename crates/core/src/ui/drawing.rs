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
use windows_sys::Win32::UI::WindowsAndMessaging::{
    IDC_HAND, LoadCursorW, SetCursor, WM_ERASEBKGND, WM_LBUTTONDBLCLK, WM_LBUTTONDOWN,
    WM_LBUTTONUP, WM_MOUSEMOVE, WM_SETCURSOR,
};

use super::controls::id;
use super::layout::Card;
use super::pages::Page;
use super::skin::on_text;
use super::{Ui, theme, with_ui};
use crate::lang::t;
use crate::win::Window;
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, Object, shrink};

/// The buttons in the accent color
const MAIN_ACTIONS: [u16; 4] = [id::SET_AMOUNT, id::ADD, id::SPAWN, id::REPAIR_MACHINE];

// Characters of the icon font
const PIN: &str = "\u{E718}";
const PINNED: &str = "\u{E840}";
const INFO: &str = "\u{E946}";
/// The right end of a button in the sidebar
const PIN_WIDTH: i32 = 40;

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
        if panel == self.side {
            canvas.fill(rect, &self.theme.sidebar);
            return;
        }
        canvas.fill(rect, &self.theme.background);
        for card in self.layout.cards.get().iter() {
            self.paint_card(canvas, card);
        }
        let line = Object::brush(theme::LINE);
        for &rect in self.layout.lines.get().iter() {
            canvas.fill(rect, &line);
        }
    }

    fn paint_card(&self, canvas: Canvas, card: &Card) {
        canvas.fill(card.rect, &self.theme.card);
        canvas.frame(card.rect, &Object::brush(theme::LINE));
        if card.head == 0 {
            return;
        }
        let mut head = shrink(card.rect, 1, 1);
        head.bottom = card.rect.top + card.head - 1;
        canvas.slanted_rect(head, self.s(HEAD_SLANT), theme::HEAD);
    }

    /// Draws a control that leaves this to its parent.
    pub fn draw_item(&self, item: &DRAWITEMSTRUCT) {
        match item.CtlType {
            ODT_COMBOBOX => self.draw_combo_entry(item),
            ODT_STATIC => Canvas(item.hDC).buffered(item.rcItem, |canvas| {
                self.draw_static(canvas, item.rcItem, Window(item.hwndItem));
            }),
            _ => {
                Canvas(item.hDC).buffered(item.rcItem, |canvas| {
                    self.draw_button(canvas, item);
                });
            }
        }
    }

    fn draw_static(&self, canvas: Canvas, rect: RECT, control: Window) {
        let mut heads = self.controls.heads.iter();
        if let Some(page) = heads.position(|&head| head == control) {
            self.draw_page_title(canvas, rect, Page::ALL[page]);
        } else if control == self.controls.title.title {
            self.draw_title(canvas, rect);
        } else if control == self.controls.title.notice {
            self.draw_notice(canvas, rect);
        } else {
            self.draw_info(canvas, rect, control);
        }
    }

    /// The title of a page and how many of its options are active.
    fn draw_page_title(&self, canvas: Canvas, rect: RECT, page: Page) {
        canvas.fill(rect, &self.theme.background);
        canvas.set_transparent();
        let format = DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        {
            let _font = canvas.select(&self.theme.title);
            canvas.set_text_color(theme::TEXT);
            canvas.text_in(rect, t(page.title()), format | DT_LEFT);
        }
        let count = self.active_count(page);
        if count == 0 {
            return;
        }
        let _font = canvas.select(&self.theme.font);
        let active = t(" active").trim_start();
        canvas.set_text_color(theme::MUTED);
        canvas.text_in(rect, active, format | DT_RIGHT);
        let mut badge = shrink(rect, 0, self.s(3));
        badge.right -= canvas.text_size(active).cx + self.s(6);
        badge.left = badge.right - self.s(24);
        self.draw_badge(canvas, badge, count);
    }

    /// The icon that shows an explanation.
    fn draw_info(&self, canvas: Canvas, rect: RECT, control: Window) {
        canvas.fill(rect, self.ground(control).1);
        canvas.set_transparent();
        canvas.set_text_color(theme::MUTED);
        let _font = canvas.select(&self.theme.icons);
        let format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        canvas.text_in(rect, INFO, format);
    }

    /// A page in the sidebar: its icon, a dot if something on it is active, and the pin.
    fn draw_nav(&self, canvas: Canvas, rect: RECT, page: Page, look: Look, has_focus: bool) {
        let is_visible = self.layout.is_visible(page);
        let is_pinned = self.layout.is_pinned(page);
        let is_hot = matches!(look, Look::Hot | Look::Down);
        let fill = match (is_visible, is_hot) {
            (true, true) => theme::HEAD_HOT,
            (true, false) => theme::HEAD,
            (false, true) => theme::ROW,
            (false, false) => theme::SIDEBAR,
        };
        canvas.slanted_rect(rect, self.s(HEAD_SLANT), fill);
        if is_visible {
            let right = rect.left + self.s(3);
            canvas.fill(RECT { right, ..rect }, &Object::brush(theme::ACCENT));
        }
        let color = if is_visible || is_hot {
            theme::TEXT
        } else {
            theme::MUTED
        };
        let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        let mut area = rect;
        area.left += self.s(12);
        area.right -= self.s(HEAD_SLANT + 4);
        {
            let _font = canvas.select(&self.theme.icons);
            canvas.set_text_color(color);
            canvas.text_in(area, page.icon(), format);
            if is_pinned || is_hot || has_focus {
                let pin = if is_pinned { PINNED } else { PIN };
                canvas.set_text_color(if is_pinned {
                    theme::ACCENT
                } else {
                    theme::MUTED
                });
                canvas.text_in(area, pin, format | DT_RIGHT);
            }
        }
        area.left += self.s(26);
        area.right -= self.s(24);
        if self.active_count(page) > 0 {
            let size = self.s(8);
            let top = i32::midpoint(rect.top, rect.bottom) - size / 2;
            let dot = RECT {
                left: area.right - size,
                top,
                right: area.right,
                bottom: top + size,
            };
            canvas.hexagon(dot, theme::BADGE);
        }
        area.right -= self.s(12);
        let _font = canvas.select(&self.theme.font);
        canvas.set_text_color(color);
        canvas.text_in(area, t(page.title()), format | DT_END_ELLIPSIS);
    }

    /// Tells guests that some options are locked.
    fn draw_notice(&self, canvas: Canvas, rect: RECT) {
        canvas.fill(rect, &self.theme.sidebar);
        canvas.frame(rect, &Object::brush(theme::BORDER));
        canvas.set_transparent();
        canvas.set_text_color(theme::TEXT);
        let format = DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        let mut area = shrink(rect, self.s(12), self.s(7));
        {
            let _font = canvas.select(&self.theme.icons);
            canvas.text_in(area, INFO, format);
        }
        area.left += self.s(26);
        area.right = rect.right - self.s(4);
        let middle = i32::midpoint(area.top, area.bottom);
        let format = format | DT_END_ELLIPSIS;
        let _font = canvas.select(&self.theme.font);
        let upper = RECT {
            bottom: middle,
            ..area
        };
        canvas.text_in(upper, t("You are not the host"), format);
        canvas.set_text_color(theme::MUTED);
        let lower = RECT {
            top: middle,
            ..area
        };
        canvas.text_in(lower, t("Limited options"), format);
    }

    /// The part of a page button that pins it.
    fn pin_rect(&self, button: Window) -> RECT {
        let rect = button.client_rect();
        RECT {
            left: rect.right - self.s(PIN_WIDTH),
            ..rect
        }
    }

    /// Gives the icons, the pins and the notice their explanations.
    pub fn show_hints(&self) {
        for (hint, tip) in &self.controls.groups.hints {
            tip.set(&hint.text(), hint.client_rect());
        }
        let bar = &self.controls.title;
        for (button, tip) in bar.nav.iter().zip(&bar.nav_tips) {
            let text = t("Keep this page open (Shift+click)");
            tip.set(text, self.pin_rect(*button));
        }
        let text = t(
            "The greyed out options only work for the host of the game. Your settings are kept and apply again when you are the host.",
        );
        bar.notice_tip.set(text, bar.notice.client_rect());
    }

    /// The name of the game, with one word in the accent color like in the logo of the game.
    fn draw_title(&self, canvas: Canvas, rect: RECT) {
        canvas.fill(rect, &self.theme.sidebar);
        canvas.set_transparent();
        let _font = canvas.select(&self.theme.title);
        let mut area = rect;
        for word in super::NAME.split_inclusive(' ') {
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
        let has_focus = item.itemState & (ODS_FOCUS | ODS_NOFOCUSRECT) == ODS_FOCUS;
        let mut slant = HEAD_SLANT;
        let page = |id: u16| Page::ALL.get(usize::from(id.checked_sub(id::PAGE)?));
        match item.CtlID as u16 {
            id::CLEAR_INVENTORY_SEARCH | id::CLEAR_ITEM_SEARCH | id::CLEAR_CATALOG_SEARCH => {
                self.draw_cross(canvas, item.rcItem, is_hot);
                return;
            }
            id if let Some(&page) = page(id) => {
                self.draw_nav(canvas, item.rcItem, page, look, has_focus);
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
        if has_focus {
            let mut area = shrink(item.rcItem, self.s(3), self.s(3));
            area.right -= self.s(slant);
            canvas.focus_rect(area);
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
        WM_LBUTTONUP => {
            with_ui(|ui| {
                let button = message.window;
                let is_page = ui.controls.title.nav.contains(&button);
                let x = i32::from(message.lparam as i16);
                let is_on_pin = is_page && x >= ui.pin_rect(button).left;
                ui.layout.on_pin.set(is_on_pin);
            });
            None
        }
        WM_ERASEBKGND => Some(1),
        // Fast clicks on plus and minus all count.
        WM_LBUTTONDBLCLK => Some(
            Message {
                id: WM_LBUTTONDOWN,
                ..message
            }
            .default(),
        ),
        _ => None,
    }
}

/// The messages of the status text, which can be clicked.
pub fn on_status(message: Message) -> Option<LRESULT> {
    if message.id != WM_SETCURSOR {
        return on_text(message);
    }
    // SAFETY: This is a cursor of Windows.
    unsafe { SetCursor(LoadCursorW(std::ptr::null_mut(), IDC_HAND)) };
    Some(1)
}
