//! The two panels of the window.

use windows_sys::Win32::Foundation::{HWND, LPARAM, LRESULT, WPARAM};
use windows_sys::Win32::Graphics::Gdi::{BeginPaint, EndPaint, HDC, PAINTSTRUCT, SetBkColor};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    DefWindowProcW, GetScrollInfo, SB_BOTTOM, SB_LINEDOWN, SB_LINEUP, SB_PAGEDOWN, SB_PAGEUP,
    SB_THUMBPOSITION, SB_THUMBTRACK, SB_TOP, SB_VERT, SCROLLINFO, SIF_ALL, WHEEL_DELTA, WM_COMMAND,
    WM_CTLCOLORBTN, WM_CTLCOLORSTATIC, WM_DRAWITEM, WM_ERASEBKGND, WM_MOUSEWHEEL, WM_NOTIFY,
    WM_PAINT, WM_PRINTCLIENT, WM_VSCROLL,
};

use super::window::guard;
use super::{Ui, theme};
use crate::win::Window;
use crate::win::gdi::Canvas;

pub unsafe extern "system" fn panel_proc(
    window: HWND,
    id: u32,
    wparam: WPARAM,
    lparam: LPARAM,
) -> LRESULT {
    let panel = Window(window);
    let result = guard(|ui| ui.on_panel_message(panel, id, wparam, lparam));
    // SAFETY: The parameters are those of the message.
    result.unwrap_or_else(|| unsafe { DefWindowProcW(window, id, wparam, lparam) })
}

impl Ui {
    /// Returns `None` for messages that Windows should handle.
    fn on_panel_message(
        &self,
        panel: Window,
        id: u32,
        wparam: WPARAM,
        lparam: LPARAM,
    ) -> Option<LRESULT> {
        match id {
            WM_COMMAND | WM_NOTIFY | WM_DRAWITEM => {
                // SAFETY: Passes the message on as it is.
                Some(unsafe { self.main.send(id, wparam, lparam) })
            }
            WM_CTLCOLORSTATIC | WM_CTLCOLORBTN => {
                Some(self.color_control(Canvas(wparam as HDC), Window(lparam as HWND)))
            }
            WM_ERASEBKGND => Some(1),
            WM_PRINTCLIENT => {
                self.paint_panel(panel, Canvas(wparam as HDC));
                Some(0)
            }
            WM_PAINT => {
                let mut paint = PAINTSTRUCT::default();
                // SAFETY: Begin and end belong together.
                let canvas = Canvas(unsafe { BeginPaint(panel.0, &mut paint) });
                let rect = panel.client_rect();
                canvas.buffered(rect.right, rect.bottom, |canvas| {
                    self.paint_panel(panel, canvas)
                });
                // SAFETY: See above.
                unsafe { EndPaint(panel.0, &paint) };
                Some(0)
            }
            WM_VSCROLL => {
                self.on_scroll(panel, i32::from(wparam as u16));
                Some(0)
            }
            WM_MOUSEWHEEL if panel == self.content => {
                let turned = i32::from((wparam >> 16) as u16 as i16);
                let distance = turned * self.s(60) / WHEEL_DELTA as i32;
                self.scroll_to(self.scroll_position() - distance);
                Some(0)
            }
            _ => None,
        }
    }

    fn color_control(&self, canvas: Canvas, control: Window) -> LRESULT {
        let groups = &self.controls.groups;
        if control == self.controls.notice {
            canvas.set_text_color(theme::TEXT);
            // SAFETY: The canvas belongs to the message.
            unsafe { SetBkColor(canvas.0, theme::NOTICE) };
            return self.theme.notice.as_brush() as LRESULT;
        }
        let is_muted = groups.muted.contains(&control);
        canvas.set_text_color(if is_muted { theme::MUTED } else { theme::TEXT });
        let (color, brush) = if groups.on_background.contains(&control) {
            (theme::BACKGROUND, &self.theme.background)
        } else {
            (theme::CARD, &self.theme.card)
        };
        // SAFETY: The canvas belongs to the message.
        unsafe { SetBkColor(canvas.0, color) };
        brush.as_brush() as LRESULT
    }

    fn on_scroll(&self, panel: Window, action: i32) {
        let mut info = SCROLLINFO {
            cbSize: size_of::<SCROLLINFO>() as u32,
            fMask: SIF_ALL,
            ..Default::default()
        };
        // SAFETY: The size matches the structure.
        unsafe { GetScrollInfo(panel.0, SB_VERT, &mut info) };
        let position = self.scroll_position();
        self.scroll_to(match action {
            SB_LINEUP => position - self.s(40),
            SB_LINEDOWN => position + self.s(40),
            SB_PAGEUP => position - info.nPage as i32,
            SB_PAGEDOWN => position + info.nPage as i32,
            SB_THUMBTRACK | SB_THUMBPOSITION => info.nTrackPos,
            SB_TOP => 0,
            SB_BOTTOM => info.nMax,
            _ => position,
        });
    }
}
