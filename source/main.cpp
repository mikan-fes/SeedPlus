/*
ビルドとテスト
SeedPlus.slnをVisual Studio 2026のC++環境で開き、Release / Win32をビルドします。
またはbuild.batを実行します。build_nopause.batは終了時のキー入力を省略します。
ビルド結果はこのフォルダのSeedPlus.exeです。
build_verify.batでテスト用プロセスによる回帰テストとメニューテストを実行できます。
テストは実際のAsfPc.exeを変更しません。
*/

#pragma comment(linker,"\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <TlHelp32.h>
#include <shellapi.h>
#include <vector>
#include <random>
#include <atomic>
#include <utility>
#include <cstring>
#include <cwchar>
#ifdef SEEDPLUS_TEST
#include <string>
#endif
#include "GameMenuIntegration.h"
#include "RemainingTurns.h"
#include "DungeonEntryHook.h"
#include "ProcessElevation.h"
#include "GachinkoOverlay.h"

GameMenuIntegration g_GameMenu;
RemainingTurns g_RemainingTurns;
Gachinko::OverlayManager g_Overlay;
bool DisableRemainingTurns() {
    bool ok = g_RemainingTurns.Disable();
    g_GameMenu.SetRemainingTurnsEnabled(g_RemainingTurns.Enabled());
    g_Overlay.SetRemainingTurnsEnabled(g_RemainingTurns.Enabled());
    return ok;
}
bool g_MenuErrorReported = false;
bool EnsureGameElevation(DWORD pid, bool retry = false);

HWND g_hMainWnd = NULL;
// Local session state; remote hook data has its own explicit DWORD layout.
struct SeedState {
    int mode; // 1: Unfixed, 2: Disabled, 3: Random per dungeon
    int currentSeed; // Active seed; -1 while waiting for dungeon entry.
};
SeedState* g_SeedState = nullptr;

void ShowErrorMessage(const wchar_t* msg);

void UpdateMenuSelection();
DWORD g_RemoteSharedMem = 0;
HANDLE g_hGameProcess = NULL;
std::atomic<bool> g_DirectHooksRunning{false};
HANDLE g_hForceThread = NULL;

constexpr int kMaxSeed = 65535; // Displayed game values are unsigned 16-bit seeds.
constexpr DWORD kFloorHookAddress = 0x00441E96;
// AsukaTools.exe seed display path: 0x6CE46D -> 0x6CE49E -> 0x6861B9.
constexpr DWORD kAsukaToolsRootAddress = 0x00B3D4C4;
constexpr DWORD kAsukaToolsDataOffset = 0x28054;
constexpr DWORD kAsukaToolsSeedOffset = 0x15F6;
struct DisplaySeedSnapshot {
    DWORD root = 0;
    DWORD address = 0;
    WORD original = 0;
    WORD lastWritten = 0;
    bool written = false;
};
DisplaySeedSnapshot g_DisplaySeedSnapshot;
BYTE g_OriginalFloorCode[7] = {};
bool g_HaveOriginalCode = false;
BYTE g_OriginalDungeonWriteCode[8] = {};
bool g_HaveOriginalDungeonWriteCode = false;
std::vector<int> g_SeedPool;
std::mt19937 g_RandomEngine(std::random_device{}());

bool IsProcessActive(HANDLE process) {
    DWORD exitCode = 0;
    return process && GetExitCodeProcess(process, &exitCode) && exitCode == STILL_ACTIVE;
}

void StopForceThread() {
    g_DirectHooksRunning = false;
    if (g_hForceThread) {
        WaitForSingleObject(g_hForceThread, INFINITE);
        CloseHandle(g_hForceThread);
        g_hForceThread = NULL;
    }
}

bool ReadRemote(DWORD address, void* data, SIZE_T size) {
    SIZE_T count = 0;
    return ReadProcessMemory(g_hGameProcess, (LPCVOID)address, data, size, &count) && count == size;
}

bool WriteRemote(DWORD address, const void* data, SIZE_T size) {
    SIZE_T count = 0;
    return WriteProcessMemory(g_hGameProcess, (LPVOID)address, data, size, &count) && count == size;
}

bool ResolveDisplayedSeed(DWORD& root, DWORD& address) {
    root = 0;
    address = 0;
    if (!ReadRemote(kAsukaToolsRootAddress, &root, sizeof(root)) || !root ||
        root > MAXDWORD - kAsukaToolsDataOffset - kAsukaToolsSeedOffset - sizeof(WORD)) return false;
    DWORD base = root + kAsukaToolsDataOffset;
    // Same identity checks as AsukaTools 0x6812A0; never use the obsolete 0x59D564 chain.
    BYTE type = 0, valid = 0;
    if (!ReadRemote(base, &type, 1) || !ReadRemote(base + 0x154, &valid, 1) || type != 2 || valid != 1) return false;
    address = base + kAsukaToolsSeedOffset;
    return true;
}

bool SyncDisplayedSeed(int seed) {
    if (seed < 0 || seed > kMaxSeed) return false;
    DWORD root, address;
    if (!ResolveDisplayedSeed(root, address)) return false; // No valid dungeon data yet.
    WORD current = 0;
    if (!ReadRemote(address, &current, sizeof(current))) return false;
    if (current == (WORD)seed) return true;
    DisplaySeedSnapshot snapshot = g_DisplaySeedSnapshot;
    if (!snapshot.written || snapshot.root != root || snapshot.address != address || current != snapshot.lastWritten) {
        // Preserve the latest game-produced value when entry/floor transitions replace it.
        snapshot.root = root;
        snapshot.address = address;
        snapshot.original = current;
    }
    DWORD confirmedRoot = 0;
    if (!ReadRemote(kAsukaToolsRootAddress, &confirmedRoot, sizeof(confirmedRoot)) || confirmedRoot != root) return false;
    WORD value = (WORD)seed;
    if (!WriteRemote(address, &value, sizeof(value))) return false;
    snapshot.lastWritten = value;
    snapshot.written = true;
    g_DisplaySeedSnapshot = snapshot;
    return true;
}

bool RestoreDisplayedSeed() {
    if (!g_DisplaySeedSnapshot.written) return true;
    DWORD root, address;
    if (!ResolveDisplayedSeed(root, address) || root != g_DisplaySeedSnapshot.root ||
        address != g_DisplaySeedSnapshot.address) return true; // Old object is no longer current.
    WORD current = 0;
    if (!ReadRemote(address, &current, sizeof(current))) return false;
    // Do not replace a newer game-generated value with an old snapshot.
    return current != g_DisplaySeedSnapshot.lastWritten ||
        WriteRemote(address, &g_DisplaySeedSnapshot.original, sizeof(WORD));
}

bool WriteCode(DWORD address, const void* data, SIZE_T size) {
    DWORD oldProtect = 0, unused = 0;
    if (!VirtualProtectEx(g_hGameProcess, (LPVOID)address, size, PAGE_EXECUTE_READWRITE, &oldProtect)) return false;
    bool written = WriteRemote(address, data, size);
    bool flushed = FlushInstructionCache(g_hGameProcess, (LPCVOID)address, size) != FALSE;
    bool protectedAgain = VirtualProtectEx(g_hGameProcess, (LPVOID)address, size, oldProtect, &unused) != FALSE;
    return written && flushed && protectedAgain;
}

// Never replace instructions, or free a trampoline, while a game thread is in it.
// The trampoline below makes no calls, so there are no return addresses into it.
struct PausedGameThreads {
    std::vector<HANDLE> handles;
    ~PausedGameThreads() {
        for (HANDLE thread : handles) { ResumeThread(thread); CloseHandle(thread); }
    }
    bool Pause(DWORD pid) {
        HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snapshot == INVALID_HANDLE_VALUE) return false;
        THREADENTRY32 entry = {sizeof(entry)};
        BOOL more = Thread32First(snapshot, &entry);
        bool ok = more != FALSE;
        while (more && ok) {
            if (entry.th32OwnerProcessID == pid) {
                HANDLE thread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, entry.th32ThreadID);
                if (!thread) { ok = false; break; }
                if (SuspendThread(thread) == DWORD(-1)) { CloseHandle(thread); ok = false; break; }
                handles.push_back(thread);
                CONTEXT context = {};
                context.ContextFlags = CONTEXT_CONTROL;
                if (!GetThreadContext(thread, &context)) { ok = false; break; }
                DWORD ip = context.Eip;
                if ((ip > kFloorHookAddress && ip < kFloorHookAddress + 7) ||
                    (g_HaveOriginalDungeonWriteCode && ip > kDungeonWriteHookAddress && ip < kDungeonWriteHookAddress + 8) ||
                    (g_RemoteSharedMem && ip >= g_RemoteSharedMem && ip < g_RemoteSharedMem + kRemoteAllocationSize)) {
                    ok = false;
                }
            }
            more = Thread32Next(snapshot, &entry);
        }
        CloseHandle(snapshot);
        return ok && !handles.empty();
    }
};

bool RestoreDirectHooks() {
    StopForceThread();
    if (IsProcessActive(g_hGameProcess)) {
        bool restored = false;
        for (int attempt = 0; attempt < 100 && !restored; ++attempt) {
            {
                PausedGameThreads paused;
                if (paused.Pause(GetProcessId(g_hGameProcess))) {
                    bool floorOk = !g_HaveOriginalCode || WriteCode(kFloorHookAddress, g_OriginalFloorCode, sizeof(g_OriginalFloorCode));
                    bool entryOk = !g_HaveOriginalDungeonWriteCode || WriteCode(kDungeonWriteHookAddress,
                        g_OriginalDungeonWriteCode, sizeof(g_OriginalDungeonWriteCode));
                    bool displayOk = RestoreDisplayedSeed();
                    if (floorOk && entryOk && displayOk) {
                        restored = !g_RemoteSharedMem || VirtualFreeEx(g_hGameProcess, (LPVOID)g_RemoteSharedMem, 0, MEM_RELEASE);
                    }
                }
            }
            if (!restored) Sleep(1);
        }
        if (!restored) return false; // Keep snapshots and handle for a retry.
    }
    if (g_hGameProcess) CloseHandle(g_hGameProcess);
    g_hGameProcess = NULL;
    g_RemoteSharedMem = 0;
    g_HaveOriginalCode = false;
    g_HaveOriginalDungeonWriteCode = false;
    g_DisplaySeedSnapshot = {};
    if (g_SeedState) {
        g_SeedState->mode = 2;
        g_SeedState->currentSeed = -1;
    }
    return true;
}

int PickRandomSeedFromPool() {
    if (g_SeedPool.empty()) return -1;
    std::uniform_int_distribution<size_t> pick(0, g_SeedPool.size() - 1);
    return g_SeedPool[pick(g_RandomEngine)];
}

DWORD WINAPI DirectForceThread(LPVOID) {
    DWORD lastFloorCount = 0;
    while (g_DirectHooksRunning && IsProcessActive(g_hGameProcess)) {
        DWORD floorCount = 0;
        int activeSeed = -1;
        if (!ReadRemote(g_RemoteSharedMem + 16, &floorCount, sizeof(floorCount)) ||
            !ReadRemote(g_RemoteSharedMem + 4, &activeSeed, sizeof(activeSeed))) { Sleep(1); continue; }
        if (floorCount != lastFloorCount) {
            lastFloorCount = floorCount;
            if (g_SeedState->mode == 1) {
                int nextSeed = PickRandomSeedFromPool();
                // The next seed is only pending. Display the seed consumed by the hook.
                if (nextSeed >= 0) WriteRemote(g_RemoteSharedMem, &nextSeed, sizeof(nextSeed));
            }
        }
        g_SeedState->currentSeed = activeSeed;
        SyncDisplayedSeed(activeSeed);
        Sleep(1);
    }
    return 0;
}

bool SetupDirectHooks(DWORD pid) {
    StopForceThread();
    if (g_hGameProcess && (!IsProcessActive(g_hGameProcess) || GetProcessId(g_hGameProcess) != pid)) {
        if (!RestoreDirectHooks()) return false;
    }
    if (!g_hGameProcess) g_hGameProcess = OpenProcess(PROCESS_ALL_ACCESS, FALSE, pid);
    if (!g_hGameProcess) return false;

    bool installed = false;
    for (int attempt = 0; attempt < 100 && !installed; ++attempt) {
        {
            PausedGameThreads paused;
            if (paused.Pause(pid)) {
                if (!g_HaveOriginalCode) {
                    const BYTE expected[7] = {0x75, 0x05, 0xB8, 0xD2, 0x04, 0x00, 0x00};
                    if (!ReadRemote(kFloorHookAddress, g_OriginalFloorCode, sizeof(g_OriginalFloorCode)) ||
                        memcmp(g_OriginalFloorCode, expected, sizeof(expected)) != 0) return false;
                    g_HaveOriginalCode = true;
                }
                if (!g_RemoteSharedMem) {
                    g_RemoteSharedMem = (DWORD)VirtualAllocEx(g_hGameProcess, NULL, kRemoteAllocationSize, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
                    if (!g_RemoteSharedMem) return false;
                }
                if (g_SeedState->mode == kDungeonFixedMode) {
                    if (g_SeedPool.empty()) return false;
                    if (!g_HaveOriginalDungeonWriteCode) {
                        if (!ReadRemote(kDungeonWriteHookAddress, g_OriginalDungeonWriteCode, sizeof(g_OriginalDungeonWriteCode)) ||
                            memcmp(g_OriginalDungeonWriteCode, kExpectedDungeonWrite, sizeof(kExpectedDungeonWrite)) != 0) return false;
                        g_HaveOriginalDungeonWriteCode = true;
                    }
                    // Activating or reselecting fixed mode during a run does not draw a new seed.
                    // Outside a dungeon, leave the game's seed alone until entry.
                    DWORD root=0, address=0;
                    WORD floor=0, current=0;
                    if (ResolveDisplayedSeed(root,address) &&
                        ReadRemote(root+kAsukaToolsDataOffset+kDungeonFloorOffset,&floor,sizeof(floor)) &&
                        floor>0 && floor<=32767 && ReadRemote(address,&current,sizeof(current))) {
                        if (g_SeedState->currentSeed<0) g_SeedState->currentSeed=current;
                    } else {
                        g_SeedState->currentSeed=-1;
                    }
                }
                DWORD trampoline = g_RemoteSharedMem + 0x40;
                std::vector<BYTE> code;
                auto byte = [&](BYTE b) { code.push_back(b); };
                auto dword = [&](DWORD v) { for (int i = 0; i < 4; ++i) byte((BYTE)(v >> (8 * i))); };
                // Pass the requested seed unchanged, including zero, in EAX and arg1.
                byte(0x9C); byte(0x51);                         // pushfd; push ecx
                byte(0x8B); byte(0x0D); dword(g_RemoteSharedMem); // mov ecx,[seed]
                // -1 means waiting for dungeon entry. Execute the original zero fallback.
                byte(0x83); byte(0xF9); byte(0xFF);             // cmp ecx,-1
                byte(0x75); byte(0x0E);                       // jne apply (14 bytes ahead)
                byte(0x59); byte(0x9D);                       // pop ecx; popfd
                byte(0x75); byte(0x05);                       // original jne over mov
                byte(0xB8); dword(1234);
                byte(0xE9); dword(kFloorHookAddress + 7 - (trampoline + (DWORD)code.size() + 4));
                byte(0x89); byte(0x0D); dword(g_RemoteSharedMem + 4); // publish actual seed before counter
                byte(0xFF); byte(0x05); dword(g_RemoteSharedMem + 16); // inc floorCount
                byte(0x89); byte(0xC8);                         // mov eax,ecx
                byte(0x89); byte(0x44); byte(0x24); byte(0x0C); // mov [esp+12],eax
                byte(0x59); byte(0x9D);                         // pop ecx; popfd
                byte(0x85); byte(0xC0);                         // test eax,eax (for the new arg1)
                byte(0xE9); dword(kFloorHookAddress + 7 - (trampoline + (DWORD)code.size() + 4));
                DWORD rngState = g_SeedState->mode == kDungeonFixedMode ? g_RandomEngine() : 1;
                if (!rngState) rngState=1;
                DWORD shared[7] = {(DWORD)g_SeedState->currentSeed, (DWORD)g_SeedState->currentSeed, 0, 0, 0, rngState, 0};
                BYTE patch[7] = {0xE9, 0, 0, 0, 0, 0x90, 0x90};
                DWORD displacement = trampoline - (kFloorHookAddress + 5);
                memcpy(patch + 1, &displacement, sizeof(displacement));
                installed = WriteRemote(g_RemoteSharedMem, shared, sizeof(shared)) &&
                    WriteCode(trampoline, code.data(), code.size()) &&
                    WriteCode(kFloorHookAddress, patch, sizeof(patch));
                if (installed && g_SeedState->mode == kDungeonFixedMode) {
                    auto entryCode=BuildDungeonEntryCode(g_RemoteSharedMem,kAsukaToolsRootAddress,
                        kAsukaToolsDataOffset,(DWORD)g_SeedPool.size());
                    BYTE entryPatch[8]={0xE9,0,0,0,0,0x90,0x90,0x90};
                    DWORD entryDisplacement=g_RemoteSharedMem+kEntryTrampolineOffset-(kDungeonWriteHookAddress+5);
                    memcpy(entryPatch+1,&entryDisplacement,sizeof(entryDisplacement));
                    installed=WriteRemote(g_RemoteSharedMem+kCandidatePoolOffset,g_SeedPool.data(),g_SeedPool.size()*sizeof(int)) &&
                        WriteCode(g_RemoteSharedMem+kEntryTrampolineOffset,entryCode.data(),entryCode.size()) &&
                        WriteCode(kDungeonWriteHookAddress,entryPatch,sizeof(entryPatch));
                }
            }
        }
        if (!installed) Sleep(1);
    }
    if (!installed) return false;
    g_DirectHooksRunning = true;
    g_hForceThread = CreateThread(NULL, 0, DirectForceThread, NULL, 0, NULL);
    if (!g_hForceThread) { g_DirectHooksRunning = false; return false; }
    return true;
}

bool g_IsSeedActive = false;
bool g_HandlingMenu = false;
DWORD FindProcessId(const WCHAR* processName) {
    PROCESSENTRY32W processInfo;
    processInfo.dwSize = sizeof(processInfo);
    HANDLE processesSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, NULL);
    if (processesSnapshot == INVALID_HANDLE_VALUE) return 0;
    Process32FirstW(processesSnapshot, &processInfo);
    if (!_wcsicmp(processName, processInfo.szExeFile)) {
        CloseHandle(processesSnapshot);
        return processInfo.th32ProcessID;
    }
    while (Process32NextW(processesSnapshot, &processInfo)) {
        if (!_wcsicmp(processName, processInfo.szExeFile)) {
            CloseHandle(processesSnapshot);
            return processInfo.th32ProcessID;
        }
    }
    CloseHandle(processesSnapshot);
    return 0;
}

#ifdef SEEDPLUS_TEST
std::wstring g_TestError;
void (*g_TestStatusCallback)() = nullptr;
#endif
void ShowErrorMessage(const wchar_t* msg) {
#ifdef SEEDPLUS_TEST
    g_TestError = msg;
    if (g_TestStatusCallback) g_TestStatusCallback();
#else
    MessageBoxW(g_hMainWnd, msg, L"SeedPlus", MB_OK | MB_ICONERROR);
#endif
}

void UpdateMenuSelection() {
    g_GameMenu.SetSelectedMode(g_IsSeedActive && g_SeedState ? g_SeedState->mode : 2);
}

void EnsureSeedState() {
    static SeedState data = {};
    if (!g_SeedState) {
        g_SeedState = &data;
        data.mode = 2;
        data.currentSeed = -1;
    }
}

void BuildSeedPool(std::vector<int>& pool) {
    pool.clear();
    pool.reserve(32768);
    // 抽選対象は常に 0 ～ 32767 (0x7FFF) の全値。
    for (int seed = 0; seed <= 32767; ++seed) pool.push_back(seed);
}

bool StartSeedMode(int mode, bool keepCurrent = false) {
    if (mode != 1 && mode != kDungeonFixedMode) return false;
    DWORD pid = g_GameMenu.ProcessId() ? g_GameMenu.ProcessId() : FindProcessId(L"AsfPc.exe");
    if (!pid) { ShowErrorMessage(L"AsfPc.exe が起動していません。"); return false; }
    if (!EnsureGameElevation(pid, true)) return false;
    std::vector<int> pool;
    BuildSeedPool(pool);
    StopForceThread();
    int retainedSeed = -1;
    if (keepCurrent && g_IsSeedActive && g_SeedState &&
        IsProcessActive(g_hGameProcess)) {
        int current = g_SeedState->currentSeed;
        if (current >= 0) retainedSeed = current;
    }
    // Replace only the RNG session; remaining-turns control is independent.
    if (!RestoreDirectHooks()) {
        ShowErrorMessage(L"元の状態への復元に失敗しました。「ツールの終了」を再実行してください。");
        return false;
    }
    EnsureSeedState();
    g_SeedPool = std::move(pool);
    int seed = retainedSeed >= 0 ? retainedSeed : mode == kDungeonFixedMode ? -1 : PickRandomSeedFromPool();
    g_SeedState->mode = mode;
    g_SeedState->currentSeed = seed;
    if (!SetupDirectHooks(pid)) {
        bool restored = RestoreDirectHooks();
        g_IsSeedActive = !restored;
        ShowErrorMessage(restored ? L"フックに失敗しました。変更は解除しました。" :
            L"フックと復元に失敗しました。「ツールの終了」を再実行してください。");
        UpdateMenuSelection();
        return false;
    }
    g_IsSeedActive = true;
    UpdateMenuSelection();
    return true;
}

// Return false while a relaunch is needed, cancelled, failed, or in progress.
bool EnsureGameElevation(DWORD pid, bool retry) {
    static DWORD attemptedPid = 0;
    static bool busy = false;
    if (busy) return false; // ShellExecuteEx may pump messages during UAC.
    if (!pid) { attemptedPid = 0; return true; }
    bool ownElevated = false, gameElevated = false;
    bool ownKnown = ReadProcessElevation(GetCurrentProcessId(), ownElevated);
    bool gameKnown = ReadProcessElevation(pid, gameElevated);
    if (!NeedsElevation(ownKnown, ownElevated, gameKnown, gameElevated)) return true;
    if (attemptedPid == pid && !retry) return false;
    attemptedPid = pid;
    busy = true;
    if (!RestoreDirectHooks()) {
        ShowErrorMessage(L"復元に失敗したため管理者権限で再起動できません。「ツールの終了」を再実行してください。");
        busy = false;
        return false;
    }
    g_Overlay.Shutdown();
    g_GameMenu.Shutdown();
    DWORD error = RelaunchElevated(g_hMainWnd, pid);
    if (error == ERROR_SUCCESS) {
        DestroyWindow(g_hMainWnd); // A successful launch replaces this instance.
    } else if (error == ERROR_CANCELLED) {
        ShowErrorMessage(L"管理者権限での起動をキャンセルしました。SeedPlusを再起動して再試行してください。");
    } else {
        wchar_t message[180];
        swprintf_s(message, L"管理者権限で起動できません（エラー %lu）。SeedPlusを再起動して再試行してください。", error);
        ShowErrorMessage(message);
    }
    busy = false;
    return false;
}

BOOL CALLBACK CloseToolDialog(HWND window, LPARAM owner) {
    wchar_t name[32]{};
    GetClassNameW(window, name, ARRAYSIZE(name));
    if (GetWindow(window, GW_OWNER) == reinterpret_cast<HWND>(owner) &&
        wcscmp(name, L"#32770") == 0) EndDialog(window, IDCANCEL);
    return TRUE;
}

void ExitWithGame(HWND window) {
    // A message box or settings dialog runs a nested message loop. End it too, so the EXE can exit.
    g_Overlay.CloseDialogsForExit();
    EnumThreadWindows(GetCurrentThreadId(), CloseToolDialog, reinterpret_cast<LPARAM>(window));
    DestroyWindow(window);
}

bool RequireRunningGame(HWND window, DWORD pid) {
    if (GetPropW(window, L"SeedPlus.StartupExit")) return false;
    if (pid) return true;
    // MessageBox pumps WM_TIMER while open. Stop polling before showing it,
    // and reject already-queued/reentrant notifications until destruction.
    SetPropW(window, L"SeedPlus.StartupExit", reinterpret_cast<HANDLE>(1));
    KillTimer(window, GameMenu::kMonitorTimer);
    KillTimer(window, GameMenu::kOverlayRefreshTimer);
    ShowErrorMessage(L"女剣士アスカ見参！が起動していません。\n先に女剣士アスカ見参！を起動してから、SeedPlusを起動してください。");
    DestroyWindow(window);
    return false;
}

LRESULT CALLBACK WndProc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case GameMenu::kProcessExitedMessage:
        if (wp == g_GameMenu.ProcessId() && g_GameMenu.HasExited()) ExitWithGame(window);
        return 0;
    case GameMenu::kUnfixedMessage:
    case GameMenu::kFixedMessage:
    case GameMenu::kRemainingTurnsMessage:
    case GameMenu::kOverlaySettingsMessage:
    case GameMenu::kExitToolMessage: {
        if (g_HandlingMenu || reinterpret_cast<HWND>(wp) != g_GameMenu.GameWindow() ||
            !g_GameMenu.MenuPresent()) return 0;
        g_HandlingMenu = true;
        if (message == GameMenu::kExitToolMessage) {
            if (DisableRemainingTurns() && RestoreDirectHooks()) DestroyWindow(window);
            else ShowErrorMessage(L"復元に失敗しました。「ツールの終了」を再実行してください。");
        } else if (message == GameMenu::kRemainingTurnsMessage) {
            bool ok = g_RemainingTurns.Enabled() ? DisableRemainingTurns() : g_RemainingTurns.Enable(g_GameMenu.ProcessId());
            if (!ok) ShowErrorMessage(L"残りターン固定の切り替えに失敗しました。対応するゲーム状態か、他のツールで変更されていないか確認してください。");
        } else if (message == GameMenu::kOverlaySettingsMessage) {
            g_Overlay.OpenSettingsDialog();
        } else {
            const int mode = message == GameMenu::kUnfixedMessage ? 1 : kDungeonFixedMode;
            StartSeedMode(mode, mode == kDungeonFixedMode);
            UpdateMenuSelection();
        }
        g_GameMenu.SetRemainingTurnsEnabled(g_RemainingTurns.Enabled());
        g_Overlay.SetRemainingTurnsEnabled(g_RemainingTurns.Enabled());
        g_HandlingMenu = false;
        return 0;
    }
    case WM_TIMER:
        if (wp == GameMenu::kMonitorTimer) {
            if (GetPropW(window, L"SeedPlus.StartupExit")) return 0;
            // Exit checks must also run inside menu handlers and modal dialogs.
            if (g_GameMenu.HasExited()) { ExitWithGame(window); return 0; }
            if (g_HandlingMenu) return 0;
            DWORD pid = g_GameMenu.ProcessId() ? g_GameMenu.ProcessId() : FindProcessId(L"AsfPc.exe");
            if (!RequireRunningGame(window, pid)) return 0;
            if (!EnsureGameElevation(pid)) {
                // No controls exist to retry when elevation is declined.
                if (IsWindow(window)) DestroyWindow(window);
                return 0;
            }
            auto result = g_GameMenu.Poll(g_GameMenu.ProcessId() ? 0 : pid);
            if (result == GameMenuIntegration::PollResult::Exited) ExitWithGame(window);
            else if (result == GameMenuIntegration::PollResult::Connected) {
                g_MenuErrorReported = false;
                g_Overlay.AttachGame(g_GameMenu.ProcessId(), g_GameMenu.GameWindow());
                g_Overlay.SetRemainingTurnsEnabled(g_RemainingTurns.Enabled());
            } else if (result == GameMenuIntegration::PollResult::Error && !g_MenuErrorReported) {
                g_MenuErrorReported = true;
                ShowErrorMessage(L"乱数設定（R）メニューを追加できません。重複起動や実行権限を確認してください。");
            }
        } else if (wp == GameMenu::kOverlayRefreshTimer) {
            if (!GetPropW(window, L"SeedPlus.StartupExit") && !g_GameMenu.HasExited()) {
                g_Overlay.Refresh();
            }
        }
        return 0;
    case WM_CLOSE:
        if (g_HandlingMenu) return 0;
        if (DisableRemainingTurns() && RestoreDirectHooks()) DestroyWindow(window);
        else ShowErrorMessage(L"復元に失敗しました。終了を再実行してください。");
        return 0;
    case WM_DESTROY:
        DisableRemainingTurns();
        KillTimer(window, GameMenu::kMonitorTimer);
        KillTimer(window, GameMenu::kOverlayRefreshTimer);
        g_Overlay.Shutdown();
        g_GameMenu.Shutdown();
        RestoreDirectHooks();
        PostQuitMessage(0);
        return 0;
    default:
        return DefWindowProcW(window, message, wp, lp);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR, int) {
    HANDLE singleton = CreateMutexW(NULL, FALSE, L"Local\\SeedPlus.Instance.v1");
    if (!singleton) return 1;
    DWORD lock = WaitForSingleObject(singleton, 10000);
    if (lock != WAIT_OBJECT_0 && lock != WAIT_ABANDONED) { CloseHandle(singleton); return 0; }
    WNDCLASSW cls{};
    cls.lpfnWndProc = WndProc; cls.hInstance = instance; cls.lpszClassName = L"SeedPlus.MessageOwner";
    RegisterClassW(&cls);
    // Message-only window: no tool window, taskbar button or tray icon.
    g_hMainWnd = CreateWindowExW(0, cls.lpszClassName, L"SeedPlus", 0,
        0, 0, 0, 0, HWND_MESSAGE, NULL, instance, NULL);
    if (!g_hMainWnd) { ReleaseMutex(singleton); CloseHandle(singleton); return 1; }
    g_GameMenu.SetOwner(g_hMainWnd);
    g_Overlay.Initialize(g_hMainWnd);
    // Keep the original target across UAC. If it exited while the user was
    // responding, do not become a new instance waiting for another game.
    int argumentCount = 0;
    LPWSTR* arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    bool targetAlive = true;
    if (arguments && argumentCount == 3 && wcscmp(arguments[1], L"--game-pid") == 0) {
        wchar_t* end = nullptr;
        DWORD pid = wcstoul(arguments[2], &end, 10);
        targetAlive = pid && end && !*end && g_GameMenu.TrackProcess(pid) && !g_GameMenu.HasExited();
    }
    if (arguments) LocalFree(arguments);
    if (!targetAlive) {
        DestroyWindow(g_hMainWnd);
        ReleaseMutex(singleton); CloseHandle(singleton);
        return 0;
    }
    SetTimer(g_hMainWnd, GameMenu::kMonitorTimer, 500, NULL);
    SetTimer(g_hMainWnd, GameMenu::kOverlayRefreshTimer, 100, NULL);
    SendMessageW(g_hMainWnd, WM_TIMER, GameMenu::kMonitorTimer, 0);
    MSG msg{};
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        if (!g_Overlay.PreTranslateMessage(&msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    ReleaseMutex(singleton); CloseHandle(singleton);
    return static_cast<int>(msg.wParam);
}
