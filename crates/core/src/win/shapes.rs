//! Shapes with smooth edges, drawn by GDI+.

use std::ptr::null_mut;

use windows_sys::Win32::Foundation::{COLORREF, RECT};
use windows_sys::Win32::Graphics::GdiPlus::{
    FillModeAlternate, GdipCreateFromHDC, GdipCreateSolidFill, GdipDeleteBrush, GdipDeleteGraphics,
    GdipFillPolygon, GdipSetPixelOffsetMode, GdipSetSmoothingMode, GdiplusShutdown, GdiplusStartup,
    GdiplusStartupInput, Ok as DONE, PixelOffsetModeHalf, PointF, SmoothingModeAntiAlias,
};

use super::gdi::Canvas;
use crate::log;

/// GDI+ is available until this is dropped.
pub struct Shapes(usize);

impl Shapes {
    pub fn start() -> Option<Self> {
        let input = GdiplusStartupInput {
            GdiplusVersion: 1,
            ..Default::default()
        };
        let mut token = 0;
        // SAFETY: The structure is complete, and no output is needed with the background thread.
        let status = unsafe { GdiplusStartup(&mut token, &input, null_mut()) };
        if status != DONE {
            log!("GDI+ not available ({status})");
            return None;
        }
        Some(Self(token))
    }
}

impl Drop for Shapes {
    fn drop(&mut self) {
        // SAFETY: The token comes from `start`, and no objects are left.
        unsafe { GdiplusShutdown(self.0) };
    }
}

/// The color in the order of GDI+, not transparent.
fn argb(color: COLORREF) -> u32 {
    let [red, green, blue, _] = color.to_le_bytes();
    u32::from_be_bytes([255, red, green, blue])
}

impl Canvas {
    pub fn shape(self, points: &[(i32, i32)], color: COLORREF) {
        let points: Vec<PointF> = points
            .iter()
            .map(|&(x, y)| PointF {
                X: x as f32,
                Y: y as f32,
            })
            .collect();
        let (mut graphics, mut brush) = (null_mut(), null_mut());
        // SAFETY: Both objects are deleted at the end. The functions only fail if one is missing.
        unsafe {
            GdipCreateFromHDC(self.0, &mut graphics);
            GdipCreateSolidFill(argb(color), &mut brush);
            GdipSetSmoothingMode(graphics, SmoothingModeAntiAlias);
            GdipSetPixelOffsetMode(graphics, PixelOffsetModeHalf);
            let count = points.len() as i32;
            let mode = FillModeAlternate;
            GdipFillPolygon(graphics, brush.cast(), points.as_ptr(), count, mode);
            GdipDeleteBrush(brush.cast());
            GdipDeleteGraphics(graphics);
        }
    }

    /// A rectangle whose right side leans to the left.
    pub fn slanted_rect(self, rect: RECT, slant: i32, color: COLORREF) {
        let points = [
            (rect.left, rect.top),
            (rect.right, rect.top),
            (rect.right - slant, rect.bottom),
            (rect.left, rect.bottom),
        ];
        self.shape(&points, color);
    }

    /// A rectangle with both sides leaning.
    pub fn leaning_rect(self, rect: RECT, slant: i32, color: COLORREF) {
        let points = [
            (rect.left + slant, rect.top),
            (rect.right, rect.top),
            (rect.right - slant, rect.bottom),
            (rect.left, rect.bottom),
        ];
        self.shape(&points, color);
    }

    pub fn hexagon(self, rect: RECT, color: COLORREF) {
        let middle = i32::midpoint(rect.top, rect.bottom);
        let corner = (rect.right - rect.left) / 4;
        let points = [
            (rect.left + corner, rect.top),
            (rect.right - corner, rect.top),
            (rect.right, middle),
            (rect.right - corner, rect.bottom),
            (rect.left + corner, rect.bottom),
            (rect.left, middle),
        ];
        self.shape(&points, color);
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::win::gdi::rgb;

    #[test]
    fn colors() {
        assert_eq!(argb(rgb(0x12, 0x34, 0x56)), 0xFF12_3456);
    }
}
