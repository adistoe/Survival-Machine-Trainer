//! Colors, fonts and sizes, like the display of the game.

use windows_sys::Win32::Foundation::COLORREF;
use windows_sys::Win32::Graphics::Gdi::{
    ANTIALIASED_QUALITY, FW_SEMIBOLD, GetDeviceCaps, LOGFONTW, LOGPIXELSY,
};
use windows_sys::Win32::UI::WindowsAndMessaging::{
    NONCLIENTMETRICSW, SPI_GETNONCLIENTMETRICS, SystemParametersInfoW,
};

use crate::win::gdi::{Object, WindowCanvas, rgb};

const FONT: &str = "Trebuchet MS";
const ICONS: &str = "Segoe MDL2 Assets";

pub const BACKGROUND: COLORREF = rgb(18, 38, 43);
pub const SIDEBAR: COLORREF = rgb(13, 29, 33);
pub const CARD: COLORREF = rgb(26, 53, 59);
/// Every second row of a table
pub const ROW: COLORREF = rgb(30, 60, 67);
pub const ROW_HOT: COLORREF = rgb(38, 78, 86);
/// The title row of a card
pub const HEAD: COLORREF = rgb(31, 74, 80);
pub const HEAD_HOT: COLORREF = rgb(39, 91, 98);
pub const HEAD_DOWN: COLORREF = rgb(26, 63, 69);
/// Input fields
pub const FIELD: COLORREF = rgb(13, 28, 32);
pub const NOTICE: COLORREF = rgb(92, 58, 18);
pub const LINE: COLORREF = rgb(44, 82, 89);
pub const BORDER: COLORREF = rgb(66, 113, 122);
pub const BORDER_HOT: COLORREF = rgb(124, 195, 184);
pub const TEXT: COLORREF = rgb(243, 235, 221);
pub const TEXT_OFF: COLORREF = rgb(112, 142, 145);
pub const MUTED: COLORREF = rgb(157, 184, 184);
pub const ACCENT: COLORREF = rgb(243, 154, 43);
pub const ACCENT_DOWN: COLORREF = rgb(214, 127, 30);
pub const ACCENT_HOT: COLORREF = rgb(255, 178, 79);
/// Texts on the accent color or on a badge
pub const DARK_TEXT: COLORREF = rgb(38, 20, 4);
pub const BUTTON: COLORREF = rgb(47, 111, 123);
pub const BUTTON_DOWN: COLORREF = rgb(38, 90, 100);
pub const BUTTON_HOT: COLORREF = rgb(58, 132, 146);
pub const BUTTON_OFF: COLORREF = rgb(33, 64, 71);
/// Numbers and durability
pub const BADGE: COLORREF = rgb(124, 195, 184);

fn set_face(font: &mut LOGFONTW, name: &str) {
    font.lfFaceName = [0; 32];
    for (to, from) in font.lfFaceName.iter_mut().zip(name.encode_utf16()) {
        *to = from;
    }
}

pub struct Theme {
    dpi: i32,
    pub font: Object,
    pub bold: Object,
    /// Sets the height of the rows in the tables, but is not shown: `font` is higher than needed
    pub rows: Object,
    pub section: Object,
    pub title: Object,
    /// Symbols of Windows
    pub icons: Object,
    pub sidebar: Object,
    pub background: Object,
    pub card: Object,
    pub head: Object,
    pub field: Object,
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
        let mut normal = metrics.lfMessageFont;
        let rows = Object::font(&normal);
        let mut icons = normal;
        set_face(&mut icons, ICONS);
        icons.lfHeight = normal.lfHeight * 7 / 6;
        icons.lfQuality = ANTIALIASED_QUALITY;
        set_face(&mut normal, FONT);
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
            rows,
            section,
            title: Object::font(&font),
            icons: Object::font(&icons),
            sidebar: Object::brush(SIDEBAR),
            background: Object::brush(BACKGROUND),
            card: Object::brush(CARD),
            head: Object::brush(HEAD),
            field: Object::brush(FIELD),
            notice: Object::brush(NOTICE),
        }
    }

    /// Scales a size for the display; sizes are in pixels at 100 %.
    pub fn scale(&self, size: i32) -> i32 {
        (size * self.dpi + 48) / 96
    }
}
