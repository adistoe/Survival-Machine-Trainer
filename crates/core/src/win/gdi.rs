//! Drawing.

use trainer_common::wide::wide;
use windows_sys::Win32::Foundation::{COLORREF, RECT, SIZE};
use windows_sys::Win32::Graphics::Gdi::{
    BitBlt, CreateCompatibleBitmap, CreateCompatibleDC, CreateFontIndirectW, CreatePen,
    CreateSolidBrush, DRAW_TEXT_FORMAT, DeleteDC, DeleteObject, DrawFocusRect, DrawTextW,
    ExcludeClipRect, FillRect, FrameRect, GetDC, GetTextExtentPoint32W, GetWindowDC, HBRUSH, HDC,
    HFONT, HGDIOBJ, LOGFONTW, LineTo, MoveToEx, PS_SOLID, ReleaseDC, SRCCOPY, SelectObject,
    SetBkMode, SetTextColor, SetViewportOrgEx, TRANSPARENT,
};

use super::Window;

pub const fn rgb(red: u8, green: u8, blue: u8) -> COLORREF {
    red as u32 | (green as u32) << 8 | (blue as u32) << 16
}

/// The rectangle without a margin on each side.
pub fn shrink(rect: RECT, x: i32, y: i32) -> RECT {
    RECT {
        left: rect.left + x,
        top: rect.top + y,
        right: rect.right - x,
        bottom: rect.bottom - y,
    }
}

/// A pen, brush, font or bitmap that is deleted on drop.
pub struct Object(HGDIOBJ);

impl Object {
    pub fn pen(color: COLORREF) -> Self {
        // SAFETY: Has no requirements.
        Self(unsafe { CreatePen(PS_SOLID, 1, color) })
    }

    pub fn brush(color: COLORREF) -> Self {
        // SAFETY: Has no requirements.
        Self(unsafe { CreateSolidBrush(color) })
    }

    pub fn font(font: &LOGFONTW) -> Self {
        // SAFETY: The structure is complete.
        Self(unsafe { CreateFontIndirectW(font) })
    }

    pub fn as_brush(&self) -> HBRUSH {
        self.0
    }

    pub fn as_font(&self) -> HFONT {
        self.0
    }
}

impl Drop for Object {
    fn drop(&mut self) {
        // SAFETY: Nothing else deletes the object.
        unsafe { DeleteObject(self.0) };
    }
}

/// Something to draw on.
#[derive(Clone, Copy)]
pub struct Canvas(pub HDC);

/// Brings the previous object back on drop.
pub struct Selected<'a> {
    canvas: Canvas,
    before: HGDIOBJ,
    _object: std::marker::PhantomData<&'a Object>,
}

impl Drop for Selected<'_> {
    fn drop(&mut self) {
        // SAFETY: The object was selected before.
        unsafe { SelectObject(self.canvas.0, self.before) };
    }
}

impl Canvas {
    /// Uses an object until the result is dropped.
    #[must_use]
    pub fn select<'a>(self, object: &'a Object) -> Selected<'a> {
        // SAFETY: The object lives longer than the selection.
        let before = unsafe { SelectObject(self.0, object.0) };
        Selected {
            canvas: self,
            before,
            _object: std::marker::PhantomData,
        }
    }

    /// Uses the font of a control until the result is dropped.
    #[must_use]
    pub fn select_font(self, font: HFONT) -> Selected<'static> {
        // SAFETY: The fonts live as long as the controls.
        let before = unsafe { SelectObject(self.0, font) };
        Selected {
            canvas: self,
            before,
            _object: std::marker::PhantomData,
        }
    }

    pub fn fill(self, rect: RECT, brush: &Object) {
        // SAFETY: The brush is valid.
        unsafe { FillRect(self.0, &rect, brush.as_brush()) };
    }

    pub fn line(self, from: (i32, i32), to: (i32, i32)) {
        // SAFETY: The previous position is not needed.
        unsafe {
            MoveToEx(self.0, from.0, from.1, std::ptr::null_mut());
            LineTo(self.0, to.0, to.1);
        }
    }

    /// The border of a rectangle.
    pub fn frame(self, rect: RECT, brush: &Object) {
        // SAFETY: The brush is valid.
        unsafe { FrameRect(self.0, &rect, brush.as_brush()) };
    }

    /// Nothing is drawn into this rectangle any more.
    pub fn exclude(self, rect: RECT) {
        // SAFETY: Has no requirements.
        unsafe { ExcludeClipRect(self.0, rect.left, rect.top, rect.right, rect.bottom) };
    }

    pub fn focus_rect(self, rect: RECT) {
        // SAFETY: The rectangle is valid.
        unsafe { DrawFocusRect(self.0, &rect) };
    }

    /// Texts do not fill their background.
    pub fn set_transparent(self) {
        // SAFETY: Has no requirements.
        unsafe { SetBkMode(self.0, TRANSPARENT as i32) };
    }

    pub fn set_text_color(self, color: COLORREF) {
        // SAFETY: Has no requirements.
        unsafe { SetTextColor(self.0, color) };
    }

    pub fn text_in(self, mut rect: RECT, text: &str, format: DRAW_TEXT_FORMAT) {
        let text = wide(text);
        // SAFETY: The text is zero-terminated.
        unsafe { DrawTextW(self.0, text.as_ptr(), -1, &mut rect, format) };
    }

    pub fn text_size(self, text: &str) -> SIZE {
        let text = wide(text);
        let mut size = SIZE::default();
        // SAFETY: The length matches the text without its zero.
        unsafe {
            GetTextExtentPoint32W(self.0, text.as_ptr(), text.len() as i32 - 1, &mut size);
        }
        size
    }

    /// Draws into a picture first and shows it at once, so that nothing flickers.
    pub fn buffered(self, rect: RECT, draw: impl FnOnce(Canvas)) {
        // SAFETY: Everything that is created here is released at the end.
        unsafe {
            let (width, height) = (rect.right - rect.left, rect.bottom - rect.top);
            let memory = CreateCompatibleDC(self.0);
            let bitmap = CreateCompatibleBitmap(self.0, width.max(1), height.max(1));
            let before = SelectObject(memory, bitmap);
            SetViewportOrgEx(memory, -rect.left, -rect.top, std::ptr::null_mut());
            draw(Canvas(memory));
            SetViewportOrgEx(memory, 0, 0, std::ptr::null_mut());
            BitBlt(
                self.0, rect.left, rect.top, width, height, memory, 0, 0, SRCCOPY,
            );
            SelectObject(memory, before);
            DeleteObject(bitmap);
            DeleteDC(memory);
        }
    }
}

/// The canvas of a window, or of the screen.
pub struct WindowCanvas {
    window: Window,
    pub canvas: Canvas,
}

impl WindowCanvas {
    pub fn new(window: Window) -> Self {
        // SAFETY: Released on drop.
        let canvas = Canvas(unsafe { GetDC(window.0) });
        Self { window, canvas }
    }

    /// With the border of the window, which starts at its top left corner.
    pub fn with_border(window: Window) -> Self {
        // SAFETY: Released on drop.
        let canvas = Canvas(unsafe { GetWindowDC(window.0) });
        Self { window, canvas }
    }

    pub fn screen() -> Self {
        Self::new(Window(std::ptr::null_mut()))
    }
}

impl Drop for WindowCanvas {
    fn drop(&mut self) {
        // SAFETY: Belongs to the same window.
        unsafe { ReleaseDC(self.window.0, self.canvas.0) };
    }
}
