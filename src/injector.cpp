// SMTrainer.exe - haengt den Inventar-Editor an das laufende Survival Machine.
// Es werden keine Dateien im Spielordner veraendert.
#define UNICODE
#define _UNICODE
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string>
#include <cwchar>

static const wchar_t* GAME_EXE = L"SurvivalMachine.exe";
static const wchar_t* LOADER_DLL = L"SMTrainerLoader.dll";
static const wchar_t* CORE_DLL = L"SMTrainerCore.dll";

static void Msg(const wchar_t* text, UINT icon) {
    MessageBoxW(nullptr, text, L"Survival Machine Trainer", icon | MB_OK);
}

static DWORD FindProcess() {
    DWORD pid = 0;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (_wcsicmp(pe.szExeFile, GAME_EXE) == 0) { pid = pe.th32ProcessID; break; }
    CloseHandle(snap);
    return pid;
}

static bool HasModule(DWORD pid, const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE) return false;
    MODULEENTRY32W me{sizeof(me)};
    bool found = false;
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
        if (_wcsicmp(me.szModule, name) == 0) { found = true; break; }
    CloseHandle(snap);
    return found;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    DWORD pid = FindProcess();
    if (!pid) { Msg(L"Survival Machine l\u00E4uft nicht.\n\nStarte zuerst das Spiel, lade einen Spielstand und starte dann den Trainer.", MB_ICONINFORMATION); return 1; }

    // Alte Version (0.1.0/0.2.0) direkt geladen? Die laesst sich nicht austauschen.
    if (HasModule(pid, CORE_DLL)) {
        Msg(L"Im Spiel l\u00E4uft noch eine alte Version des Editors.\n\nBeende Survival Machine einmal komplett und starte es neu. "
            L"Ab dieser Version lassen sich Updates dann ohne Neustart laden.", MB_ICONINFORMATION);
        return 1;
    }

    // Lader schon im Spiel? Dann Editor neu laden (neue Version wird automatisch uebernommen).
    if (HasModule(pid, LOADER_DLL)) {
        wchar_t name[64];
        swprintf(name, 64, L"Local\\SMTrainerReload_%lu", pid);
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
        if (ev) { SetEvent(ev); CloseHandle(ev); return 0; }
        Msg(L"Der Editor ist geladen, reagiert aber nicht. Starte das Spiel neu, falls das so bleibt.", MB_ICONWARNING);
        return 1;
    }

    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash) return 1;
    wcscpy(slash + 1, CORE_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        Msg(L"SMTrainerCore.dll fehlt. Sie muss im selben Ordner liegen wie SMTrainer.exe.", MB_ICONERROR);
        return 1;
    }
    wcscpy(slash + 1, LOADER_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        Msg(L"SMTrainerLoader.dll fehlt. Sie muss im selben Ordner liegen wie SMTrainer.exe.", MB_ICONERROR);
        return 1;
    }

    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                              PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!proc) { Msg(L"Kein Zugriff auf das Spiel. L\u00E4uft es als Administrator? Dann den Trainer ebenfalls als Administrator starten.", MB_ICONERROR); return 1; }

    size_t bytes = (wcslen(path) + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool ok = remote && WriteProcessMemory(proc, remote, path, bytes, nullptr);
    HANDLE th = nullptr;
    if (ok) {
        auto loadLib = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
        th = CreateRemoteThread(proc, nullptr, 0, loadLib, remote, 0, nullptr);
    }
    DWORD code = 0;
    if (th) { WaitForSingleObject(th, 15000); GetExitCodeThread(th, &code); CloseHandle(th); }
    if (remote) VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    CloseHandle(proc);

    if (!th || code == 0) {
        Msg(L"Der Trainer konnte nicht geladen werden.\nM\u00F6glicherweise blockiert ein Virenscanner den Vorgang.", MB_ICONERROR);
        return 1;
    }
    return 0;
}
