//! Tables (list views).

use std::ops::Deref;

use trainer_common::wide::{from_wide, wide};
use windows_sys::Win32::Foundation::{COLORREF, HWND, LPARAM, RECT, WPARAM};
use windows_sys::Win32::UI::Controls::{
    HDM_GETITEMCOUNT, LVCF_TEXT, LVCF_WIDTH, LVCOLUMNW, LVIF_TEXT, LVIR_BOUNDS, LVIS_FOCUSED,
    LVIS_SELECTED, LVITEMW, LVM_DELETEITEM, LVM_ENSUREVISIBLE, LVM_GETCOLUMNW, LVM_GETCOLUMNWIDTH,
    LVM_GETHEADER, LVM_GETITEMCOUNT, LVM_GETITEMRECT, LVM_GETITEMSTATE, LVM_GETITEMTEXTW,
    LVM_GETNEXTITEM, LVM_INSERTCOLUMNW, LVM_INSERTITEMW, LVM_SETBKCOLOR, LVM_SETCOLUMNW,
    LVM_SETCOLUMNWIDTH, LVM_SETEXTENDEDLISTVIEWSTYLE, LVM_SETITEMSTATE, LVM_SETITEMTEXTW,
    LVM_SETSELECTIONMARK, LVNI_SELECTED,
};

use super::Window;

#[derive(Clone, Copy, Debug)]
pub struct List(pub Window);

impl Deref for List {
    type Target = Window;

    fn deref(&self) -> &Window {
        &self.0
    }
}

impl List {
    /// Sends a message with a structure that Windows reads or fills.
    fn send_struct<T>(self, message: u32, wparam: WPARAM, data: &mut T) -> isize {
        // SAFETY: Every message below gets the structure that belongs to it.
        unsafe { self.0.send(message, wparam, (&raw mut *data) as LPARAM) }
    }

    pub fn set_extended_style(self, style: u32) {
        self.send_number(LVM_SETEXTENDEDLISTVIEWSTYLE, 0, style as LPARAM);
    }

    /// The color below the rows.
    pub fn set_background(self, color: COLORREF) {
        self.send_number(LVM_SETBKCOLOR, 0, color as LPARAM);
    }

    pub fn insert_column(self, index: usize, width: i32) {
        // Windows never shows the title of a column that was created without a text.
        let mut text = wide(" ");
        let mut column = LVCOLUMNW {
            mask: LVCF_WIDTH | LVCF_TEXT,
            cx: width,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_INSERTCOLUMNW, index, &mut column);
    }

    pub fn set_column_title(self, index: usize, title: &str) {
        let mut text = wide(title);
        let mut column = LVCOLUMNW {
            mask: LVCF_TEXT,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_SETCOLUMNW, index, &mut column);
    }

    pub fn column_title(self, index: usize) -> String {
        let mut text = [0; 128];
        let mut column = LVCOLUMNW {
            mask: LVCF_TEXT,
            pszText: text.as_mut_ptr(),
            cchTextMax: text.len() as i32,
            ..Default::default()
        };
        self.send_struct(LVM_GETCOLUMNW, index, &mut column);
        from_wide(&text)
    }

    /// The row with the titles of the columns.
    pub fn header(self) -> Window {
        Window(self.send_number(LVM_GETHEADER, 0, 0) as HWND)
    }

    pub fn column_count(self) -> usize {
        usize::try_from(self.header().send_number(HDM_GETITEMCOUNT, 0, 0)).unwrap_or(0)
    }

    pub fn column_width(self, index: usize) -> i32 {
        self.send_number(LVM_GETCOLUMNWIDTH, index, 0) as i32
    }

    pub fn set_column_width(self, index: usize, width: i32) {
        if self.column_width(index) != width {
            self.send_number(LVM_SETCOLUMNWIDTH, index, width as LPARAM);
        }
    }

    pub fn len(self) -> usize {
        self.send_number(LVM_GETITEMCOUNT, 0, 0) as usize
    }

    pub fn is_empty(self) -> bool {
        self.len() == 0
    }

    pub fn insert_row(self, row: usize) {
        let mut text = [0];
        let mut item = LVITEMW {
            mask: LVIF_TEXT,
            iItem: row as i32,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_INSERTITEMW, 0, &mut item);
    }

    pub fn delete_row(self, row: usize) {
        self.send_number(LVM_DELETEITEM, row, 0);
    }

    /// Adds or deletes rows at the end.
    pub fn resize(self, rows: usize) {
        for row in (rows..self.len()).rev() {
            self.delete_row(row);
        }
        for row in self.len()..rows {
            self.insert_row(row);
        }
    }

    pub fn cell(self, row: usize, column: usize) -> String {
        let mut text = [0; 512];
        let mut item = LVITEMW {
            iSubItem: column as i32,
            pszText: text.as_mut_ptr(),
            cchTextMax: text.len() as i32,
            ..Default::default()
        };
        self.send_struct(LVM_GETITEMTEXTW, row, &mut item);
        from_wide(&text)
    }

    /// The place of a row with all its columns.
    pub fn row_rect(self, row: usize) -> RECT {
        let mut rect = RECT {
            left: LVIR_BOUNDS as i32,
            ..Default::default()
        };
        self.send_struct(LVM_GETITEMRECT, row, &mut rect);
        rect
    }

    pub fn is_selected(self, row: usize) -> bool {
        self.send_number(LVM_GETITEMSTATE, row, LVIS_SELECTED as LPARAM) != 0
    }

    /// Changes a cell without flicker if it is the same.
    pub fn set_cell(self, row: usize, column: usize, text: &str) {
        if self.cell(row, column) == text {
            return;
        }
        let mut text = wide(text);
        let mut item = LVITEMW {
            iSubItem: column as i32,
            pszText: text.as_mut_ptr(),
            ..Default::default()
        };
        self.send_struct(LVM_SETITEMTEXTW, row, &mut item);
    }

    /// Changes the state of a row, or of all rows for `None`.
    fn set_state(self, row: Option<usize>, state: u32, mask: u32) {
        let mut item = LVITEMW {
            state,
            stateMask: mask,
            ..Default::default()
        };
        self.send_struct(LVM_SETITEMSTATE, row.unwrap_or(usize::MAX), &mut item);
    }

    pub fn select_none(self) {
        self.set_state(None, 0, LVIS_SELECTED);
    }

    /// Selects a row like a click does.
    pub fn focus_row(self, row: usize) {
        let state = LVIS_SELECTED | LVIS_FOCUSED;
        self.set_state(Some(row), state, state);
        self.send_number(LVM_SETSELECTIONMARK, 0, row as LPARAM);
    }

    pub fn selected_row(self) -> Option<usize> {
        let row = self.send_number(LVM_GETNEXTITEM, usize::MAX, LVNI_SELECTED as LPARAM);
        usize::try_from(row).ok()
    }

    pub fn scroll_to_top(self) {
        self.send_number(LVM_ENSUREVISIBLE, 0, 0);
    }
}
