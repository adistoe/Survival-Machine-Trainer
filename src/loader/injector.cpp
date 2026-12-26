// SMTrainer.exe - attaches the inventory editor to the running Survival Machine.
// No files in the game folder are modified.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string>
#include <cwchar>
#include "win/handles.h"

static const wchar_t* const GAME_EXE = L"SurvivalMachine.exe";
static const wchar_t* const LOADER_DLL = L"SMTrainerLoader.dll";
static const wchar_t* const CORE_DLL = L"SMTrainerCore.dll";

static void Msg(const wchar_t* text, UINT icon) {
    MessageBoxW(nullptr, text, L"Survival Machine Trainer", icon | MB_OK);
}

static DWORD FindProcess() {
    DWORD pid = 0;
    win::Handle snap = win::Valid(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snap)
        return 0;
    PROCESSENTRY32W pe{sizeof(pe)};
    for (BOOL ok = Process32FirstW(snap.get(), &pe); ok; ok = Process32NextW(snap.get(), &pe))
        if (_wcsicmp(pe.szExeFile, GAME_EXE) == 0) {
            pid = pe.th32ProcessID;
            break;
        }
    return pid;
}

static bool HasModule(DWORD pid, const wchar_t* name) {
    win::Handle snap = win::Valid(CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid));
    if (!snap)
        return false;
    MODULEENTRY32W me{sizeof(me)};
    bool found = false;
    for (BOOL ok = Module32FirstW(snap.get(), &me); ok; ok = Module32NextW(snap.get(), &me))
        if (_wcsicmp(me.szModule, name) == 0) {
            found = true;
            break;
        }
    return found;
}

// Asks the loader in the game to load the editor again (a new version is picked up automatically).
static int Reload(DWORD pid) {
    wchar_t name[64];
    swprintf(name, 64, L"Local\\SMTrainerReload_%lu", pid);
    win::Handle ev(OpenEventW(EVENT_MODIFY_STATE, FALSE, name));
    if (!ev) {
        Msg(L"The editor is loaded but not responding. Restart the game if this persists.", MB_ICONWARNING);
        return 1;
    }
    SetEvent(ev.get());
    return 0;
}

// Path of a file next to SMTrainer.exe, empty with a message if it is missing
static std::wstring FindFile(const wchar_t* name) {
    wchar_t self[MAX_PATH];
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    std::wstring path = self;
    path = path.substr(0, path.rfind(L'\\') + 1) + name;
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES)
        return path;
    Msg((std::wstring(name) + L" is missing. It must be in the same folder as SMTrainer.exe.").c_str(), MB_ICONERROR);
    return L"";
}

// Lets a new thread of the process load the DLL.
static bool LoadInto(HANDLE proc, const std::wstring& dll) {
    size_t bytes = (dll.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(proc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote)
        return false;
    win::Handle th;
    if (WriteProcessMemory(proc, remote, dll.c_str(), bytes, nullptr)) {
        auto loadLib = (LPTHREAD_START_ROUTINE)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
        th.reset(CreateRemoteThread(proc, nullptr, 0, loadLib, remote, 0, nullptr));
    }
    DWORD code = 0;
    bool finished = true;
    if (th) {
        finished = WaitForSingleObject(th.get(), 15000) == WAIT_OBJECT_0;
        GetExitCodeThread(th.get(), &code);
    }
    if (finished)  // otherwise the thread may still read the path
        VirtualFreeEx(proc, remote, 0, MEM_RELEASE);
    return code != 0;
}

static int Attach(DWORD pid) {
    if (FindFile(CORE_DLL).empty())
        return 1;
    const std::wstring loader = FindFile(LOADER_DLL);
    if (loader.empty())
        return 1;
    win::Handle proc(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION |
                                     PROCESS_VM_WRITE | PROCESS_VM_READ,
                                 FALSE, pid));
    if (!proc) {
        Msg(L"No access to the game. Is it running as administrator? Then start the trainer as administrator too.",
            MB_ICONERROR);
        return 1;
    }
    const bool loaded = LoadInto(proc.get(), loader);
    if (!loaded)
        Msg(L"The trainer could not be loaded.\nAn antivirus program may be blocking it.", MB_ICONERROR);
    return loaded ? 0 : 1;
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
    return HasModule(pid, LOADER_DLL) ? Reload(pid) : Attach(pid);
}
