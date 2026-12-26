// Draws the real trainer window with invented inventories and saves it as a picture.
#include <windows.h>
#include <commctrl.h>

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>

#include "core/app.h"
#include "core/settings.h"
#include "game/inventories.h"
#include "game/options.h"
#include "lang/lang.h"
#include "loader/loader_api.h"
#include "ui/connection.h"
#include "ui/controls.h"
#include "ui/inventory_tables.h"
#include "ui/language.h"
#include "ui/options.h"
#include "ui/table.h"
#include "ui/window.h"
#include "win/gdi.h"
#include "win/handles.h"

static constexpr UINT WM_FILL = WM_APP + 77;
static constexpr UINT RENDER_FULL_CONTENT = 2;  // PW_RENDERFULLCONTENT, missing in MinGW-w64

static WNDPROC g_old;

static Il2CppObject* Fake() {
    static uintptr_t next = 0x1000;
    return (Il2CppObject*)next++;
}

static void AddInventory(const wchar_t* inventory, const wchar_t* section, int count) {
    g_data.collections.push_back({Fake(), std::wstring(inventory) + L" " + section, inventory, section, count});
}

static void InventData() {
    const std::pair<const wchar_t*, int> sections[] = {
        {L"Default", 12}, {L"Equippable", 0}, {L"Equippable Slots", 1}, {L"GearCollection", 2},
        {L"Hotbar", 7},   {L"Loadout", 0},    {L"Upgrades", 26}};
    const std::wstring star = L"\u2605 ", own = star + T(L"Your inventory") + L" \u00B7 Player One",
                       chest = star + T(L"Your personal chest") + L" \u00B7 PersonalChest",
                       other = star + T(L"Other player's inventory") + L" \u00B7 Player Two",
                       storage = star + T(L"Storage") + L" \u00B7 Chest";
    for (auto& s : sections)
        AddInventory(own.c_str(), s.first, s.second);
    AddInventory(chest.c_str(), L"PersonalChestCollection", 3);
    for (auto& s : sections)
        AddInventory(other.c_str(), s.first, s.second);
    for (int i = 0; i < 12; i++)
        AddInventory(storage.c_str(), L"Default", i);

    g_data.stacks = {{Fake(), L"Steel Pickaxe", L"_Tools_Pickaxe_Tier_3", 1, 300, 300},
                     {Fake(), L"Sword", L"_Weapon_Sword_Tier_2", 1, 225, 225},
                     {Fake(), L"Steel Axe", L"_Tools_Axe_Tier_3", 1, 276, 300},
                     {Fake(), L"Pistol 1911", L"_Weapon_Revolver_1911", 1, 180, 240},
                     {Fake(), L"Rocket Launcher", L"_Weapon_RocketLauncher", 1, 2, 4},
                     {Fake(), L"Berry Jam", L"Berry_Jam", 24},
                     {Fake(), L"Rocket", L"_Ammo_Rocket", 8}};

    const std::pair<const wchar_t*, const wchar_t*> items[] = {{L"Apple", L"_Material_Apple"},
                                                               {L"Apple Pie", L"Apple_Pie"},
                                                               {L"Apple Shake", L"Apple_Shake"},
                                                               {L"Banner", L"_Basic_Banner"},
                                                               {L"Berry Jam", L"Berry_Jam"},
                                                               {L"Carpet", L"_Basic_Carpet"},
                                                               {L"Drapes", L"_Basic_Drapes"},
                                                               {L"Drink Bar", L"_Basic_DrinkBar"},
                                                               {L"Engine", L"_Building_Engine"},
                                                               {L"Enriched Uranium", L"_Material_EnrichedUranium"},
                                                               {L"Exhaust", L"_Building_Exhaust"},
                                                               {L"Globe", L"_Basic_Globe"},
                                                               {L"Lantern", L"_Basic_Lantern"},
                                                               {L"Rocket", L"_Ammo_Rocket"},
                                                               {L"Rug", L"_Basic_Rug"},
                                                               {L"Sword", L"_Weapon_Sword_Tier_2"}};
    for (auto& i : items)
        g_data.definitions.push_back({Fake(), i.first, i.second});
}

static void Fill() {
    SetLink(Link::READY);
    ApplyUiLanguage(true);
    InventData();
    FillColls();
    SelectRow(g_tables.inventories, 4);
    FillItems();
    SelectRow(g_tables.items, 2);
    FillDefs();
    ShowAmount();
    ShowItemsOf();
    const std::pair<int, double> values[] = {{O_GOD, 1},   {O_HEADSHOT, 1}, {O_JUMP, 1.5}, {O_JUMPS, 2},
                                             {O_GLIDE, 2}, {O_GEAR1, 2},    {O_FUEL, 50}};
    for (auto& v : values)
        for (auto& o : g_options)
            if (o.id == v.first)
                ShowOption(o, v.second);
    ReadOptions();
    SetStatus(L"318" + std::wstring(T(L" inventories/storages and ")) + L"564" +
              T(L" item types found. \u2605 = players and storage."));
}

static LRESULT CALLBACK DemoProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_FILL) {
        Fill();
        return 0;
    }
    if (m == WM_TIMER)  // there is no game to ask
        return 0;
    LRESULT r = CallWindowProcW(g_old, h, m, w, l);
    if (m == WM_GETMINMAXINFO)
        ((MINMAXINFO*)l)->ptMaxTrackSize = {5000, 5000};
    return r;
}

static bool SavePicture(const std::wstring& path) {
    RECT c;
    GetClientRect(g_window.main, &c);
    win::WindowDc s(nullptr);
    win::MemoryDc m(CreateCompatibleDC(s.get()));
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), c.right, -c.bottom, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits;
    win::Bitmap b(CreateDIBSection(s.get(), &bi, DIB_RGB_COLORS, &bits, nullptr, 0));
    win::Selected bitmap(m.get(), b.get());
    PrintWindow(g_window.main, m.get(), PW_CLIENTONLY | RENDER_FULL_CONTENT);
    GdiFlush();
    win::File f(_wfopen(path.c_str(), L"wb"));
    if (!f)
        return false;
    BITMAPFILEHEADER h{0x4D42, (DWORD)(54 + c.right * c.bottom * 4), 0, 0, 54};
    fwrite(&h, 14, 1, f.get());
    fwrite(&bi.bmiHeader, 40, 1, f.get());
    fwrite(bits, 4, (size_t)c.right * c.bottom, f.get());
    wprintf(L"%ls: %ld x %ld\n", path.c_str(), c.right, c.bottom);
    return true;
}

int wmain(int n, wchar_t** a) {
    if (n < 5) {
        puts("Usage: SMTrainerDemo <existing folder> <width> <height> <en|de>");
        return 1;
    }
    const std::wstring folder = a[1];
    SetEnvironmentVariableW(L"APPDATA", folder.c_str());
    DeleteFileW((folder + L"\\Survival Machine Trainer\\SMTrainer.ini").c_str());
    static LoaderApi api{};
    api.version = SMTRAINER_LOADER_API_VERSION;
    api.RunOnMain = [](void (*)(void*), void*, uint32_t) { return false; };
    g_app.loader = &api;
    g_app.instance = GetModuleHandleW(nullptr);
    swprintf(g_app.logPath, MAX_PATH, L"%ls\\SMTrainer.log", folder.c_str());
    FindSettings((folder + L"\\").c_str());
    g_uiDe = std::wstring(a[4]) == L"de";

    win::Handle ready(CreateEventW(nullptr, TRUE, FALSE, nullptr));
    win::Handle thread(CreateThread(nullptr, 0, UiThread, ready.get(), 0, nullptr));
    if (WaitForSingleObject(ready.get(), 10000) != WAIT_OBJECT_0)
        return 2;
    g_old = (WNDPROC)SetWindowLongPtrW(g_window.main, GWLP_WNDPROC, (LONG_PTR)DemoProc);
    RECT r{0, 0, _wtoi(a[2]), _wtoi(a[3])};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    SetWindowPos(g_window.main, nullptr, -20000, -20000, r.right - r.left, r.bottom - r.top,
                 SWP_NOZORDER | SWP_NOACTIVATE);
    SendMessageW(g_window.main, WM_FILL, 0, 0);
    RedrawWindow(g_window.main, nullptr, nullptr,
                 RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN | RDW_UPDATENOW);
    Sleep(1000);  // until the redrawn content is on the screen
    const bool ok = SavePicture(folder + L"\\shot.bmp");
    fflush(stdout);
    TerminateProcess(GetCurrentProcess(), ok ? 0 : 3);
    return 0;
}
