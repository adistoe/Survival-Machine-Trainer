// SMTrainer.exe - attaches the inventory editor to the running Survival Machine. Without the game, it shows the window
// itself and waits, also after the game was closed. No files in the game folder are modified.
#include <windows.h>
#include <tlhelp32.h>
#include <cstdio>
#include <string>
#include <cwchar>
#include "loader/loader_api.h"
#include "win/game_window.h"
#include "win/handles.h"

static const wchar_t* const GAME_EXE = L"SurvivalMachine.exe";
static const wchar_t* const LOADER_DLL = L"SMTrainerLoader.dll";
static const wchar_t* const CORE_DLL = L"SMTrainerCore.dll";
static const wchar_t* const WINDOW_CLASS = L"SMTrainerWnd";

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

static HWND TrainerWindow(DWORD process) {
    HWND h = nullptr;
    while ((h = FindWindowExW(nullptr, h, WINDOW_CLASS, nullptr))) {
        DWORD pid = 0;
        GetWindowThreadProcessId(h, &pid);
        if (pid == process)
            break;
    }
    return h;
}

// Shows the trainer window until the game is there. Returns 0 if there is nothing more to do.
static DWORD WaitForGame(bool minimized) {
    const std::wstring path = FindFile(CORE_DLL);
    if (path.empty() || FindFile(LOADER_DLL).empty())
        return 0;
    win::Module core(LoadLibraryW(path.c_str()));
    auto start = core ? (CoreStart_t)(void*)GetProcAddress(core.get(), "CoreStart") : nullptr;
    auto stop = core ? (CoreStop_t)(void*)GetProcAddress(core.get(), "CoreStop") : nullptr;
    static LoaderApi api{};  // RunOnMain stays null: no game
    api.version = SMTRAINER_LOADER_API_VERSION;
    api.winX = 80;
    api.winY = 80;
    const std::wstring dir = path.substr(0, path.rfind(L'\\') + 1);
    if (dir.size() < MAX_PATH)
        wcscpy(api.dir, dir.c_str());
    if (!start || !stop || !start(&api)) {
        Msg(L"The trainer could not be started.\nAn antivirus program may be blocking it.", MB_ICONERROR);
        return 0;
    }

    HWND window = TrainerWindow(GetCurrentProcessId());
    if (minimized)
        ShowWindow(window, SW_SHOWMINNOACTIVE);
    DWORD pid = 0;
    while (IsWindow(window)) {
        pid = FindProcess();
        if (pid && win::GameWindow(pid))
            break;
        pid = 0;
        Sleep(500);
    }
    if (!stop())  // saves the settings, the window in the game reads them
        (void)core.release();
    return pid;
}

// Loads the trainer into the game or reloads it. Returns 0 if that worked.
static int Connect(DWORD pid) {
    // Old version (0.1.0/0.2.0) loaded directly? It cannot be replaced.
    if (HasModule(pid, CORE_DLL)) {
        Msg(L"An old version of the editor is still running in the game.\n\nQuit Survival Machine completely once and start it again. "
            L"From this version on, updates can be loaded without restarting.",
            MB_ICONINFORMATION);
        return 1;
    }
    return HasModule(pid, LOADER_DLL) ? Reload(pid) : Attach(pid);
}

// Waits until the game ends. Returns false if the player closed the trainer before.
static bool WaitForEnd(DWORD pid, HANDLE closed, bool& minimized) {
    win::Handle game(OpenProcess(SYNCHRONIZE, FALSE, pid));
    if (!game)
        return false;
    HANDLE both[] = {closed, game.get()};
    for (;;) {
        DWORD wait = WaitForMultipleObjects(2, both, FALSE, 1000);
        if (wait != WAIT_TIMEOUT)
            return wait == WAIT_OBJECT_0 + 1;
        if (HWND h = TrainerWindow(pid))
            minimized = IsIconic(h);
    }
}

// Another SMTrainer.exe already runs and keeps watching the game.
static int StartAgain(DWORD pid) {
    if (pid && HasModule(pid, LOADER_DLL))
        return Reload(pid);
    if (HWND h = FindWindowW(WINDOW_CLASS, nullptr)) {
        if (IsIconic(h))
            ShowWindow(h, SW_RESTORE);
        SetForegroundWindow(h);
    }
    return 0;
}

int WINAPI wWinMain(HINSTANCE, HINSTANCE, LPWSTR, int) {
    win::Handle single(CreateMutexW(nullptr, FALSE, L"Local\\SMTrainerRunning"));
    const bool first = GetLastError() != ERROR_ALREADY_EXISTS;
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);  // like the game
    DWORD pid = FindProcess();
    if (!first)
        return StartAgain(pid);
    for (bool minimized = false;; pid = FindProcess()) {
        if (!pid || (!win::GameWindow(pid) && !HasModule(pid, LOADER_DLL))) {
            pid = WaitForGame(minimized);
            if (!pid)
                return 0;
        }
        wchar_t name[64];
        swprintf(name, 64, CLOSED_EVENT, pid);
        win::Handle closed(CreateEventW(nullptr, TRUE, FALSE, name));
        if (int error = Connect(pid))
            return error;
        if (!closed || !WaitForEnd(pid, closed.get(), minimized))
            return 0;
    }
}
