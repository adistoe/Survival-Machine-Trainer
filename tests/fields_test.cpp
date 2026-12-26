#include <cstddef>

#include "check.h"
#include "fake_il2cpp.h"
#include "game/tweaks.h"

struct Machine {
    fake::Class base{"Vehicle", nullptr, {}, {{"speed", offsetof(fake::Object, speed)}}};
    fake::Class cls{"Machine", &base, {}, {{"count", offsetof(fake::Object, count)}}};
    fake::Object object{&cls, 10, 3};

    Machine() {
        fake::Install();
        g_tweaks.clear();
    }
};

TEST(fields, change_and_restore) {
    Machine m;
    SetField<float>(&m.object, "speed", 20);
    EQUAL(m.object.speed, 20.0f);
    EQUAL(Original<float>(&m.object, "speed"), 10.0);
    SetField<float>(&m.object, "speed", 30);
    EQUAL(Original<float>(&m.object, "speed"), 10.0);  // not the value of the first change
    SetField<float>(&m.object, "speed", Original<float>(&m.object, "speed"));
    EQUAL(m.object.speed, 10.0f);
    CHECK(g_tweaks.empty());
}

TEST(fields, value_changed_by_the_game) {
    Machine m;
    SetField<int32_t>(&m.object, "count", 5);
    CHECK(!Changed<int32_t>(&m.object, "count"));
    m.object.count = 7;
    CHECK(Changed<int32_t>(&m.object, "count"));
    EQUAL(Original<int32_t>(&m.object, "count"), 7.0);
}

TEST(fields, unknown_field) {
    Machine m;
    SetField<float>(&m.object, "missing", 5);
    EQUAL(Original<float>(&m.object, "missing"), 0.0);
    CHECK(!Changed<float>(&m.object, "missing"));
    CHECK(g_tweaks.empty());
}
