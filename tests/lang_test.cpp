#include <set>
#include <string>

#include "check.h"
#include "core/settings.h"
#include "game/zombies.h"
#include "lang/german.h"
#include "lang/lang.h"
#include "temp_settings.h"
#include "ui/language.h"
#include "ui/options.h"
#include "ui/table.h"

static bool IsTranslated(const wchar_t* text) {
    for (const UiString& u : kUiStrings)
        if (std::wstring(u.en) == text)
            return true;
    return false;
}

static void NeedsTranslation(const wchar_t* text) {
    if (!IsTranslated(text))
        test::Fail(__FILE__, __LINE__, test::Show(text) + " is not translated");
}

TEST(lang, table) {
    std::set<std::wstring> seen;
    for (const UiString& u : kUiStrings) {
        const std::wstring en = u.en, de = u.de;
        if (!seen.insert(en).second)
            test::Fail(__FILE__, __LINE__, test::Show(en) + " is there twice");
        if (en.empty() || de.empty()) {
            test::Fail(__FILE__, __LINE__, test::Show(en) + " is empty");
            continue;
        }
        // Parts of sentences are put together, so the spaces around them matter.
        if ((en.front() == L' ') != (de.front() == L' ') || (en.back() == L' ') != (de.back() == L' '))
            test::Fail(__FILE__, __LINE__, test::Show(en) + " has other spaces around it");
    }
}

TEST(lang, everything_translated) {
    for (auto& o : g_options)
        NeedsTranslation(o.label);
    for (auto& z : kZombies)
        NeedsTranslation(z.label);
    for (const Table* t : {&g_tables.inventories, &g_tables.items, &g_tables.catalog})
        for (const wchar_t* title : t->titles)
            NeedsTranslation(title);
}

TEST(lang, selection) {
    g_uiDe = true;
    EQUAL(std::wstring(T(L"Refresh")), L"Aktualisieren");
    EQUAL(std::wstring(T(L"not translated")), L"not translated");
    CHECK(!T(nullptr));
    g_uiDe = false;
    EQUAL(std::wstring(T(L"Refresh")), L"Refresh");
}

TEST(lang, before_a_save_is_loaded) {
    TempSettings settings;
    RestoreUiLanguage();
    CHECK(!g_uiDe);
    g_uiDe = true;  // the game is in German
    RememberGameLanguage();
    g_uiDe = false;
    RestoreUiLanguage();
    CHECK(g_uiDe);
    IniSet(L"Names", 2);  // chosen: English
    RememberGameLanguage();
    RestoreUiLanguage();
    CHECK(!g_uiDe);
    IniSet(L"Names", 1);
    RestoreUiLanguage();
    CHECK(g_uiDe);
    g_uiDe = false;
}
