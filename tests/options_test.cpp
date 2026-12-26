#include <windows.h>

#include <set>
#include <string>

#include "check.h"
#include "game/options.h"
#include "game/potions.h"
#include "game/weather.h"
#include "temp_control.h"
#include "ui/controls.h"
#include "ui/options.h"

struct TempState {
    TempState() {
        g_optionState = {};
        for (int i = 0; i < OPTIONS; i++)
            g_optionState.values.v[i] = kOff[i];
    }

    ~TempState() { g_optionState = {}; }

    TempState(const TempState&) = delete;
    TempState& operator=(const TempState&) = delete;
};

static double Entered(int id, const wchar_t* text) {
    TempControl edit(L"EDIT");
    SetWindowTextW(edit.get(), text);
    Option o = FindOption(id);
    o.h = edit.get();
    return OptionValue(o);
}

static bool ReadsAs(const wchar_t* text, int expected) {
    TempControl edit(L"EDIT");
    SetWindowTextW(edit.get(), text);
    bool ok;
    int v = ReadInt(edit.get(), ok);
    return ok && v == expected;
}

TEST(options, table) {
    std::set<int> ids;
    std::set<std::wstring> keys;
    for (auto& o : g_options) {
        CHECK(ids.insert(o.id).second);
        CHECK(keys.insert(o.key).second);
        CHECK(o.section >= 0 && o.section < SECTIONS);
        if (!o.check)  // the value of the game must be possible
            CHECK(o.min < o.max && kOff[o.id] >= o.min && kOff[o.id] <= o.max);
    }
    EQUAL(ids.size(), (size_t)OPTIONS);
}

TEST(options, entered_numbers) {
    EQUAL(Entered(O_SPEED, L"2.5"), 2.5);
    EQUAL(Entered(O_SPEED, L"2,5"), 2.5);
    EQUAL(Entered(O_SPEED, L"99"), 10.0);
    EQUAL(Entered(O_SPEED, L"-1"), 1.0);
    EQUAL(Entered(O_JUMPS, L"2.9"), 2.0);
    EQUAL(Entered(O_TAKE, L""), 100.0);
    EQUAL(Entered(O_TAKE, L"abc"), 100.0);
    EQUAL(Entered(O_TAKE, L"0"), 0.0);
}

TEST(options, shown_numbers) {
    EQUAL(NumberText(1), L"1");
    EQUAL(NumberText(1.5), L"1.5");
    EQUAL(NumberText(0.126), L"0.13");
    EQUAL(NumberText(1000), L"1000");
}

TEST(options, amounts) {
    CHECK(ReadsAs(L"0", 0));
    CHECK(ReadsAs(L"1000000", 1000000));
    for (const wchar_t* text : {L"", L"-1", L"1000001", L"12x", L"1.5", L"99999999999"}) {
        TempControl edit(L"EDIT");
        SetWindowTextW(edit.get(), text);
        bool ok = true;
        ReadInt(edit.get(), ok);
        if (ok)
            test::Fail(__FILE__, __LINE__, test::Show(text) + " is accepted");
    }
}

TEST(options, host) {
    TempState state;
    g_optionState.values.v[O_TIME] = 1;
    g_optionState.values.v[O_WEATHER] = WEATHER_BLIZZARD;
    Extras x = ActiveExtras();
    CHECK(!x.guest && x.On(O_TIME));
    EQUAL((int)x.v[O_WEATHER], (int)WEATHER_BLIZZARD);
}

TEST(options, guest) {
    TempState state;
    g_optionState.client = true;
    g_optionState.potions = 1 << POTION_GOD;
    for (int id : {O_GOD, O_INVISIBLE, O_SPEED, O_TIME, O_FUEL})
        g_optionState.values.v[id] = 2;
    g_optionState.values.v[O_WEATHER] = WEATHER_BLIZZARD;
    Extras x = ActiveExtras();
    CHECK(x.guest);
    CHECK(x.On(O_GOD) && x.On(O_SPEED));
    CHECK(!x.On(O_INVISIBLE) && !x.On(O_TIME) && !x.On(O_FUEL));
    EQUAL((int)x.v[O_WEATHER], (int)WEATHER_GAME);
    CHECK(g_optionState.values.On(O_TIME));  // the setting is kept
    g_optionState.values.v[O_WEATHER] = WEATHER_RAIN;
    EQUAL((int)ActiveExtras().v[O_WEATHER], (int)WEATHER_RAIN);
}
