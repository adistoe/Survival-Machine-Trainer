//! Draws the controls that Windows would show in light colors: switches, fields, drop-down lists
//! and tables.

use windows_sys::Win32::Foundation::{LRESULT, RECT, SIZE};
use windows_sys::Win32::Graphics::Gdi::{
    BeginPaint, DT_CENTER, DT_END_ELLIPSIS, DT_LEFT, DT_NOPREFIX, DT_RIGHT, DT_SINGLELINE,
    DT_VCENTER, EndPaint, PAINTSTRUCT, RDW_FRAME,
};
use windows_sys::Win32::UI::Controls::{
    CDDS_ITEMPREPAINT, CDDS_POSTPAINT, CDDS_PREPAINT, CDIS_HOT, CDIS_SELECTED, CDRF_DODEFAULT,
    CDRF_NOTIFYITEMDRAW, CDRF_NOTIFYPOSTPAINT, CDRF_SKIPDEFAULT, DRAWITEMSTRUCT, NM_CUSTOMDRAW,
    NMCUSTOMDRAW, NMHDR, ODS_COMBOBOXEDIT, ODS_SELECTED, WM_MOUSELEAVE,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    BM_SETCHECK, CB_SETCURSEL, DefWindowProcW, HTCLIENT, PRF_CLIENT, WM_CAPTURECHANGED, WM_ENABLE,
    WM_ERASEBKGND, WM_KILLFOCUS, WM_LBUTTONDOWN, WM_LBUTTONUP, WM_MOUSEMOVE, WM_NCCALCSIZE,
    WM_NCHITTEST, WM_NCPAINT, WM_NOTIFY, WM_PAINT, WM_PRINTCLIENT, WM_SETFOCUS, WM_SETTEXT,
    WM_UPDATEUISTATE,
};

use super::drawing::follow_mouse;
use super::table::Table;
use super::{Ui, theme, with_ui};
use crate::win::common_controls::Message;
use crate::win::gdi::{Canvas, Object, WindowCanvas, shrink};
use crate::win::{Combo, List, Window};

const LINE_OF_TEXT: u32 = DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX;

/// The width of a switch without its text
const SWITCH: i32 = 30;

impl Ui {
    /// The background that a control lies on.
    pub fn ground(&self, control: Window) -> (u32, &Object) {
        let groups = &self.controls.groups;
        if groups.fields.contains(&control) {
            (theme::FIELD, &self.theme.field)
        } else if groups.on_background.contains(&control) {
            (theme::BACKGROUND, &self.theme.background)
        } else if groups.on_head.contains(&control) {
            (theme::HEAD, &self.theme.head)
        } else {
            (theme::CARD, &self.theme.card)
        }
    }

    pub fn text_size(&self, text: &str) -> SIZE {
        let screen = WindowCanvas::screen();
        let _font = screen.canvas.select(&self.theme.font);
        screen.canvas.text_size(text)
    }

    /// The width of a switch with its text.
    pub fn switch_width(&self, switch: Window) -> i32 {
        self.s(SWITCH + 10) + self.text_size(&switch.text()).cx
    }

    /// A check box as a switch.
    fn draw_switch(&self, canvas: Canvas, switch: Window) {
        let rect = switch.client_rect();
        canvas.fill(rect, self.ground(switch).1);
        let is_off = !switch.is_enabled();
        let is_hot = self.hot.get() == Some(switch);
        self.draw_track(canvas, rect, switch.is_checked(), is_hot, is_off);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(if is_off { theme::TEXT_OFF } else { theme::TEXT });
        let area = RECT {
            left: self.s(SWITCH + 7),
            ..rect
        };
        canvas.text_in(area, &switch.text(), LINE_OF_TEXT | DT_LEFT);
        if switch.shows_focus() {
            canvas.focus_rect(RECT {
                left: area.left - self.s(3),
                ..rect
            });
        }
    }

    /// A label.
    fn draw_text(&self, canvas: Canvas, label: Window) {
        let groups = &self.controls.groups;
        let title = &self.controls.title;
        let is_notice = label == self.controls.notice;
        let rect = label.client_rect();
        canvas.fill(
            rect,
            if is_notice {
                &self.theme.notice
            } else {
                self.ground(label).1
            },
        );
        let _font = canvas.select_font(label.font());
        canvas.set_transparent();
        canvas.set_text_color(if !label.is_enabled() {
            theme::TEXT_OFF
        } else if groups.muted.contains(&label) {
            theme::MUTED
        } else {
            theme::TEXT
        });
        let side = if label == title.language_label {
            DT_RIGHT
        } else {
            DT_LEFT
        };
        canvas.text_in(rect, &label.text(), LINE_OF_TEXT | side);
    }

    fn draw_track(&self, canvas: Canvas, rect: RECT, is_on: bool, is_hot: bool, is_off: bool) {
        let height = self.s(14);
        let top = (rect.bottom - height) / 2;
        let track = RECT {
            left: 0,
            top,
            right: self.s(SWITCH),
            bottom: top + height,
        };
        let (border, fill, knob) = match (is_on, is_off, is_hot) {
            (true, true, _) => (theme::BUTTON_OFF, theme::BUTTON_OFF, theme::TEXT_OFF),
            (false, true, _) => (theme::LINE, theme::CARD, theme::LINE),
            (true, _, true) => (theme::ACCENT_HOT, theme::ACCENT_HOT, theme::DARK_TEXT),
            (true, _, false) => (theme::ACCENT, theme::ACCENT, theme::DARK_TEXT),
            (false, _, true) => (theme::BORDER_HOT, theme::FIELD, theme::TEXT),
            (false, _, false) => (theme::BORDER, theme::FIELD, theme::MUTED),
        };
        canvas.leaning_rect(track, self.s(5), border);
        if fill != border {
            canvas.leaning_rect(shrink(track, self.s(2), self.s(1)), self.s(4), fill);
        }
        let mut place = shrink(track, self.s(4), self.s(3));
        if is_on {
            place.left = place.right - self.s(12);
        } else {
            place.right = place.left + self.s(12);
        }
        canvas.leaning_rect(place, self.s(3), knob);
    }

    /// Everything of an input field around its text.
    fn draw_field_border(&self, field: Window) {
        let target = WindowCanvas::with_border(field);
        let outer = field.rect();
        let rect = RECT {
            left: 0,
            top: 0,
            right: outer.right - outer.left,
            bottom: outer.bottom - outer.top,
        };
        target.canvas.exclude(self.text_area(rect));
        let color = if !field.is_enabled() {
            theme::LINE
        } else if field.has_focus() {
            theme::ACCENT
        } else {
            theme::BORDER
        };
        target.canvas.frame(rect, &Object::brush(color));
        target.canvas.fill(shrink(rect, 1, 1), &self.theme.field);
    }

    /// The part of an input field that holds the text, one line high.
    fn text_area(&self, field: RECT) -> RECT {
        let line = self.text_size("X").cy;
        let (width, height) = (field.right - field.left, field.bottom - field.top);
        let x = self.s(4).min(width / 2);
        let y = ((height - line) / 2).max(1).min(height / 2);
        shrink(field, x, y)
    }

    /// The hint of an empty field. Windows would draw it in a dark gray.
    fn draw_hint(&self, canvas: Canvas, field: Window) {
        let rect = field.client_rect();
        canvas.fill(rect, &self.theme.field);
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(theme::TEXT_OFF);
        canvas.text_in(rect, &field.hint(), LINE_OF_TEXT | DT_LEFT);
    }

    /// A closed drop-down list.
    fn draw_combo(&self, canvas: Canvas, combo: Window) {
        let rect = combo.client_rect();
        let is_enabled = combo.is_enabled();
        canvas.fill(rect, &self.theme.field);
        let color = if !is_enabled {
            theme::LINE
        } else if combo.has_focus() {
            theme::ACCENT
        } else if self.hot.get() == Some(combo) {
            theme::BORDER_HOT
        } else {
            theme::BORDER
        };
        canvas.frame(rect, &Object::brush(color));
        let (x, y) = (rect.right - self.s(13), rect.bottom / 2);
        let size = self.s(4);
        let arrow = [
            (x - size, y - size / 2),
            (x + size, y - size / 2),
            (x, y + size / 2 + 1),
        ];
        canvas.shape(
            &arrow,
            if is_enabled {
                theme::BADGE
            } else {
                theme::LINE
            },
        );
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(if is_enabled {
            theme::TEXT
        } else {
            theme::TEXT_OFF
        });
        let mut area = shrink(rect, self.s(7), 1);
        area.right = x - self.s(8);
        canvas.text_in(area, &combo.text(), LINE_OF_TEXT | DT_LEFT);
    }

    /// An entry of an open drop-down list.
    pub fn draw_combo_entry(&self, item: &DRAWITEMSTRUCT) {
        let combo = Combo(Window(item.hwndItem));
        if item.itemState & ODS_COMBOBOXEDIT != 0 {
            // The closed list draws itself as a whole.
            combo.0.invalidate();
            return;
        }
        let canvas = Canvas(item.hDC);
        let (fill, text) = if item.itemState & ODS_SELECTED != 0 {
            (theme::ACCENT, theme::DARK_TEXT)
        } else {
            (theme::FIELD, theme::TEXT)
        };
        canvas.fill(item.rcItem, &Object::brush(fill));
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(text);
        let area = shrink(item.rcItem, self.s(6), 0);
        let entry = combo.entry(item.itemID as usize);
        canvas.text_in(area, &entry, LINE_OF_TEXT | DT_LEFT);
    }

    /// The rows of a table, `None` for the activity.
    pub fn draw_rows(&self, list: List, table: Option<&Table>, draw: &NMCUSTOMDRAW) -> LRESULT {
        let result = match draw.dwDrawStage {
            CDDS_PREPAINT => CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT,
            // Windows would show lines between the columns below the rows.
            CDDS_POSTPAINT => {
                let mut rest = list.client_rect();
                rest.top = match list.len().checked_sub(1) {
                    Some(last) => list.row_rect(last).bottom,
                    None => list.header().client_rect().bottom,
                };
                Canvas(draw.hdc).fill(rest, &self.theme.card);
                CDRF_DODEFAULT
            }
            CDDS_ITEMPREPAINT => {
                let is_hot = draw.uItemState & CDIS_HOT != 0;
                self.draw_row(Canvas(draw.hdc), list, table, draw.dwItemSpec, is_hot);
                CDRF_SKIPDEFAULT
            }
            _ => CDRF_DODEFAULT,
        };
        result as LRESULT
    }

    fn draw_row(
        &self,
        canvas: Canvas,
        list: List,
        table: Option<&Table>,
        row: usize,
        is_hot: bool,
    ) {
        let mut rect = list.row_rect(row);
        rect.right = rect.right.max(list.client_rect().right);
        let is_selected = list.is_selected(row);
        let (fill, text) = if is_selected && list.has_focus() {
            (theme::ACCENT, theme::DARK_TEXT)
        } else if is_selected {
            (theme::ACCENT_DOWN, theme::DARK_TEXT)
        } else if is_hot {
            (theme::ROW_HOT, theme::TEXT)
        } else if row.is_multiple_of(2) {
            (theme::CARD, theme::TEXT)
        } else {
            (theme::ROW, theme::TEXT)
        };
        canvas.fill(rect, &Object::brush(fill));
        let _font = canvas.select(&self.theme.font);
        canvas.set_transparent();
        canvas.set_text_color(text);
        let mut left = rect.left;
        for column in 0..list.column_count() {
            let right = left + list.column_width(column);
            let cell = shrink(
                RECT {
                    left,
                    right,
                    ..rect
                },
                self.s(6),
                0,
            );
            left = right;
            let durability = table.and_then(|table| table.durability(&self.data, row, column));
            if let Some((share, numbers)) = durability {
                self.draw_durability(canvas, cell, share, &numbers);
            } else {
                canvas.text_in(cell, &list.cell(row, column), LINE_OF_TEXT | DT_LEFT);
            }
        }
    }

    /// A bar with the numbers next to it, or only the numbers in a narrow column.
    fn draw_durability(&self, canvas: Canvas, cell: RECT, share: f64, numbers: &str) {
        // The widest usual numbers, so that all bars end at the same place
        let room = canvas
            .text_size("000/000")
            .cx
            .max(canvas.text_size(numbers).cx);
        let mut bar = cell;
        bar.right = cell.right - room - self.s(6);
        if bar.right - bar.left < self.s(20) {
            canvas.text_in(cell, numbers, LINE_OF_TEXT | DT_LEFT);
            return;
        }
        canvas.text_in(cell, numbers, LINE_OF_TEXT | DT_RIGHT);
        let middle = i32::midpoint(cell.top, cell.bottom);
        bar.top = middle - self.s(3);
        bar.bottom = bar.top + self.s(6);
        canvas.fill(bar, &self.theme.field);
        let inside = shrink(bar, 1, 1);
        let width = f64::from(inside.right - inside.left) * share.clamp(0.0, 1.0);
        let filled = RECT {
            right: inside.left + width.round() as i32,
            ..inside
        };
        canvas.fill(filled, &Object::brush(theme::BADGE));
    }

    /// The column at this position.
    fn title_at(&self, header: Window, x: i32) -> Option<usize> {
        let tables = self.tables();
        let list = tables
            .iter()
            .find(|table| table.list.header() == header)?
            .list;
        let mut right = 0;
        (0..list.column_count()).find(|&column| {
            right += list.column_width(column);
            x < right
        })
    }

    /// The titles of the columns.
    fn draw_column_titles(&self, list: List, draw: &NMCUSTOMDRAW) -> LRESULT {
        let canvas = Canvas(draw.hdc);
        let result = match draw.dwDrawStage {
            CDDS_PREPAINT => CDRF_NOTIFYITEMDRAW | CDRF_NOTIFYPOSTPAINT,
            CDDS_ITEMPREPAINT => {
                let is_down = draw.uItemState & CDIS_SELECTED != 0;
                let is_hot = self.hot.get() == Some(Window(draw.hdr.hwndFrom))
                    && self.hot_title.get() == Some(draw.dwItemSpec);
                let fill = Object::brush(if is_down {
                    theme::HEAD_DOWN
                } else if is_hot {
                    theme::ROW_HOT
                } else {
                    theme::CARD
                });
                canvas.buffered(draw.rc, |canvas| {
                    canvas.fill(draw.rc, &fill);
                    self.draw_title_lines(canvas, draw.rc, true);
                    let _font = canvas.select(&self.theme.font);
                    canvas.set_transparent();
                    canvas.set_text_color(theme::MUTED);
                    let title = list.column_title(draw.dwItemSpec);
                    let area = shrink(draw.rc, self.s(6), 0);
                    canvas.text_in(area, &title, LINE_OF_TEXT | DT_LEFT);
                });
                CDRF_SKIPDEFAULT
            }
            // Next to the last column
            CDDS_POSTPAINT => {
                let columns = 0..list.column_count();
                let mut rest = Window(draw.hdr.hwndFrom).client_rect();
                rest.left = columns.map(|column| list.column_width(column)).sum();
                canvas.fill(rest, &self.theme.card);
                self.draw_title_lines(canvas, rest, false);
                CDRF_DODEFAULT
            }
            _ => CDRF_DODEFAULT,
        };
        result as LRESULT
    }

    fn draw_title_lines(&self, canvas: Canvas, rect: RECT, has_next: bool) {
        let line = Object::pen(theme::LINE);
        let _pen = canvas.select(&line);
        canvas.line((rect.left, rect.bottom - 1), (rect.right, rect.bottom - 1));
        if has_next {
            let (x, margin) = (rect.right - 1, self.s(5));
            canvas.line((x, rect.top + margin), (x, rect.bottom - margin));
        }
    }

    /// The number of active options.
    pub fn draw_badge(&self, canvas: Canvas, rect: RECT, number: usize) {
        canvas.hexagon(rect, theme::BADGE);
        let _font = canvas.select(&self.theme.bold);
        canvas.set_text_color(theme::DARK_TEXT);
        let format = DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX;
        canvas.text_in(rect, &number.to_string(), format);
    }
}

/// Answers `WM_PAINT`.
fn paint(control: Window, draw: impl FnOnce(Canvas)) -> LRESULT {
    let mut paint = PAINTSTRUCT::default();
    // SAFETY: Begin and end belong together.
    let canvas = Canvas(unsafe { BeginPaint(control.0, &mut paint) });
    let rect = control.client_rect();
    canvas.buffered(rect, draw);
    // SAFETY: See above.
    unsafe { EndPaint(control.0, &paint) };
    0
}

/// The messages of the input fields. They have no border of Windows, only a margin that is drawn
/// here.
pub fn on_field(message: Message) -> Option<LRESULT> {
    match message.id {
        WM_NCCALCSIZE => with_ui(|ui| {
            // SAFETY: Both forms of this message start with the rectangle of the window.
            let rect = unsafe { &mut *(message.lparam as *mut RECT) };
            *rect = ui.text_area(*rect);
            0
        }),
        WM_NCPAINT => with_ui(|ui| {
            ui.draw_field_border(message.window);
            0
        }),
        WM_PAINT => with_ui(|ui| {
            let field = message.window;
            paint(field, |canvas| {
                if field.text().is_empty() {
                    return ui.draw_hint(canvas, field);
                }
                canvas.fill(field.client_rect(), &ui.theme.field);
                let print = Message {
                    id: WM_PRINTCLIENT,
                    wparam: canvas.0 as usize,
                    lparam: PRF_CLIENT as isize,
                    ..message
                };
                print.default();
            })
        }),
        WM_ERASEBKGND => Some(1),
        // A click into the margin counts as well.
        WM_NCHITTEST => Some(HTCLIENT as LRESULT),
        WM_SETFOCUS | WM_KILLFOCUS | WM_ENABLE => {
            let result = message.default();
            message.window.redraw_all(RDW_FRAME);
            Some(result)
        }
        _ => None,
    }
}

/// The messages of the switches.
pub fn on_switch(message: Message) -> Option<LRESULT> {
    let switch = message.window;
    match message.id {
        WM_PAINT => with_ui(|ui| paint(switch, |canvas| ui.draw_switch(canvas, switch))),
        WM_ERASEBKGND => Some(1),
        WM_MOUSEMOVE | WM_MOUSELEAVE => {
            follow_mouse(message);
            None
        }
        BM_SETCHECK | WM_SETFOCUS | WM_KILLFOCUS | WM_ENABLE | WM_SETTEXT | WM_UPDATEUISTATE => {
            let result = message.default();
            switch.invalidate();
            Some(result)
        }
        _ => None,
    }
}

/// The messages of the labels.
pub fn on_text(message: Message) -> Option<LRESULT> {
    let label = message.window;
    match message.id {
        WM_PAINT => with_ui(|ui| paint(label, |canvas| ui.draw_text(canvas, label))),
        WM_ERASEBKGND => Some(1),
        WM_SETTEXT => {
            // Only keeps the text. The control itself would draw it at once.
            // SAFETY: The parameters are those of the message.
            let result =
                unsafe { DefWindowProcW(label.0, message.id, message.wparam, message.lparam) };
            label.invalidate();
            Some(result)
        }
        _ => None,
    }
}

/// The messages of the drop-down lists.
pub fn on_combo(message: Message) -> Option<LRESULT> {
    let combo = message.window;
    match message.id {
        WM_PAINT => with_ui(|ui| paint(combo, |canvas| ui.draw_combo(canvas, combo))),
        WM_ERASEBKGND => Some(1),
        WM_MOUSEMOVE | WM_MOUSELEAVE => {
            follow_mouse(message);
            None
        }
        // Windows draws some of these changes at once.
        WM_LBUTTONDOWN | WM_LBUTTONUP | WM_CAPTURECHANGED | WM_SETFOCUS | WM_KILLFOCUS
        | WM_ENABLE | CB_SETCURSEL => {
            let result = message.default();
            combo.invalidate();
            Some(result)
        }
        _ => None,
    }
}

/// The messages of the column titles. Windows does not tell which one is under the mouse.
pub fn on_titles(message: Message) -> Option<LRESULT> {
    let header = message.window;
    match message.id {
        WM_MOUSEMOVE => {
            let x = i32::from(message.lparam as i16);
            with_ui(|ui| {
                let title = ui.title_at(header, x);
                if ui.hot_title.replace(title) != title {
                    header.invalidate();
                }
            });
            follow_mouse(message);
        }
        WM_MOUSELEAVE => follow_mouse(message),
        WM_ERASEBKGND => return Some(1),
        _ => {}
    }
    None
}

/// The messages of the tables. The titles of the columns report to their table.
pub fn on_list(message: Message) -> Option<LRESULT> {
    if message.id != WM_NOTIFY {
        return None;
    }
    // SAFETY: Every notification starts with this structure.
    let header = unsafe { &*(message.lparam as *const NMHDR) };
    if header.code != NM_CUSTOMDRAW {
        return None;
    }
    // SAFETY: This notification has this structure.
    let draw = unsafe { &*(message.lparam as *const NMCUSTOMDRAW) };
    with_ui(|ui| ui.draw_column_titles(List(message.window), draw))
}
