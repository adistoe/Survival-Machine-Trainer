#include "lang/lang.h"

#include <cwchar>

#include "lang/german.h"

bool g_uiDe = false;

const wchar_t* T(const wchar_t* en) {
    if (!g_uiDe || !en)
        return en;
    for (const UiString& u : kUiStrings)
        if (!wcscmp(u.en, en))
            return u.de;
    return en;
}
