//! Language of the window. The code uses the English texts and `t` looks up the translation.

mod german;

use std::collections::HashMap;
use std::sync::LazyLock;
use std::sync::atomic::{AtomicBool, Ordering};

/// The window and the main thread of the game use the same language.
static IS_GERMAN: AtomicBool = AtomicBool::new(false);

static GERMAN: LazyLock<HashMap<&str, &str>> =
    LazyLock::new(|| german::TEXTS.iter().copied().collect());

pub fn is_german() -> bool {
    IS_GERMAN.load(Ordering::Relaxed)
}

pub fn set_german(on: bool) {
    IS_GERMAN.store(on, Ordering::Relaxed);
}

/// The text in the selected language.
pub fn t(text: &str) -> &str {
    if !is_german() {
        return text;
    }
    GERMAN.get(text).copied().unwrap_or(text)
}

#[cfg(test)]
pub mod testing {
    use std::sync::{Mutex, MutexGuard, PoisonError};

    use super::*;

    /// Keeps other tests from changing the language, which is English at the start and the end.
    pub struct LanguageLock(#[expect(dead_code, reason = "held")] MutexGuard<'static, ()>);

    impl LanguageLock {
        #[expect(clippy::new_without_default, reason = "only for tests")]
        pub fn new() -> Self {
            static LOCK: Mutex<()> = Mutex::new(());
            let guard = LOCK.lock().unwrap_or_else(PoisonError::into_inner);
            set_german(false);
            Self(guard)
        }
    }

    impl Drop for LanguageLock {
        fn drop(&mut self) {
            set_german(false);
        }
    }

    pub fn is_translated(text: &str) -> bool {
        GERMAN.contains_key(text)
    }
}

#[cfg(test)]
mod tests {
    use super::testing::LanguageLock;
    use super::*;

    #[test]
    fn nothing_is_empty_or_twice() {
        for (text, translation) in german::TEXTS {
            assert!(!text.is_empty() && !translation.is_empty(), "{text}");
        }
        assert_eq!(GERMAN.len(), german::TEXTS.len());
    }

    #[test]
    fn spaces_match() {
        // Parts of sentences are put together, so the spaces around them matter.
        for (text, translation) in german::TEXTS {
            assert_eq!(
                text.starts_with(' '),
                translation.starts_with(' '),
                "{text}"
            );
            assert_eq!(text.ends_with(' '), translation.ends_with(' '), "{text}");
        }
    }

    #[test]
    fn selection() {
        let _lock = LanguageLock::new();
        assert_eq!(t("Refresh"), "Refresh");
        set_german(true);
        assert_eq!(t("Refresh"), "Aktualisieren");
        assert_eq!(t("not translated"), "not translated");
    }
}
