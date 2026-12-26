#include "check.h"
#include "fake_il2cpp.h"
#include "unity/il2cpp.h"

// Overloads like those of the inventory system of the game
struct Classes {
    fake::Class text{"String"}, number{"Int32"}, flag{"Boolean"};
    fake::Class base{"Collection",
                     nullptr,
                     {{"Add", {&text}}, {"Clear", {}}, {"System.Collections.IList.get_Count", {}}},
                     {},
                     "Game.Items"};
    fake::Class cls{
        "Storage", &base, {{"Add", {&number, &flag, &flag}}, {"Add", {&number, &flag}}, {"Clear", {&flag}}}};

    Classes() { fake::Install(); }
};

TEST(unity, class_names) {
    Classes c;
    EQUAL(ClassName(&c.base), "Game.Items.Collection");
    EQUAL(ClassName(&c.cls), "Storage");
    EQUAL(ClassName(nullptr), "?");
}

TEST(unity, methods) {
    Classes c;
    CHECK(FindMethod(&c.cls, "Add", 2) == &c.cls.methods[1]);
    CHECK(FindMethod(&c.cls, "Add", 1) == &c.base.methods[0]);
    CHECK(FindMethod(&c.cls, "Clear", 0) == &c.base.methods[1]);
    CHECK(FindMethod(&c.cls, "Clear", -1) == &c.cls.methods[2]);
    CHECK(FindMethod(&c.cls, "Add", 2, {nullptr, "Boolean"}) == &c.cls.methods[1]);
    CHECK(!FindMethod(&c.cls, "Add", 2, {"String"}));
    CHECK(!FindMethod(&c.cls, "get_Count", 0));
    CHECK(FindMethod(&c.cls, "get_Count", 0, {}, true) == &c.base.methods[2]);
}

TEST(unity, fewest_parameters) {
    Classes c;
    CHECK(FindMethodPrefix(&c.cls, "Add", {"Int32"}) == &c.cls.methods[1]);
    CHECK(FindMethodPrefix(&c.cls, "Add", {"Int32", "Boolean", "Boolean"}) == &c.cls.methods[0]);
    CHECK(FindMethodPrefix(&c.cls, "Add", {"String"}) == &c.base.methods[0]);
    CHECK(!FindMethodPrefix(&c.cls, "Add", {"Boolean"}));
}

TEST(unity, kinds) {
    Classes c;
    fake::Object o{&c.cls};
    CHECK(IsKind(&o, "Storage"));
    CHECK(IsKind(&o, "Collection"));
    CHECK(!IsKind(&o, "String"));
    CHECK(!IsKind(nullptr, "Storage"));
}
