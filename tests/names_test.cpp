#include "check.h"
#include "game/item_names.h"

struct TempNames {
    TempNames() { g_nameTables = {}; }

    ~TempNames() { g_nameTables = {}; }

    TempNames(const TempNames&) = delete;
    TempNames& operator=(const TempNames&) = delete;

    static void Item(const wchar_t* key, const wchar_t* text) {
        g_nameTables.items[NormKey(key)] = text;
        Other(key, text);
    }

    static void Other(const wchar_t* key, const wchar_t* text) { g_nameTables.all[NormKey(key)] = text; }
};

TEST(names, readable_id) {
    EQUAL(Prettify(L"_Tools_Pickaxe_Tier_3"), L"Tools Pickaxe Tier 3");
    EQUAL(Prettify(L"__Berry__Jam_ "), L"Berry Jam");
    EQUAL(Prettify(L"___"), L"");
}

TEST(names, normalized_key) {
    EQUAL(NormKey(L"_Weapon-Sword Tier_2"), L"weaponswordtier2");
    EQUAL(NormKey(L"_ - "), L"");
}

TEST(names, no_tables) {
    TempNames names;
    EQUAL(LookUpName(L"Berry_Jam"), L"");
}

TEST(names, exact_key) {
    TempNames names;
    TempNames::Item(L"berry jam", L"Beerenmarmelade");
    TempNames::Item(L"berry_jam_large", L"Gro\u00DFe Marmelade");
    TempNames::Item(L"Item_Sword_", L"Schwert");
    EQUAL(LookUpName(L"Berry_Jam"), L"Beerenmarmelade");
    EQUAL(LookUpName(L"_Sword"), L"Schwert");
    EQUAL(LookUpName(L"Unknown"), L"");
}

TEST(names, similar_key) {
    TempNames names;
    TempNames::Item(L"sword_description", L"A sharp blade");
    TempNames::Item(L"sword_desc", L"Sharp");
    TempNames::Item(L"sword_tier_2_label", L"Better sword");
    TempNames::Item(L"sword_label", L"Sword");
    EQUAL(LookUpName(L"Sword"), L"Sword");  // the shortest, but no description
    TempNames::Item(L"axe_label", L"Axe");
    EQUAL(LookUpName(L"Axe"), L"");  // too short to guess
}

TEST(names, item_table_first) {
    TempNames names;
    TempNames::Other(L"apple", L"Apple tree");
    EQUAL(LookUpName(L"Apple"), L"Apple tree");
    TempNames::Item(L"material_apple", L"Apple");
    EQUAL(LookUpName(L"Apple"), L"Apple");
}
