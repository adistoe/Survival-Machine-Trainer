//! Colors, fonts and sizes, like Windows 11.

use windows_sys::Win32::Foundation::COLORREF;
use windows_sys::Win32::Graphics::Gdi::{FW_SEMIBOLD, GetDeviceCaps, LOGPIXELSY};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    NONCLIENTMETRICSW, SPI_GETNONCLIENTMETRICS, SystemParametersInfoW,
};

use crate::win::gdi::{Object, WindowCanvas, rgb};

pub const BACKGROUND: COLORREF = rgb(243, 244, 246);
pub const CARD: COLORREF = rgb(255, 255, 255);
pub const NOTICE: COLORREF = rgb(255, 244, 206);
pub const LINE: COLORREF = rgb(223, 226, 231);
pub const BORDER: COLORREF = rgb(200, 205, 212);
pub const BORDER_HOT: COLORREF = rgb(140, 170, 205);
pub const TEXT: COLORREF = rgb(31, 35, 40);
pub const TEXT_OFF: COLORREF = rgb(160, 166, 174);
pub const MUTED: COLORREF = rgb(98, 106, 116);
pub const ACCENT: COLORREF = rgb(0, 103, 192);
pub const ACCENT_DOWN: COLORREF = rgb(0, 78, 148);
pub const ACCENT_HOT: COLORREF = rgb(26, 124, 212);
pub const HOT: COLORREF = rgb(236, 243, 251);
pub const DOWN: COLORREF = rgb(217, 230, 244);
pub const ROW: COLORREF = rgb(248, 249, 251);

pub struct Theme {
    dpi: i32,
    pub font: Object,
    pub bold: Object,
    pub section: Object,
    pub title: Object,
    pub background: Object,
    pub card: Object,
    pub notice: Object,
}

impl Theme {
    pub fn new() -> Self {
        // SAFETY: The canvas of the screen is valid.
        let dpi = unsafe { GetDeviceCaps(WindowCanvas::screen().canvas.0, LOGPIXELSY as i32) };
        let mut metrics = NONCLIENTMETRICSW {
            cbSize: size_of::<NONCLIENTMETRICSW>() as u32,
            ..Default::default()
        };
        // SAFETY: The size matches the structure.
        unsafe {
            SystemParametersInfoW(
                SPI_GETNONCLIENTMETRICS,
                metrics.cbSize,
                (&raw mut metrics).cast(),
                0,
            );
        }
        let normal = metrics.lfMessageFont;
        let mut font = normal;
        font.lfWeight = FW_SEMIBOLD as i32;
        let bold = Object::font(&font);
        font.lfHeight = normal.lfHeight * 9 / 8;
        let section = Object::font(&font);
        font.lfHeight = normal.lfHeight * 3 / 2;
        Self {
            dpi,
            font: Object::font(&normal),
            bold,
            section,
            title: Object::font(&font),
            background: Object::brush(BACKGROUND),
            card: Object::brush(CARD),
            notice: Object::brush(NOTICE),
        }
    }

    /// Scales a size for the display; sizes are in pixels at 100 %.
    pub fn scale(&self, size: i32) -> i32 {
        (size * self.dpi + 48) / 96
    }
}
