#include "check.h"
#include "core/text.h"

TEST(text, utf8) {
    EQUAL(Narrow(L""), "");
    EQUAL(W(""), L"");
    EQUAL(Narrow(L"Gr\u00FC\u00DFe \u2605"), "Gr\xC3\xBC\xC3\x9F"
                                             "e \xE2\x98\x85");
    CHECK(W(Narrow(L"Gr\u00FC\u00DFe \u2605 \U0001F9DF")) == L"Gr\u00FC\u00DFe \u2605 \U0001F9DF");
}

TEST(text, lower) {
    EQUAL(Lower8("De-CH"), "de-ch");
    EQUAL(Lower(L"Steel AXE 3"), L"steel axe 3");
}
