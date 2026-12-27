//! Conversions between Rust strings and the zero-terminated UTF-16 of Windows.

use std::ffi::OsStr;
use std::os::windows::ffi::OsStrExt;

/// The text as zero-terminated UTF-16.
pub fn wide(text: impl AsRef<OsStr>) -> Vec<u16> {
    text.as_ref().encode_wide().chain(Some(0)).collect()
}

/// The part of a buffer before the first zero.
pub fn until_zero(buffer: &[u16]) -> &[u16] {
    let len = buffer.iter().position(|&c| c == 0).unwrap_or(buffer.len());
    &buffer[..len]
}

/// The text in a buffer that Windows has filled.
pub fn from_wide(buffer: &[u16]) -> String {
    String::from_utf16_lossy(until_zero(buffer))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn stops_at_the_first_zero() {
        assert_eq!(from_wide(&[0x41, 0x42, 0, 0x43]), "AB");
        assert_eq!(from_wide(&[0x41, 0x42]), "AB");
        assert_eq!(from_wide(&[]), "");
    }

    #[test]
    fn round_trip() {
        assert_eq!(from_wide(&wide("Größe €")), "Größe €");
    }
}
