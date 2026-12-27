//! Compares texts.

use std::cmp::Ordering;

use trainer_common::wide::wide;
use windows_sys::Win32::Globalization::{
    CSTR_GREATER_THAN, CSTR_LESS_THAN, CompareStringW, LOCALE_USER_DEFAULT, NORM_IGNORECASE,
    SORT_DIGITSASNUMBERS,
};

/// Compares like the Explorer: without upper and lower case, and numbers by their value.
pub fn compare_texts(a: &str, b: &str) -> Ordering {
    let (a, b) = (wide(a), wide(b));
    let flags = NORM_IGNORECASE | SORT_DIGITSASNUMBERS;
    // SAFETY: Both texts are zero-terminated.
    match unsafe { CompareStringW(LOCALE_USER_DEFAULT, flags, a.as_ptr(), -1, b.as_ptr(), -1) } {
        CSTR_LESS_THAN => Ordering::Less,
        CSTR_GREATER_THAN => Ordering::Greater,
        _ => Ordering::Equal,
    }
}
