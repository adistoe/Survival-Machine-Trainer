// SMTrainer.exe - attaches the inventory editor to the running Survival Machine.
// No files in the game folder are modified.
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
    if (snap == INVALID_HANDLE_VALUE)
        return 0;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe))
        if (_wcsicmp(pe.szExeFile, GAME_EXE) == 0) {
            pid = pe.th32ProcessID;
            break;
        }
    CloseHandle(snap);
    return pid;
}

static bool HasModule(DWORD pid, const wchar_t* name) {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
    if (snap == INVALID_HANDLE_VALUE)
        return false;
    MODULEENTRY32W me{sizeof(me)};
    bool found = false;
    for (BOOL ok = Module32FirstW(snap, &me); ok; ok = Module32NextW(snap, &me))
        if (_wcsicmp(me.szModule, name) == 0) {
            found = true;
            break;
        }
    CloseHandle(snap);
    return found;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    DWORD pid = FindProcess();
    if (!pid) {
        Msg(L"Survival Machine is not running.\n\nStart the game first, load a save and then start the trainer.",
            MB_ICONINFORMATION);
        return 1;
    }

    // Old version (0.1.0/0.2.0) loaded directly? It cannot be replaced.
    if (HasModule(pid, CORE_DLL)) {
        Msg(L"An old version of the editor is still running in the game.\n\nQuit Survival Machine completely once and start it again. "
            L"From this version on, updates can be loaded without restarting.",
            MB_ICONINFORMATION);
        return 1;
    }

    // Loader already in the game? Then reload the editor (a new version is picked up automatically).
    if (HasModule(pid, LOADER_DLL)) {
        wchar_t name[64];
        swprintf(name, 64, L"Local\\SMTrainerReload_%lu", pid);
        HANDLE ev = OpenEventW(EVENT_MODIFY_STATE, FALSE, name);
        if (ev) {
            SetEvent(ev);
            CloseHandle(ev);
            return 0;
        }
        Msg(L"The editor is loaded but not responding. Restart the game if this persists.", MB_ICONWARNING);
        return 1;
    }

    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    wchar_t* slash = wcsrchr(path, L'\\');
    if (!slash)
        return 1;
    wcscpy(slash + 1, CORE_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        Msg(L"SMTrainerCore.dll is missing. It must be in the same folder as SMTrainer.exe.", MB_ICONERROR);
        return 1;
    }
    wcscpy(slash + 1, LOADER_DLL);
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) {
        Msg(L"SMTrainerLoader.dll is missing. It must be in the same folder as SMTrainer.exe.", MB_ICONERROR);
        return 1;
    }

    HANDLE proc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                  PROCESS_VM_WRITE | PROCESS_VM_READ,
                              FALSE, pid);
    if (!proc) {
        Msg(L"No access to the game. Is it running as administrator? Then start the trainer as administrator too.",
            MB_ICONERROR);
        return 1;
    }

    size_t bytes = (wcslen(path) + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    bool ok = remote && WriteProcessMemory(proc, remote, path, bytes, nullptr);
    HANDLE th = nullptr;
    if (ok) {
        auto loadLib = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
        th = CreateRemoteThread(proc, nullptr, 0, loadLib, remote, 0, nullptr);
    }
    DWORD code = 0;
    if (th) {
        WaitForSingleObject(th, 15000);
        GetExitCodeThread(th, &code);
        CloseHandle(th);
    }
    if (remote)
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    CloseHandle(proc);

    if (!th || code == 0) {
        Msg(L"The trainer could not be loaded.\nAn antivirus program may be blocking it.", MB_ICONERROR);
        return 1;
    }
    return 0;
}
